//
// Created by prima on 7/06/2026.
//

#ifndef PICODMD_TASSIE_H
#define PICODMD_TASSIE_H

#define IR_RECEIVER_PIN   21
#define ACTIVELED_PIN     20

// #define IR_RECEIVER_PIN   8
// #define ACTIVELED_PIN     9

#include "hub75.h"
#include "tassielogo.h"
// ---------------------------------------------------------------------------
// Global DMD instance
// ---------------------------------------------------------------------------
static HUB75 dmd;

inline bool logoOn = false;
static void drawFullWidth(const char* text, Color c);

inline void dodmdinit()
{
    gpio_set_dir(22, GPIO_OUT);
    gpio_put(22, 1);
    dmd.init();
}

inline void dodmdscan()
{
    dmd.refresh();
}
void showlogo();

// Draw text centred across the full display width.
// If it's wider than the panel, split it across multiple lines (word wrap).
static void drawFullWidth(const char* text, Color c) {
    if (!text || !*text) return;

    int panelWidth = dmd.width();
    int panelHeight = dmd.height();
    int fontH = dmd.font_height();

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
            int candidateWidth = dmd.string_width(tempBuf);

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

            int w = dmd.string_width(lineBuf);
            int x = (panelWidth - w) / 2;
            int y = startY + i * (fontH + gap);
            dmd.draw_text(x > 0 ? x : 0, y, lineBuf, c);
        }
    }
}



// Cycling for lap time display position (1=TL, 2=TR, 3=BL, 4=BR)
static int s_lap_panel = 0;
static char s_lap_times[4][10] = {"", "", "", ""};

static void clearLaps() {
    for (int i = 0; i < 4; i++) s_lap_times[i][0] = '\0';
    s_lap_panel = 0;
}

// GO! wave animation: panel 3 → panel 1 (300 ms) → panel 2 (300 ms)
enum SeqId { SEQ_NONE, SEQ_GO, SEQ_LAST_LAP };
static SeqId s_seq      = SEQ_NONE;
static int   s_seq_step = 0;




static void cmd_timer_handler(btstack_timer_source_t* ts) {
    s_seq = SEQ_NONE;
}

static void handle_race_cmd(uint8_t sub, const uint8_t* args, uint16_t args_len) {
    switch (sub) {
    case 0x03:
        dmd.clear();
        drawFullWidth("STOP", RED);
        //printf("[CMD] Stop\n");
        break;
    case 0x04:
        {
            dmd.clear();
            drawFullWidth("ABOUT TO START",BLUE);
            //printf("[CMD] Get Ready\n");
            break;
        }
    case 0x05:  // Go — wave animation
        dmd.clear();
        drawFullWidth( "GO!", GREEN);
        // s_seq = SEQ_GO; s_seq_step = 0;
        // btstack_run_loop_set_timer(&s_cmd_timer, 300);
        // btstack_run_loop_add_timer(&s_cmd_timer);
        //printf("[CMD] Go\n");
        break;
    case 0x06:
        dmd.clear();
        drawFullWidth("LINE UP", BLUE);
        //printf("[CMD] Line Up\n");
        break;
    case 0x07:
        dmd.clear();
        drawFullWidth("READY",YELLOW);
        //printf("[CMD] Ready\n");
        break;
    case 0x08:
        dmd.clear();
        drawFullWidth("SET",ORANGE);
        //printf("[CMD] Set\n");
        break;
    case 0x09:  // Countdown: 2 extra bytes = seconds remaining, MSB first
        if (args_len >= 2) {
            uint16_t secs = ((uint16_t)args[0] << 8) | args[1];
            char buf[8];
            snprintf(buf, sizeof(buf), "%u:%02u", secs / 60, secs % 60);
            dmd.clear();
            drawFullWidth(buf,WHITE);
            //printf("[CMD] Countdown %u s\n", secs);
        }
        break;
    case 0x0A:  // Last Lap — flash "LAST"/"LAP" rotating across all 3 panels
        dmd.clear();
        drawFullWidth("LAST LAP",ORANGE);

        // s_seq = SEQ_LAST_LAP; s_seq_step = 1;
        // btstack_run_loop_set_timer(&s_cmd_timer, 500);
        // btstack_run_loop_add_timer(&s_cmd_timer);
       // printf("[CMD] Last Lap\n");
        break;
    case 0x0B:
        dmd.clear();
        drawFullWidth("STOP", RED);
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
            char buf[10];
            formatLapTime(ms, buf, sizeof(buf));
            s_lap_panel = (s_lap_panel % 4) + 1;   // cycle 1→2→3→4→1→…
            strncpy(s_lap_times[s_lap_panel - 1], buf, sizeof(s_lap_times[0]));

            dmd.set_font_8x8(false); // Use small 5x7 font
            int h = dmd.font_height();

            if (s_lap_panel <= 2) {
                // Top row (pos 1 and 2)
                dmd.fill_rect(0, 0, dmd.width(), h, {0,0,0});
                // Redraw pos 1
                if (s_lap_times[0][0]) {
                    dmd.draw_text(0, 0, s_lap_times[0], WHITE);
                }
                // Redraw pos 2
                if (s_lap_times[1][0]) {
                    int w2 = dmd.string_width(s_lap_times[1]);
                   dmd.draw_text(dmd.width() - w2, 0, s_lap_times[1], WHITE);
                }
            } else {
                // Bottom row (pos 3 and 4)
                int y = dmd.height() - h;
                dmd.fill_rect(0, y, dmd.width(), h, {0,0,0});
                // Redraw pos 3
                if (s_lap_times[2][0]) {
                    dmd.draw_text(0, y, s_lap_times[2], WHITE);
                }
                // Redraw pos 4
                if (s_lap_times[3][0]) {
                    int w4 = dmd.string_width(s_lap_times[3]);
                    dmd.draw_text(dmd.width() - w4, y, s_lap_times[3], WHITE);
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
            drawFullWidth(id_str,WHITE);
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
    // Load Tassie Logo
    for (int y = 0; y < 32; y++) {
        for (int x = 0; x < 64; x++) {
            dmd.fb[y][x] = {
                logo_panel[y][x][0],
                logo_panel[y][x][1],
                logo_panel[y][x][2]
            };
        }
    }
    logoOn = true;
}


#endif //PICODMD_TASSIE_H
