#include "../HUB12/hub12_dmd.h"
#include "font5x7.h"
#include "hardware/gpio.h"
#include <cstring>
#include <cstdio>

// Reverse all 8 bits of a byte (used when DMD_BIT_LSB_FIRST=1)
static inline uint8_t reverse_bits(uint8_t b) {
    b = (uint8_t)((b & 0xF0u) >> 4 | (b & 0x0Fu) << 4);
    b = (uint8_t)((b & 0xCCu) >> 2 | (b & 0x33u) << 2);
    b = (uint8_t)((b & 0xAAu) >> 1 | (b & 0x55u) << 1);
    return b;
}

// ---------------------------------------------------------------------------

HUB12_DMD::HUB12_DMD(spi_inst_t* spi,
                     uint pin_sck, uint pin_mosi,
                     uint pin_a,   uint pin_b,
                     uint pin_oe,  uint pin_lat,
                     uint width,   uint height)
    : _spi(spi),
      _pin_sck(pin_sck), _pin_mosi(pin_mosi),
      _pin_a(pin_a),     _pin_b(pin_b),
      _pin_oe(pin_oe),   _pin_lat(pin_lat),
      _width(width),     _height(height)
{
    memset(_buf, 0xFF, sizeof(_buf));  // all LEDs off (inverted)
    memset(_scroll_text, 0, sizeof(_scroll_text));
}

