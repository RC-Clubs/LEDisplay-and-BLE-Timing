// hub75.cpp  –  Bit-bang HUB75 driver for Raspberry Pi Pico
// Uses Binary Code Modulation (BCM) for COLOR_DEPTH-bit colour.
//
// All data pins are driven directly; no DMA or PIO is required,
// making the code easy to follow and port.

#include "hub75.h"
#include "font.h"
#include "pico/stdlib.h"
#include "hardware/gpio.h"

// ────────────────────────────────────────────────────────────
//  Low-level helpers
// ────────────────────────────────────────────────────────────

static inline void pin_high(uint pin) { gpio_put(pin, 1); }
static inline void pin_low(uint pin)  { gpio_put(pin, 0); }

// Small delay to ensure we meet the MBI5124 timing requirements (min 20ns pulse width).
// At 125MHz, one NOP is 8ns. 5 NOPs ≈ 40ns.
static inline void pulse_delay() {
    for (int i = 0; i < 5; ++i) {
        asm volatile("nop");
    }
}

// ────────────────────────────────────────────────────────────
//  Constructor
// ────────────────────────────────────────────────────────────
HUB75::HUB75() : scan_rows(DEFAULT_SCAN_ROWS) {
    _scroll_text[0] = '\0';
    _scroll_x = 0;
    _scroll_total_width = 0;
    _scroll_color = {255, 255, 255};
    clear();
}

// ────────────────────────────────────────────────────────────
//  init()  –  configure all HUB75 GPIO pins as outputs
// ────────────────────────────────────────────────────────────
void HUB75::init() {
    constexpr uint pins[] = {
        PIN_R1, PIN_G1, PIN_B1,
        PIN_R2, PIN_G2, PIN_B2,
        PIN_A,  PIN_B,  PIN_C, PIN_D,// PIN_E,
        PIN_LAT, PIN_OE, PIN_CLK
    };

    for (uint p : pins) {
        gpio_init(p);
        gpio_set_dir(p, GPIO_OUT);
        gpio_put(p, 0);
    }

    // Keep OE high (display blanked) until we start refreshing.
    pin_high(PIN_OE);

    // MBI5124 initialization:
    // To enable the chip and set up ghosting elimination, we should write the configuration.
    // LE High with 4 CLK pulses = Write Configuration.
    // The configuration register is 16 bits.
    // For MBI5124, standard config might be all zeros or specific bits for ghosting.
    // Let's try sending a basic config.
    
    // 1. Shift in 16 bits of configuration
    // Default config: 0x0000 might work.
    // MBI5124 Config Register (typical):
    // [15:0] can vary. 
    // Bit 6: GCLK_multiplier (0: x1, 1: x2)
    // Bit 0: Ghosting cancellation
    // Let's try 0x0001 or 0x0000.
    uint16_t config = 0x0000; 
    for (int i = 0; i < 16; ++i) {
        bool b = (config >> (15 - i)) & 1;
        gpio_put(PIN_R1, b);
        gpio_put(PIN_G1, b);
        gpio_put(PIN_B1, b);
        gpio_put(PIN_R2, b);
        gpio_put(PIN_G2, b);
        gpio_put(PIN_B2, b);
        clock_pulse();
    }

    // 2. Latch configuration (LE high with 4 clock pulses)
    pulse_delay();
    pin_high(PIN_LAT);
    pulse_delay();
    for (int i = 0; i < 4; ++i) {
        pin_high(PIN_CLK);
        pulse_delay();
        pin_low(PIN_CLK);
        pulse_delay();
    }
    pin_low(PIN_LAT);
    pulse_delay();

    // MBI5124 doesn't explicitly need 14 clocks for Pre-Active, 
    // it uses 4 for Config and 0 for Latch.
    // Some similar chips use 14 for "Pre-Active" to enable outputs,
    // so we'll keep a version of it but ensure timings are met.
    pin_high(PIN_LAT);
    pulse_delay();
    for (int i = 0; i < 14; ++i) {
        pin_high(PIN_CLK);
        pulse_delay();
        pin_low(PIN_CLK);
        pulse_delay();
    }
    pin_low(PIN_LAT);
    pulse_delay();
}

// ────────────────────────────────────────────────────────────
//  clock_pulse()  –  one rising edge on CLK
// ────────────────────────────────────────────────────────────
void HUB75::clock_pulse() {
    pin_high(PIN_CLK);
    pulse_delay();
    pin_low(PIN_CLK);
    pulse_delay();
}

