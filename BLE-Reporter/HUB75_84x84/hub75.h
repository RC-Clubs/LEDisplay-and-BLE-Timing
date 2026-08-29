#pragma once
#include <stdint.h>

// ============================================================
//  HUB75 Pin Mapping — 84×84 panel (3-channel, dynamic scan)
//
//  Three RGB channel pairs for the three row segments:
//    R1/G1/B1 → segment 0 (rows  0–27)
//    R2/G2/B2 → segment 1 (rows 28–55)
//    R3/G3/B3 → segment 2 (rows 56–83)
//
//  Five address lines A–E for up to 32 unique row groups.
//  Adjust pin numbers to match your wiring.
//  scan_rows controls how many unique addresses cycle per refresh pass.
// ============================================================

// Colour data — upper segment (rows 0–20)
#define PIN_R1   6
#define PIN_G1   27
#define PIN_B1    7

// Colour data — middle segment (rows 21–42)
#define PIN_R2    8
#define PIN_G2   26
#define PIN_B2    9

// Colour data — lower segment (rows 43–63)
#define PIN_R3   10
#define PIN_G3   22
#define PIN_B3   11

// Row address lines (A–E, 5-bit)
#define PIN_A     12
#define PIN_B     20
#define PIN_C    13
#define PIN_D    19
#define PIN_E    21

// Control signals
#define PIN_LAT    18
#define PIN_OE     15
#define PIN_CLK    14

// ============================================================
//  Panel geometry
// ============================================================
#define PANEL_WIDTH   84
#define PANEL_HEIGHT  84

// Number of row-address steps per refresh cycle.
// For an 84-row panel with A–E (5-bit = 32 max), 21 steps is the typical
// value for a 1/21 scan panel — each step drives one unique address that
// selects a group of PANEL_HEIGHT/scan_rows physical rows per segment.
#define DEFAULT_SCAN_ROWS     21

// Colour depth (bits per channel, 1–6). Higher = smoother but more CPU cost.
#define COLOR_DEPTH   6

#define RED    {0xFF,0,0}
#define BLUE   {0,0,0xFF}
#define WHITE  {0xFF,0xFF,0xFF}
#define GREEN  {0,0xFF,0}
#define YELLOW {0xFF,0xFF,0}
#define CYAN   {0,0xFF,0xFF}
#define ORANGE {0xFF,165,0}
#define BLACK  {0,0,0}
#define TBLUE  {0,180,255}
#define TBLU2  {0,0,180}
#define TBLU3  {0,0,200}
#define TGRE1  {0,200,0}

// ============================================================
//  Framebuffer pixel type
// ============================================================
struct Color {
    uint8_t r, g, b;  // 0–255
};

// ============================================================
//  HUB75 driver class
// ============================================================
class HUB75 {
public:
    // Framebuffer – write pixels here, then call refresh().
    Color fb[PANEL_HEIGHT][PANEL_WIDTH];

    int scan_rows;

    HUB75();

    // Call once to configure GPIO.
    void init();

    // Perform a full Binary Code Modulation refresh pass.
    void refresh();

    // Call once to set target frame rate (default 60).
    void set_target_fps(int fps) { _target_fps = fps; }
    int target_fps() const { return _target_fps; }

    // Convenience helpers
    void clear();
    void fill(Color c);
    void draw_pixel(int x, int y, Color c);
    void draw_char(int x, int y, char ch, Color c, int scale = 1);
    void draw_text(int x, int y, const char* text, Color c, int scale = 1);
    void fill_rect(int x, int y, int w, int h, Color c);
    void drawFullWidth(const char* text, Color c, int scale = 1, bool large_font = false);

    // Font selection
    void set_font_8x8(bool large) { _use_large_font = large; }

    // Scrolling support
    void set_scroll_text(const char* text, Color c, int scale = 1);
    void clear_scroll();
    void scroll_step();
    bool is_scrolling() const { return _scroll_text[0] != '\0'; }

    int width()  const { return PANEL_WIDTH; }
    int height() const { return PANEL_HEIGHT; }
    int string_width(const char* s, int scale = 1) const;
    int font_height(int scale = 1) const { return (_use_large_font ? 8 : 7) * scale; }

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
    int  _scroll_scale      = 1;

    // Frame pacing
    int  _target_fps        = 60;
    bool change_frame = false;
};
