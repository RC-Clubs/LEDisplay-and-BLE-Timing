//
// Created by prima on 7/06/2026.
//

#ifndef PICODMD_TASSIE_H
#define PICODMD_TASSIE_H

#include <cmath>
#include <cstring>

#include "hub75.h"
#include "logo.h"
// ---------------------------------------------------------------------------
// Global DMD instance
// ---------------------------------------------------------------------------
static HUB75 dmd;

inline bool logoOn = false;


static int s_lap_panel = 0;
static char s_lap_times[10][14] = {"", "", "", "", "", "", "", "", "", ""};


enum SeqId { SEQ_NONE, SEQ_GO, SEQ_LAST_LAP };
static SeqId s_seq      = SEQ_NONE;
static int   s_seq_step = 0;




inline void dodmdinit()
{
    dmd.init();
}

inline void dodmdscan()
{
    dmd.refresh();
}
inline void showlogo()
{
     dmd.clear();
    // for (int y = 0; y < 84; y++) {
    //     for (int x = 0; x < 84; x++) {
    //         dmd.fb[y][x] = {
    //             logo_panel[y][x][0],
    //             logo_panel[y][x][1],
    //             logo_panel[y][x][2]
    //         };
    //     }
    // }
    //dmd.set_font_8x8(false);
    // dmd.draw_text(8,11,"Brisbane RC", GREEN,1);
    // dmd.set_font_8x8(true);
    // dmd.draw_text(20,30,"Micro", WHITE,1);
    // dmd.draw_text(20,45,"Buggy", WHITE,1);
    // dmd.draw_text(17,60,"Racing", RED,1);

    dmd.set_font_8x8(true);
    dmd.draw_text(8,11,"Brisbane", GREEN,1);

    dmd.draw_text(20,30,"MINI-Z", WHITE,1);

    dmd.draw_text(17,60,"Racing", RED,1);

    logoOn = true;
}



static void clearLaps() {
    for (int i = 0; i < 10; i++) s_lap_times[i][0] = '\0';
    s_lap_panel = 0;
}

static void cmd_timer_handler(btstack_timer_source_t* ts) {
    s_seq = SEQ_NONE;
}

static void handle_race_cmd(uint8_t sub, const uint8_t* args, uint16_t args_len) {
    switch (sub) {
    case 0x03:
        dmd.clear();
        dmd.drawFullWidth("STOP", RED,3,0);
        //printf("[CMD] Stop\n");
        break;
    case 0x04:
        {
            dmd.clear();
            dmd.drawFullWidth("ABOUT TO START",BLUE, 2,0);
            //printf("[CMD] Get Ready\n");
            break;
        }
    case 0x05:  // Go — wave animation
        dmd.clear();
        dmd.drawFullWidth( "GO", GREEN,4,1);
        // s_seq = SEQ_GO; s_seq_step = 0;
        // btstack_run_loop_set_timer(&s_cmd_timer, 300);
        // btstack_run_loop_add_timer(&s_cmd_timer);
        //printf("[CMD] Go\n");
        break;
    case 0x06:
        dmd.clear();
        dmd.drawFullWidth("LINE UP", BLUE,3);
        //printf("[CMD] Line Up\n");
        break;
    case 0x07:
        dmd.clear();
        dmd.drawFullWidth("READY",YELLOW,2,1);
        //printf("[CMD] Ready\n");
        break;
    case 0x08:
        dmd.clear();
        dmd.drawFullWidth("SET",ORANGE,3);
        //printf("[CMD] Set\n");
        break;
    case 0x09:  // Countdown: 2 extra bytes = seconds remaining, MSB first
        if (args_len >= 2) {
            uint16_t secs = ((uint16_t)args[0] << 8) | args[1];
            char buf[8];
            snprintf(buf, sizeof(buf), "%u:%02u", secs / 60, secs % 60);
            dmd.clear();
            Color c = WHITE;
            if (secs < 6) c = RED;
            dmd.drawFullWidth(buf, c , 3);
            //printf("[CMD] Countdown %u s\n", secs);
        }
        break;
    case 0x0A:  // Last Lap — flash "LAST"/"LAP" rotating across all 3 panels
        dmd.clear();
        dmd.drawFullWidth("LAST LAP",ORANGE,3);

        // s_seq = SEQ_LAST_LAP; s_seq_step = 1;
        // btstack_run_loop_set_timer(&s_cmd_timer, 500);
        // btstack_run_loop_add_timer(&s_cmd_timer);
       // printf("[CMD] Last Lap\n");
        break;
    case 0x0B:
        dmd.clear();
        dmd.drawFullWidth("STOP", RED,3,0);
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
        clearLaps();
        if (len >= 2)
            handle_race_cmd(data[1], data + 2, len - 2);
        break;

    case 0x04:  // Lap time broadcast [MS1..MS4]
        if (logoOn)
        {
           // dmd.clear();
            logoOn = false;
        }
        if (len >= 5) {
            uint32_t ms = ((uint32_t)data[1] << 24) | ((uint32_t)data[2] << 16)
                        | ((uint32_t)data[3] <<  8) |  (uint32_t)data[4];
            // Optional name follows the time; it may be absent or shorter than
            // the buffer, and is not guaranteed to be zero-terminated.
            char name[8];
            uint16_t name_len = len - 5;
            if (name_len > sizeof(name) - 1) name_len = sizeof(name) - 1;
            memcpy(name, data + 5, name_len);
            name[name_len] = '\0';

            char buf[14];
            uint32_t secs  = ms / 1000;
            uint32_t cents = (ms % 1000) / 10;
            snprintf(buf, 14, "%lu.%02lu %s", (unsigned long)secs, (unsigned long)cents, name);

            s_lap_panel = (s_lap_panel % 10) + 1;   // cycle 1→2→3→4→1→…
            strncpy(s_lap_times[s_lap_panel - 1], buf, sizeof(s_lap_times[0]));



            dmd.set_font_8x8(false); // Use small 5x7 font
            int h = dmd.font_height();

            dmd.clear();
            for (int i=0; i<10; i++) {
                if (s_lap_times[i][0]) {
                    dmd.draw_text(0, i*8, s_lap_times[i], WHITE,1);
                }
            }

            dmd.set_font_8x8(true); // Restore default font

            //printf("[CMD] Lap time %s at pos %d\n", buf, s_lap_panel);
        }
        break;

    case 0x05:  // Transponder broadcast [ID1..ID3]
        clearLaps();
        if (len >= 4) {
            uint32_t id = ((uint32_t)data[1] << 16)
                        | ((uint32_t)data[2] <<  8)
                        |  (uint32_t)data[3];
            char id_str[8];
            snprintf(id_str, sizeof(id_str), "%d", (unsigned)id);
            dmd.clear();
            dmd.drawFullWidth(id_str,WHITE,1);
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


#endif //PICODMD_TASSIE_H
