//
// Created by prima on 7/06/2026.
//

#ifndef HUB12_DEMO_H
#define HUB12_DEMO_H



#include "../HUB12/hub12_dmd.h"
// ---------------------------------------------------------------------------
// Global DMD instance (default pins: SCK=GP2, MOSI=GP3, A=GP4, B=GP5,
//                                    OE=GP6, LAT=GP7, width=96, height=16)
// ---------------------------------------------------------------------------
static HUB12_DMD dmd;
bool logoOn = false;

void dodmdinit()
{
    dmd.init();
}

void dodmdscan()
{
    dmd.scan();
}
void showlogo();

// * Go uses a 3-panel wave animation (panel 3 → 1 → 2, 300 ms steps).
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Panel helpers (panel 1 = left x=0..31, panel 2 = mid x=32..63, panel 3 = right x=64..95)
// ---------------------------------------------------------------------------
static void drawOnPanel(int panel, const char* text) {
    const int px = (panel - 1) * DMD_PANEL_WIDTH;
    // Clear only this panel's column range
    for (int y = 0; y < (int)dmd.height(); y++)
        for (int x = px; x < px + DMD_PANEL_WIDTH; x++)
            dmd.setPixel(x, y, false);
    const int tw = dmd.stringWidth(text);
    const int tx = px + (DMD_PANEL_WIDTH - tw) / 2;
    const int ty = ((int)dmd.height() - DMD_FONT_HEIGHT) / 2;
    dmd.drawString(tx, ty, text);
}
// Draw text centred across the full 96 px display width.
static void drawFullWidth(const char* text) {
    const int x = ((int)dmd.width() - dmd.stringWidth(text)) / 2;
    const int y = ((int)dmd.height() - DMD_FONT_HEIGHT) / 2;
    dmd.drawString(x > 0 ? x : 0, y, text);
}


// Panel cycling for lap time display (rounds 0→1→2→0→…, 1-indexed)
static int s_lap_panel = 0;

// GO! wave animation: panel 3 → panel 1 (300 ms) → panel 2 (300 ms)
enum SeqId { SEQ_NONE, SEQ_GO, SEQ_LAST_LAP };
static SeqId s_seq      = SEQ_NONE;
static int   s_seq_step = 0;



static void cmd_timer_handler(btstack_timer_source_t* ts) {
    if (s_seq == SEQ_GO) {
        if (s_seq_step == 0) {
            drawOnPanel(1, "GO!");
            s_seq_step = 1;
            btstack_run_loop_set_timer(ts, 300);
            btstack_run_loop_add_timer(ts);
            return;
        } else {
            drawOnPanel(2, "GO!");
        }
        s_seq = SEQ_NONE;
        return;
    }
    if (s_seq == SEQ_LAST_LAP) {
        // Rotate "LAST" and "LAP" across panels 1→2→3, repeating indefinitely
        // Step 0: P1=LAST  P2=blank P3=LAP
        // Step 1: P1=LAP   P2=LAST  P3=blank
        // Step 2: P1=blank P2=LAP   P3=LAST
        dmd.clear();
        switch (s_seq_step) {
        case 0: drawOnPanel(1,"LAST"); drawOnPanel(3,"LAP");  break;
        case 1: drawOnPanel(1,"LAP");  drawOnPanel(2,"LAST"); break;
        case 2: drawOnPanel(2,"LAP");  drawOnPanel(3,"LAST"); break;
        }
        s_seq_step = (s_seq_step + 1) % 3;
        btstack_run_loop_set_timer(ts, 500);
        btstack_run_loop_add_timer(ts);
        return;
    }
    s_seq = SEQ_NONE;
}

