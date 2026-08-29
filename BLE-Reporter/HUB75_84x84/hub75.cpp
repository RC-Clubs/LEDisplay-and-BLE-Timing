// hub75.cpp  –  HUB75 driver for Raspberry Pi Pico (84×84 panel)
// Uses Binary Code Modulation (BCM) for COLOR_DEPTH-bit colour.
//
// Panel: 84×84, three RGB channel pairs per row step.
//   R1/G1/B1 → segment 0 (rows  0–27)
//   R2/G2/B2 → segment 1 (rows 28–55)
//   R3/G3/B3 → segment 2 (rows 56–83)
//
// Segment height is PANEL_HEIGHT / 3 = 28 rows.
// scan_rows controls how many unique row-address steps cycle per refresh pass.
// Five address lines (A–E) select among up to 32 unique steps.
//


#include "hub75.h"

#include <cmath>
#include <cstring>

#include "../font.h"
#include "pico/stdlib.h"
#include "pico/time.h"
#include "hardware/gpio.h"

// ────────────────────────────────────────────────────────────
//  Low-level helpers
// ────────────────────────────────────────────────────────────

static inline void pin_high(uint pin) { gpio_put(pin, 1); }
static inline void pin_low(uint pin)  { gpio_put(pin, 0); }

// ~40 ns delay (5 NOPs at 125 MHz) to meet MBI5124 timing.
static inline void pulse_delay() {
    asm volatile("nop; nop; nop; nop; ");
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
//  init() — configure all HUB75 GPIO pins as outputs
// ────────────────────────────────────────────────────────────
void HUB75::init() {
    constexpr uint pins[] = {
        PIN_R1, PIN_G1, PIN_B1,
        PIN_R2, PIN_G2, PIN_B2,
        PIN_R3, PIN_G3, PIN_B3,
        PIN_A,  PIN_B,  PIN_C,  PIN_D,  PIN_E,
        PIN_LAT, PIN_OE, PIN_CLK
    };

    for (uint p : pins) {
        gpio_init(p);
        gpio_set_dir(p, GPIO_OUT);
        gpio_put(p, 0);
    }

    pin_high(PIN_OE);  // blank display until refresh starts
}

// ────────────────────────────────────────────────────────────
//  clock_pulse() — one rising edge on CLK
// ────────────────────────────────────────────────────────────
void HUB75::clock_pulse() {
    pin_high(PIN_CLK);
    pulse_delay();
    pin_low(PIN_CLK);
    pulse_delay();
}

// ────────────────────────────────────────────────────────────
//  set_row_addr() — drive A/B/C/D/E from a 5-bit row number
// ────────────────────────────────────────────────────────────
void HUB75::set_row_addr(int row) {
    gpio_put(PIN_A, (row >> 0) & 1);
    gpio_put(PIN_B, (row >> 1) & 1);
    gpio_put(PIN_C, (row >> 2) & 1);
    gpio_put(PIN_D, (row >> 3) & 1);
    gpio_put(PIN_E, (row >> 4) & 1);
}

// ────────────────────────────────────────────────────────────
//  latch_row() — pulse LAT to latch shift-register data
// ────────────────────────────────────────────────────────────
void HUB75::latch_row() {
    //pulse_delay();
    pin_high(PIN_LAT);
    pulse_delay();
    pin_low(PIN_LAT);
    pulse_delay();
}

// ────────────────────────────────────────────────────────────
//  shift_row()
//  Clock PANEL_WIDTH bits of one BCM bit-plane for all three
//  RGB channel segments in parallel:
//    segment 0 (rows  0–20)   → R1/G1/B1
//    segment 1 (rows 21–42)  → R2/G2/B2
//    segment 2 (rows 43–63)  → R3/G3/B3
// ────────────────────────────────────────────────────────────
void HUB75::shift_row(int row, int plane) {
    const uint8_t bit = (1u << plane);
    // Segment height is PANEL_HEIGHT divided by the number of color channels.
    // For this 3-channel panel: 84 / 3 = 28 rows per segment.
    // The scan_rows value controls how many unique row-address steps cycle
    // per refresh pass; it does NOT change the physical segment layout.
    const int seg_h = PANEL_HEIGHT / 3;


    // Real data phase: clock in PANEL_WIDTH bits of pixel data
    for (int x = 0; x < PANEL_WIDTH; ++x) {

        if (x == 0 || x == 14 || x == 28 || x == 42 || x == 56 || x == 70 )
        {
            clock_pulse();
            clock_pulse();
        }

        // Segment 0 — rows 0..27
        gpio_put(PIN_R1, (fb[row][x].r & bit) ? 1 : 0);
        gpio_put(PIN_G1, (fb[row][x].g & bit) ? 1 : 0);
        gpio_put(PIN_B1, (fb[row][x].b & bit) ? 1 : 0);

        // Segment 1 — rows 28..55
        gpio_put(PIN_R2, (fb[row + seg_h][x].r & bit) ? 1 : 0);
        gpio_put(PIN_G2, (fb[row + seg_h][x].g & bit) ? 1 : 0);
        gpio_put(PIN_B2, (fb[row + seg_h][x].b & bit) ? 1 : 0);

        // Segment 2 — rows 56..83
        gpio_put(PIN_R3, (fb[row + 2 * seg_h][x].r & bit) ? 1 : 0);
        gpio_put(PIN_G3, (fb[row + 2 * seg_h][x].g & bit) ? 1 : 0);
        gpio_put(PIN_B3, (fb[row + 2 * seg_h][x].b & bit) ? 1 : 0);

        clock_pulse();

    }
}

// ────────────────────────────────────────────────────────────
//  refresh()
//  Full BCM refresh. Plane N is held active for 2^N time units
//  so the eye integrates the correct weighted brightness.
// ────────────────────────────────────────────────────────────
void HUB75::refresh() {
    for (int plane = 0; plane < COLOR_DEPTH; ++plane) {
       // const uint32_t on_us = (1u << plane) * 10;

        for (int row = 0; row < scan_rows; ++row) {
            // Shift pixel data for this row step and all three segments
            shift_row(row, plane);

            // Blank display while changing address/data
            pin_high(PIN_OE);
            pulse_delay();

            // Set row address (A–E)
            set_row_addr(row);
            pulse_delay();

            // Latch data into the panel shift registers
            latch_row();
            pulse_delay();

            // Unblank — display this row step for the BCM duration
            pin_low(PIN_OE);
            pulse_delay();
            //sleep_us(on_us);
        }
    }

    // Leave display blanked between refresh calls
     pin_high(PIN_OE);

    // // Frame pacing: only sleep the remaining time to hit target FPS
    // if (_target_fps > 0) {
    //     uint32_t period_us = 1'000'000u / (uint32_t)_target_fps;
    //     absolute_time_t deadline = delayed_by_ms(get_absolute_time(), period_us / 1000);
    //     int remaining_us = (int)(absolute_diff_us(get_absolute_time(), deadline));
    //     if (remaining_us > 0) sleep_us((uint32_t)remaining_us);
    // }
    //pulse_delay();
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
                    for (int sy = 0; sy < scale; sy++)
                        for (int sx = 0; sx < scale; sx++)
                            draw_pixel(x + col * scale + sx, y + row * scale + sy, c);
                }
            }
        }
    } else {
        const uint8_t* glyph = font_5x7[ch - 32];
        for (int col = 0; col < 5; ++col) {
            uint8_t data = glyph[col];
            for (int row = 0; row < 7; ++row) {
                if (data & (1 << row)) {
                    for (int sy = 0; sy < scale; sy++)
                        for (int sx = 0; sx < scale; sx++)
                            draw_pixel(x + col * scale + sx, y + row * scale + sy, c);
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

int HUB75::string_width(const char* s, int scale) const {
    int w = 0;
    int spacing = (_use_large_font ? 8 : 6) * scale;
    while (*s++) w += spacing;
    return w;
}

void HUB75::set_scroll_text(const char* text, Color c, int scale) {
    for (int i = 0; i < 255; ++i) {
        _scroll_text[i] = text[i];
        if (text[i] == '\0') break;
    }
    _scroll_text[255] = '\0';
    _scroll_color = c;
    _scroll_scale = scale;
    _scroll_total_width = string_width(_scroll_text, scale);
    _scroll_x = PANEL_WIDTH;
}

void HUB75::clear_scroll() {
    _scroll_text[0] = '\0';
    _scroll_x = 0;
    _scroll_total_width = 0;
}

void HUB75::scroll_step() {
    if (_scroll_text[0] == '\0') return;

    int font_h = font_height(_scroll_scale);
    const int text_y = (PANEL_HEIGHT - font_h) / 2;
    for (int y = text_y; y < text_y + font_h; ++y)
        for (int x = 0; x < PANEL_WIDTH; ++x)
            fb[y][x] = {0, 0, 0};

    draw_text(_scroll_x, text_y, _scroll_text, _scroll_color, _scroll_scale);

    if (--_scroll_x < -_scroll_total_width)
        _scroll_x = PANEL_WIDTH;
}


// Draw text centred across the full display width.
// If it's wider than the panel, split it across multiple lines (word wrap).
void HUB75::drawFullWidth(const char* text, Color c, int scale, bool large_font) {
    if (!text || !*text) return;

    bool prev_large = _use_large_font;
    _use_large_font = large_font;

    int panelWidth = width();
    int panelHeight = height();
    int fontH = font_height(scale);

    struct LineInfo {
        const char* start;
        int len;
        int width;
    };

    const int MAX_LINES = 16;
    LineInfo lines[MAX_LINES];
    int lineCount = 0;

    const char* p = text;
    while (*p && lineCount < MAX_LINES) {
        // Skip leading whitespace (except newline)
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (!*p) break;

        if (*p == '\n') {
            lines[lineCount++] = { p, 0, 0 };
            p++;
            continue;
        }

        const char* lineStart = p;
        const char* lastEnd = p;
        int bestWidth = 0;

        while (*p && *p != '\n') {
            const char* wordStart = p;
            while (*p && *p != ' ' && *p != '\t' && *p != '\n') {
                p++;
            }
            const char* wordEnd = p;

            int candidateLen = (int)(wordEnd - lineStart);
            char tempBuf[128];
            int copyLen = candidateLen < (int)sizeof(tempBuf) - 1 ? candidateLen : (int)sizeof(tempBuf) - 1;
            memcpy(tempBuf, lineStart, copyLen);
            tempBuf[copyLen] = '\0';
            int candidateWidth = string_width(tempBuf, scale);

            if (candidateWidth <= panelWidth || lastEnd == lineStart) {
                lastEnd = wordEnd;
                bestWidth = candidateWidth;

                while (*p == ' ' || *p == '\t') {
                    p++;
                }
            } else {
                p = wordStart;
                break;
            }
        }

        if (*p == '\n') {
            p++;
        }

        int lineLen = (int)(lastEnd - lineStart);
        lines[lineCount++] = { lineStart, lineLen, bestWidth };
    }

    if (lineCount > 0) {
        int gap = 2;
        int totalH = lineCount * fontH + (lineCount - 1) * gap;
        int startY = (panelHeight - totalH) / 2;

        for (int i = 0; i < lineCount; i++) {
            char lineBuf[128];
            int len = lines[i].len;
            if (len >= (int)sizeof(lineBuf)) len = (int)sizeof(lineBuf) - 1;
            memcpy(lineBuf, lines[i].start, len);
            lineBuf[len] = '\0';

            int w = string_width(lineBuf, scale);
            int x = (panelWidth - w) / 2;
            int y = startY + i * (fontH + gap);
            draw_text(x > 0 ? x : 0, y, lineBuf, c, scale);
        }
    }

    _use_large_font = prev_large;
}