void HUB12_DMD::init() {
    // SPI at 4 MHz, mode 0, MSB first
    spi_init(_spi, 2000000);
    spi_set_format(_spi, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(_pin_sck,  GPIO_FUNC_SPI);
    gpio_set_function(_pin_mosi, GPIO_FUNC_SPI);

    // Control GPIOs
    const uint ctrl_pins[] = {_pin_a, _pin_b, _pin_oe, _pin_lat};
    for (uint p : ctrl_pins) {
        gpio_init(p);
        gpio_set_dir(p, GPIO_OUT);
        gpio_put(p, 0);
    }
    gpio_put(_pin_oe, 1);  // output disabled until first scan
}

// ---------------------------------------------------------------------------
// Framebuffer helpers
// ---------------------------------------------------------------------------

void HUB12_DMD::clear() {
    memset(_buf, 0xFF, sizeof(_buf));
    memset(_scroll_text, 0, sizeof(_scroll_text));
    _scroll_x = 0;
    _scroll_total_width = 0;
}

void HUB12_DMD::fill() {
    memset(_buf, 0x00, sizeof(_buf));
}

void HUB12_DMD::setPixel(int x, int y, bool on) {
    if (x < 0 || x >= (int)_width || y < 0 || y >= (int)_height) return;
    const int idx = (y * (int)_width + x) / 8;
    const int bit = 7 - (x % 8);   // MSB = leftmost pixel
    if (on)
        _buf[idx] &= ~(uint8_t)(1u << bit);  // 0 = LED on
    else
        _buf[idx] |=  (uint8_t)(1u << bit);  // 1 = LED off
}

bool HUB12_DMD::getPixel(int x, int y) const {
    if (x < 0 || x >= (int)_width || y < 0 || y >= (int)_height) return false;
    const int idx = (y * (int)_width + x) / 8;
    const int bit = 7 - (x % 8);
    return !(_buf[idx] & (1u << bit));  // invert: 0=on -> true
}

// ---------------------------------------------------------------------------
// Text rendering
// ---------------------------------------------------------------------------

void HUB12_DMD::drawChar(int x, int y, char c, bool on) {
    if (c < 32 || c > 126) c = '?';
    const uint8_t* glyph = FONT5X7[(uint8_t)c - 32];
    for (int col = 0; col < 5; col++) {
        const uint8_t coldata = glyph[col];
        for (int row = 0; row < DMD_FONT_HEIGHT; row++) {
            setPixel(x + col, y + row, on && (coldata & (1u << row)));
        }
    }
    // col 5 (gap) is implicitly off because setPixel(x+5,..,false)
    // is never called and the buffer starts all-off anyway.
}

int HUB12_DMD::stringWidth(const char* s) const {
    int w = 0;
    for (; *s; ++s) w += 6;  // 5px glyph + 1px gap
    return w;
}

void HUB12_DMD::drawString(int x, int y, const char* s, bool on) {
    for (; *s; ++s, x += 6)
        drawChar(x, y, *s, on);
}

// ---------------------------------------------------------------------------
// Scrolling
// ---------------------------------------------------------------------------

void HUB12_DMD::setScrollText(const char* text) {
    strncpy(_scroll_text, text, sizeof(_scroll_text) - 1);
    _scroll_text[sizeof(_scroll_text) - 1] = '\0';
    _scroll_total_width = stringWidth(_scroll_text);
    _scroll_x = (int)_width;  // start off-screen to the right
}

void HUB12_DMD::clearScroll() {
    memset(_scroll_text, 0, sizeof(_scroll_text));
    _scroll_x = 0;
    _scroll_total_width = 0;
}

void HUB12_DMD::scrollStep() {
    if (!_scroll_text[0]) return;

    // Erase only the text rows to avoid blanking any static pixels
    const int text_y = ((int)_height - DMD_FONT_HEIGHT) / 2;
    for (int y = text_y; y < text_y + DMD_FONT_HEIGHT; y++)
        for (int x = 0; x < (int)_width; x++)
            setPixel(x, y, false);

    drawString(_scroll_x, text_y, _scroll_text);

    if (--_scroll_x < -_scroll_total_width)
        _scroll_x = (int)_width;  // wrap
}

// ---------------------------------------------------------------------------
// HUB12 scan  (controlled by DMD_* defines in hub12_dmd.h)
// ---------------------------------------------------------------------------

void HUB12_DMD::_shift_scan(int scan) {
    const int bytes_per_row = (int)_width / 8;  // = 4 for a 32-wide panel

    gpio_put(_pin_oe, 1);   // blank output while shifting

    // Helper lambda: send one framebuffer byte for (row, col_byte)
    auto send_byte = [&](int row, int b) {
        const int idx = row * bytes_per_row + b;
        uint8_t byte = DMD_BIT_LSB_FIRST ? reverse_bits(_buf[idx]) : _buf[idx];
        spi_write_blocking(_spi, &byte, 1);
    };

#if DMD_COL_INTERLEAVED
    // Column-interleaved: outer loop = column byte, inner loop = row group.
    // Sends: col0_row12, col0_row8, col0_row4, col0_row0,
    //        col1_row12, col1_row8, …  col(N-1)_row0
    const int col_start = DMD_REVERSE_BYTES ? bytes_per_row - 1 : 0;
    const int col_end   = DMD_REVERSE_BYTES ? -1                : bytes_per_row;
    const int col_step  = DMD_REVERSE_BYTES ? -1                : 1;

    for (int b = col_start; b != col_end; b += col_step) {
        for (int grp = 0; grp < DMD_SCAN_ROWS; grp++) {
            const int gi = DMD_ROW_ORDER_HIGH_FIRST
                               ? (DMD_SCAN_ROWS - 1 - grp)
                               : grp;
            const int row = DMD_SCAN_INTERLEAVED
                                ? (scan + gi * DMD_SCAN_ROWS)
                                : (scan * DMD_SCAN_ROWS + gi);
            send_byte(row, b);
        }
    }
#else
    // Row-sequential: outer loop = row group, inner loop = column byte.
    for (int grp = 0; grp < DMD_SCAN_ROWS; grp++) {
        const int gi = DMD_ROW_ORDER_HIGH_FIRST
                           ? (DMD_SCAN_ROWS - 1 - grp)
                           : grp;
        const int row = DMD_SCAN_INTERLEAVED
                            ? (scan + gi * DMD_SCAN_ROWS)
                            : (scan * DMD_SCAN_ROWS + gi);
        if (DMD_REVERSE_BYTES) {
            for (int b = bytes_per_row - 1; b >= 0; b--)
                send_byte(row, b);
        } else {
            for (int b = 0; b < bytes_per_row; b++)
                send_byte(row, b);
        }
    }
#endif

    // Latch
    gpio_put(_pin_lat, 1);
    gpio_put(_pin_lat, 0);

    // Row address (swap A/B pins if DMD_SWAP_AB=1)
    gpio_put(_pin_a, DMD_SWAP_AB ? ((scan >> 1) & 1) : (scan & 1));
    gpio_put(_pin_b, DMD_SWAP_AB ? (scan & 1)        : ((scan >> 1) & 1));

    gpio_put(_pin_oe, 0);   // re-enable output
}

void HUB12_DMD::scan() {
    _shift_scan(_scan_row);
    _scan_row = (_scan_row + 1) % DMD_SCAN_ROWS;
}
