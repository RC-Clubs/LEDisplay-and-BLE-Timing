#ifndef HUB12_DMD_H
#define HUB12_DMD_H

#include "pico/stdlib.h"
#include "hardware/spi.h"

// ---------------------------------------------------------------------------
// Default HUB12 pin mapping (all on consecutive GPIOs for easy wiring)
//
//  SPI0 SCK  -> GP2   (shift clock)
//  SPI0 MOSI -> GP3   (serial data / R1)
//  GP4       -> A     (row-select bit 0)
//  GP5       -> B     (row-select bit 1)
//  GP6       -> /OE   (output enable, active LOW)
//  GP7       -> LAT   (latch, active HIGH pulse)
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Panel scan tuning  -- override any of these before including this header,
// e.g.  #define DMD_REVERSE_BYTES 1
//
// Each option is independent; try combinations until the display looks right.
// Start with all at 0, then flip one at a time.
//
//  DMD_REVERSE_BYTES   [0/1]
//    0 = bytes sent left→right within a row  (default)
//    1 = bytes sent right→left
//    FIX: image is mirrored left↔right
//
//  DMD_SWAP_AB         [0/1]
//    0 = A pin = scan bit 0,  B pin = scan bit 1  (default)
//    1 = A pin = scan bit 1,  B pin = scan bit 0  (A and B swapped)
//    FIX: row groups appear in wrong order (e.g. rows 2&3 swap with rows 0&1)
//
//  DMD_ROW_ORDER_HIGH_FIRST  [0/1]
//    1 = rows within each scan sent high-index first: row 12, 8, 4, 0  (default)
//    0 = rows sent low-index first: row 0, 4, 8, 12
//    FIX: image is mirrored top↔bottom within each 4-row scan group
//
//  DMD_SCAN_INTERLEAVED  [0/1]
//    1 = interleaved grouping: scan s → rows s, s+4, s+8, s+12  (default, P10)
//    0 = consecutive grouping: scan s → rows s*4, s*4+1, s*4+2, s*4+3
//    FIX: entire top and bottom halves of the panel are completely swapped
//
//  DMD_BIT_LSB_FIRST   [0/1]
//    0 = MSB of each byte = leftmost pixel  (default)
//    1 = LSB of each byte = leftmost pixel
//    FIX: every 8-column block appears bit-reversed (looks like noise in stripes)
//
//  DMD_COL_INTERLEAVED [0/1]
//    0 = row-sequential: all bytes for row N, then row N+4, etc.  (default)
//    1 = column-interleaved: for each 8-pixel column block, send all row bytes
//        before moving to the next column block.
//        Data order: col0_row12, col0_row8, col0_row4, col0_row0,
//                    col1_row12, col1_row8, ...  col3_row0
//    FIX: pixels land in wrong column and row simultaneously
//         (e.g. fb(0,0)->display(24,12), fb(8,0)->display(24,8))
// ---------------------------------------------------------------------------
#ifndef DMD_REVERSE_BYTES
#define DMD_REVERSE_BYTES         0
#endif
#ifndef DMD_SWAP_AB
#define DMD_SWAP_AB               0
#endif
#ifndef DMD_ROW_ORDER_HIGH_FIRST
#define DMD_ROW_ORDER_HIGH_FIRST  1
#endif
#ifndef DMD_SCAN_INTERLEAVED
#define DMD_SCAN_INTERLEAVED      1
#endif
#ifndef DMD_BIT_LSB_FIRST
#define DMD_BIT_LSB_FIRST         0
#endif
#ifndef DMD_COL_INTERLEAVED
#define DMD_COL_INTERLEAVED       1
#endif

#define DMD_DEFAULT_SPI     spi0
#define DMD_DEFAULT_SCK     2
#define DMD_DEFAULT_MOSI    3
#define DMD_DEFAULT_A       4
#define DMD_DEFAULT_B       5
#define DMD_DEFAULT_OE      6
#define DMD_DEFAULT_LAT     7

#ifndef DMD_PANELS_WIDE
#define DMD_PANELS_WIDE     3
#endif

#define DMD_PANEL_WIDTH     32
#define DMD_PANEL_HEIGHT    16
#define DMD_SCAN_ROWS       4   // 1/4 scan
#define DMD_FONT_HEIGHT     7   // height of the 5x7 font

class HUB12_DMD {
public:
    // Construct with explicit pin/SPI assignment.
    // All parameters default to the values defined above.
    explicit HUB12_DMD(
        spi_inst_t* spi  = DMD_DEFAULT_SPI,
        uint pin_sck     = DMD_DEFAULT_SCK,
        uint pin_mosi    = DMD_DEFAULT_MOSI,
        uint pin_a       = DMD_DEFAULT_A,
        uint pin_b       = DMD_DEFAULT_B,
        uint pin_oe      = DMD_DEFAULT_OE,
        uint pin_lat     = DMD_DEFAULT_LAT,
        uint width       = DMD_PANELS_WIDE * DMD_PANEL_WIDTH,
        uint height      = DMD_PANEL_HEIGHT
    );

    // Must be called once before any other method.
    void init();

    // Framebuffer operations
    void clear();                           // All LEDs off
    void fill();                            // All LEDs on
    void setPixel(int x, int y, bool on);
    bool getPixel(int x, int y) const;

    // Text drawing (5x7 font, 6px per character including gap)
    void drawChar  (int x, int y, char c,        bool on = true);
    void drawString(int x, int y, const char* s, bool on = true);
    int  stringWidth(const char* s) const;  // pixel width of string

    // Scrolling text -- call scrollStep() periodically (e.g., every 30 ms)
    // to advance the text one pixel to the left.  Text wraps continuously.
    void setScrollText(const char* text);
    void clearScroll();
    void scrollStep();
    bool isScrolling() const { return _scroll_text[0] != '\0'; }

    // Hardware scan -- call every ~2 ms to drive the display.
    // Advances one of the four scan rows per call; a full frame takes 8 ms.
    void scan();

    uint width()  const { return _width; }
    uint height() const { return _height; }

private:
    spi_inst_t* _spi;
    uint _pin_sck, _pin_mosi, _pin_a, _pin_b, _pin_oe, _pin_lat;
    uint _width, _height;

    // Framebuffer: 1 bit per pixel, row-major.
    // Index: byte = (y * _width + x) / 8, bit = 7 - (x % 8)  (MSB = left)
    // Stored inverted: 0 = ON, 1 = OFF (matches HUB12 polarity directly).
    uint8_t _buf[DMD_PANELS_WIDE * DMD_PANEL_WIDTH * DMD_PANEL_HEIGHT / 8];

    int _scan_row = 0;  // current scan row (0..DMD_SCAN_ROWS-1)

    // Scroll state
    char _scroll_text[256];
    int  _scroll_x          = 0;
    int  _scroll_total_width = 0;

    void _shift_scan(int scan);
};

#endif // HUB12_DMD_H