// ────────────────────────────────────────────────────────────
//  set_row_addr()  –  drive A/B/C/D/E from a 5-bit row number
// ────────────────────────────────────────────────────────────
void HUB75::set_row_addr(int row) {
    gpio_put(PIN_A, (row >> 0) & 1);
    gpio_put(PIN_B, (row >> 1) & 1);
    gpio_put(PIN_C, (row >> 2) & 1);
    gpio_put(PIN_D, (row >> 3) & 1);
    //gpio_put(PIN_E, (row >> 4) & 1);
}

// ────────────────────────────────────────────────────────────
//  latch_row()  –  pulse LAT to latch the shift register
// ────────────────────────────────────────────────────────────
void HUB75::latch_row() {
    pulse_delay();
    pin_high(PIN_LAT);
    pulse_delay();
    // MBI5124 Latch data: LE High with 0 CLK pulses.
    // Latching happens on the falling edge of LE.
    pin_low(PIN_LAT);
    pulse_delay();
}

// ────────────────────────────────────────────────────────────
//  shift_row()
//  Clocks PANEL_WIDTH pixels of one BCM bit-plane (plane)
//  for two simultaneous rows:
//    top_row = row
//    bot_row = row + SCAN_ROWS
// ────────────────────────────────────────────────────────────
void HUB75::shift_row(int row, int plane) {
    const uint8_t bit = (1u << plane);

    if (scan_rows == 8) {
        // 1/8 scan 32-row panel: Each scan step drives 4 rows (2 per RGB set).
        // This requires shifting 128 bits (64 * 2) per channel.
        // The first 64 bits shifted end up in the "far" segment (rows 8-15 and 24-31).
        // The last 64 bits shifted end up in the "near" segment (rows 0-7 and 16-23).

        // 1. Shift "far" segment (Rows 8-15 and 24-31)
        for (int x = 0; x < PANEL_WIDTH; ++x) {
            const Color &c1 = fb[row + 8][x];
            const Color &c2 = fb[row + 24][x];

            gpio_put(PIN_R1, (c1.r & bit) ? 1 : 0);
            gpio_put(PIN_G1, (c1.g & bit) ? 1 : 0);
            gpio_put(PIN_B1, (c1.b & bit) ? 1 : 0);

            gpio_put(PIN_R2, (c2.r & bit) ? 1 : 0);
            gpio_put(PIN_G2, (c2.g & bit) ? 1 : 0);
            gpio_put(PIN_B2, (c2.b & bit) ? 1 : 0);

            clock_pulse();
        }

        // 2. Shift "near" segment (Rows 0-7 and 16-23)
        for (int x = 0; x < PANEL_WIDTH; ++x) {
            const Color &c1 = fb[row][x];
            const Color &c2 = fb[row + 16][x];

            gpio_put(PIN_R1, (c1.r & bit) ? 1 : 0);
            gpio_put(PIN_G1, (c1.g & bit) ? 1 : 0);
            gpio_put(PIN_B1, (c1.b & bit) ? 1 : 0);

            gpio_put(PIN_R2, (c2.r & bit) ? 1 : 0);
            gpio_put(PIN_G2, (c2.g & bit) ? 1 : 0);
            gpio_put(PIN_B2, (c2.b & bit) ? 1 : 0);

            clock_pulse();
        }
    } else {
        // Standard 1/16 scan: shift 64 bits per channel.
        // row goes 0..15. r1 = row, r2 = row + 16.
        int r1 = row;
        int r2 = row + 16;

        for (int x = 0; x < PANEL_WIDTH; ++x) {
            const Color &c1 = fb[r1][x];
            const Color &c2 = fb[r2][x];

            gpio_put(PIN_R1, (c1.r & bit) ? 1 : 0);
            gpio_put(PIN_G1, (c1.g & bit) ? 1 : 0);
            gpio_put(PIN_B1, (c1.b & bit) ? 1 : 0);

            gpio_put(PIN_R2, (c2.r & bit) ? 1 : 0);
            gpio_put(PIN_G2, (c2.g & bit) ? 1 : 0);
            gpio_put(PIN_B2, (c2.b & bit) ? 1 : 0);

            clock_pulse();
        }
    }
}

