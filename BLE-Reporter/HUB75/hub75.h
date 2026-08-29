#pragma once
#include <stdint.h>

// ============================================================
//  HUB75 Pin Mapping  (only GPIO 3-11 and 20-28 are used)
//
//  NOTE: GPIO 23 and 24 are internal on the standard Pico board
//  (SMPS mode and USB VBUS sense) and have no physical header
//  pin.  OE and CLK are therefore placed on GPIO 26 and 27,
//  which are the ADC-capable pins available in the 20-28 range.
// ============================================================
//
//  Colour data (upper half of panel)
#define PIN_R1   10
#define PIN_G1   11
#define PIN_B1   9
//  Colour data (lower half of panel)
#define PIN_R2   8
#define PIN_G2   12
#define PIN_B2   7
//  Row address lines
#define PIN_A    6
#define PIN_B    13
#define PIN_C    5
#define PIN_D    14   // needed for 32-row or 64-row panels
//#define PIN_E    21   // needed for 64-row panels only
//  Control
#define PIN_LAT  2
#define PIN_OE   3   //
#define PIN_CLK  4   // ad

// ============================================================
//  Panel geometry  (32-col × 16-row double-scan is common)
//  Adjust to match your physical panel.
// ============================================================
#define PANEL_WIDTH   64
#define PANEL_HEIGHT  32

// Number of addressable rows (half the physical height for a
// standard double-scan HUB75 panel).
// For 1/8 scan 32-high panels, this is 8.
#define DEFAULT_SCAN_ROWS     8

// Colour depth (bits per channel, 1-6).  Higher = smoother but
// more CPU cost.
#define COLOR_DEPTH   6

#define RED {0xFF,0,0}
#define BLUE {0,0,0xFF}
#define WHITE {0xFF,0xFF,0xFF}
#define GREEN {0,0xFF,0}
#define YELLOW {0xFF,0xFF,0}
#define ORANGE {0xFF,165,0}
#define BLACK {0,0,0}
#define TBLUE {0,180,255}
#define TBLU2 {0,0,180}
#define TBLU3 {0,0,200}
#define TGRE1 {0,200,0}

// ============================================================
//  Framebuffer pixel type
// ============================================================
struct Color {
    uint8_t r, g, b;  // 0-255
};

// ============================================================
//  HUB75 driver class
// ============================================================
class HUB75 {
public:
    // Framebuffer – write pixels here, then call refresh().
    Color fb[PANEL_HEIGHT][PANEL_WIDTH];

    int scan_rows; // 16 for 1/16 scan, 8 for 1/8 scan

    HUB75();

    // Call once to configure GPIO.
    void init();

    // Perform a full Binary Code Modulation refresh pass.
    // Call repeatedly from your main loop (or a timer ISR).
    void refresh();

    // Convenience helpers
    void clear();
    void fill(Color c);
    void draw_pixel(int x, int y, Color c);
    void draw_char(int x, int y, char ch, Color c, int scale = 1);
    void draw_text(int x, int y, const char* text, Color c, int scale = 1);
    void fill_rect(int x, int y, int w, int h, Color c);

    // Font selection
    void set_font_8x8(bool large) { _use_large_font = large; }

    // Scrolling support
    void set_scroll_text(const char* text, Color c);
    void clear_scroll();
    void scroll_step();
    bool is_scrolling() const { return _scroll_text[0] != '\0'; }

    int width()  const { return PANEL_WIDTH; }
    int height() const { return PANEL_HEIGHT; }
    int string_width(const char* s) const;
    int font_height() const { return _use_large_font ? 8 : 7; }

private:
    void clock_pulse();
    void latch_row();
    void set_row_addr(int row);
    void shift_row(int row, int plane);

    // Font state
    bool _use_large_font = true;

    // Scroll state
    char _scroll_text[256];
    Color _scroll_color;
    int  _scroll_x          = 0;
    int  _scroll_total_width = 0;
};