static void handle_race_cmd(uint8_t sub, const uint8_t* args, uint16_t args_len) {
    switch (sub) {
    case 0x03:
        dmd.clear();
        drawOnPanel(1,"STOP");
        drawOnPanel(2,"STOP");
        drawOnPanel(3,"STOP");
        //printf("[CMD] Stop\n");
        break;
    case 0x04:
        dmd.clear();
        drawOnPanel(1,"ABOUT");
        drawOnPanel(2,"TO");
        drawOnPanel(3,"START");
        //printf("[CMD] Get Ready\n");
        break;
    case 0x05:  // Go — wave animation
        //dmd.clear();
        drawOnPanel(3, "GO!");
        s_seq = SEQ_GO; s_seq_step = 0;
        btstack_run_loop_set_timer(&s_cmd_timer, 300);
        btstack_run_loop_add_timer(&s_cmd_timer);
       // printf("[CMD] Go\n");
        break;
    case 0x06:
        dmd.clear();
        drawOnPanel(1,"LINE");
        drawOnPanel(3,"UP");
       // printf("[CMD] Line Up\n");
        break;
    case 0x07:
        dmd.clear();
        drawOnPanel(1,"READY");
        //printf("[CMD] Ready\n");
        break;
    case 0x08:
        drawOnPanel(2,"SET");
        //printf("[CMD] Set\n");
        break;
    case 0x09:  // Countdown: 2 extra bytes = seconds remaining, MSB first
        if (args_len >= 2) {
            uint16_t secs = ((uint16_t)args[0] << 8) | args[1];
            char buf[8];
            snprintf(buf, sizeof(buf), "%u:%02u", secs / 60, secs % 60);
            dmd.clear();
            drawFullWidth(buf);
            //printf("[CMD] Countdown %u s\n", secs);
        }
        break;
    case 0x0A:  // Last Lap — flash "LAST"/"LAP" rotating across all 3 panels
        dmd.clear();
        drawOnPanel(1,"LAST");
        drawOnPanel(3,"LAP");
        s_seq = SEQ_LAST_LAP; s_seq_step = 1;
        btstack_run_loop_set_timer(&s_cmd_timer, 500);
        btstack_run_loop_add_timer(&s_cmd_timer);
       // printf("[CMD] Last Lap\n");
        break;
    case 0x0B:
        dmd.clear();
        drawOnPanel(1,"STOP");
        drawOnPanel(2,"STOP");
        drawOnPanel(3,"STOP");
        //printf("[CMD] Complete\n");
        break;
    default:
        //printf("[CMD] Unknown race sub 0x%02X\n", sub);
        break;
    }
}

static void on_ble_command(const uint8_t* data, uint16_t len) {
    if (len < 1) return;

    // Cancel any running animation before handling the new command
    btstack_run_loop_remove_timer(&s_cmd_timer);
    s_seq = SEQ_NONE;

    switch (data[0]) {
    case 0x03:  // Race status
        if (len >= 2)
            handle_race_cmd(data[1], data + 2, len - 2);
        break;

    case 0x04:  // Lap time broadcast [MS1..MS4]
        if (logoOn)
        {
            dmd.clear();
            logoOn = false;
        }
        if (len >= 5) {
            uint32_t ms = ((uint32_t)data[1] << 24) | ((uint32_t)data[2] << 16)
                        | ((uint32_t)data[3] <<  8) |  (uint32_t)data[4];
            char buf[10];
            formatLapTime(ms, buf, sizeof(buf));
            s_lap_panel = (s_lap_panel % 3) + 1;   // cycle 1→2→3→1→…
            drawOnPanel(s_lap_panel, buf);
            //printf("[CMD] Lap time %s on panel %d\n", buf, s_lap_panel);
        }
        break;

    case 0x05:  // Transponder broadcast [ID1..ID3]
        if (len >= 4) {
            uint32_t id = ((uint32_t)data[1] << 16)
                        | ((uint32_t)data[2] <<  8)
                        |  (uint32_t)data[3];
            char id_str[8];
            snprintf(id_str, sizeof(id_str), "%d", (unsigned)id);
            dmd.clear();
            drawFullWidth(id_str);
           // printf("[CMD] Transponder broadcast %d\n", (unsigned)id);
        }
        break;

    case 0x6:
        showlogo();
        break;

    default:
       // printf("[CMD] Unknown command 0x%02X\n", data[0]);
        break;
    }
}

inline void showlogo()
{
    dmd.clear();
    drawOnPanel(1,"An");
    drawOnPanel(2,"RC");
    drawOnPanel(3,"Club");
    logoOn = true;
}


#endif