// ────────────────────────────────────────────────────────────
//  refresh()
//  Full BCM refresh of the panel.  Call this as fast as
//  possible (ideally >60× per second) to avoid flicker.
//
//  BCM timing: plane N is held active for 2^N time units so
//  that the eye integrates the correct weighted brightness.
// ────────────────────────────────────────────────────────────
void HUB75::refresh() {

    for (int plane = 0; plane < COLOR_DEPTH; ++plane) {
        // On-time for this bit-plane (BCM weighting).
        const uint32_t on_us = (1u << plane) * 10;

        for (int row = 0; row < scan_rows; ++row) {
            // 1. Shift data for the current row(s).
            shift_row(row, plane);

            // 2. Blank display.
            pin_high(PIN_OE);
            pulse_delay();

            // 3. Set the row address.
            set_row_addr(row);
            pulse_delay();

            // 4. Latch the data.
            latch_row();
            pulse_delay();

            // 5. Unblank.
            pin_low(PIN_OE);
            sleep_us(on_us);
        }
    }

    // Leave display blanked between refresh calls.
    pin_high(PIN_OE);
}

// ────────────────────────────────────────────────────────────
//  Framebuffer helpers
// ────────────────────────────────────────────────────────────
void HUB75::clear() {
    for (int y = 0; y < PANEL_HEIGHT; ++y)
        for (int x = 0; x < PANEL_WIDTH; ++x)
            fb[y][x] = {0, 0, 0};
}

void HUB75::fill(Color c) {
    for (int y = 0; y < PANEL_HEIGHT; ++y)
        for (int x = 0; x < PANEL_WIDTH; ++x)
            fb[y][x] = c;
}

void HUB75::draw_pixel(int x, int y, Color c) {
    if (x >= 0 && x < PANEL_WIDTH && y >= 0 && y < PANEL_HEIGHT)
        fb[y][x] = c;
}

void HUB75::fill_rect(int x, int y, int w, int h, Color c) {
    for (int i = y; i < y + h; ++i) {
        if (i < 0 || i >= PANEL_HEIGHT) continue;
        for (int j = x; j < x + w; ++j) {
            if (j < 0 || j >= PANEL_WIDTH) continue;
            fb[i][j] = c;
        }
    }
}

void HUB75::draw_char(int x, int y, char ch, Color c, int scale) {
    if (ch < 32 || ch > 126) return;
    if (_use_large_font) {
        const uint8_t* glyph = font_8x8[ch - 32];
        for (int row = 0; row < 8; ++row) {
            uint8_t data = glyph[row];
            for (int col = 0; col < 8; ++col) {
                if (data & (0x80 >> col)) {
                    for (int sy = 0; sy < scale; sy++) {
                        for (int sx = 0; sx < scale; sx++) {
                            draw_pixel(x + col * scale + sx, y + row * scale + sy, c);
                        }
                    }
                }
            }
        }
    } else {
        const uint8_t* glyph = font_5x7[ch - 32];
        for (int col = 0; col < 5; ++col) {
            uint8_t data = glyph[col];
            for (int row = 0; row < 7; ++row) {
                if (data & (1 << row)) {
                    for (int sy = 0; sy < scale; sy++) {
                        for (int sx = 0; sx < scale; sx++) {
                            draw_pixel(x + col * scale + sx, y + row * scale + sy, c);
                        }
                    }
                }
            }
        }
    }
}

void HUB75::draw_text(int x, int y, const char* text, Color c, int scale) {
    int spacing = (_use_large_font ? 8 : 6) * scale;
    while (*text) {
        draw_char(x, y, *text++, c, scale);
        x += spacing;
    }
}

int HUB75::string_width(const char* s) const {
    int w = 0;
    int spacing = (_use_large_font ? 8 : 6);
    while (*s++) w += spacing;
    return w;
}

void HUB75::set_scroll_text(const char* text, Color c) {
    for (int i = 0; i < 255; ++i) {
        _scroll_text[i] = text[i];
        if (text[i] == '\0') break;
    }
    _scroll_text[255] = '\0';
    _scroll_color = c;
    _scroll_total_width = string_width(_scroll_text);
    _scroll_x = PANEL_WIDTH;
}

void HUB75::clear_scroll() {
    _scroll_text[0] = '\0';
    _scroll_x = 0;
    _scroll_total_width = 0;
}

void HUB75::scroll_step() {
    if (_scroll_text[0] == '\0') return;

    int font_h = (_use_large_font ? 8 : 7);
    // Erase only the text rows
    const int text_y = (PANEL_HEIGHT - font_h) / 2;
    for (int y = text_y; y < text_y + font_h; ++y) {
        for (int x = 0; x < PANEL_WIDTH; ++x) {
            fb[y][x] = {0, 0, 0};
        }
    }

    draw_text(_scroll_x, text_y, _scroll_text, _scroll_color);

    if (--_scroll_x < -_scroll_total_width) {
        _scroll_x = PANEL_WIDTH;
    }
}
