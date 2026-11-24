// Spec for the lap-name out-of-bounds read in on_ble_command (command 0x04).
//
// These tests call the firmware handler compiled from
// HUB75_84x84/hub75_8484.h. They fail while that handler copies eight name
// bytes whenever the write is at least five bytes long and then formats the
// copy with "%s". They pass once a write shorter than the fields it uses is
// rejected, and once the name passed to the formatter is terminated inside
// the destination buffer.
//
// Build and run: BLE-Reporter/test/run_lap_name_oob_test.sh

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>
#include <sys/wait.h>
#include <unistd.h>

typedef struct btstack_timer_source {
    int unused;
} btstack_timer_source_t;

extern "C" void btstack_run_loop_remove_timer(btstack_timer_source_t*) {}

btstack_timer_source_t s_cmd_timer;

// Records the strings the lap handler hands to the panel after each clear.
static std::vector<std::string> g_drawn;
static bool g_draw_ran_off_string = false;

#include "hub75.h"

HUB75::HUB75() : scan_rows(DEFAULT_SCAN_ROWS) {}

void HUB75::init() {}
void HUB75::refresh() {}
void HUB75::fill(Color) {}
void HUB75::draw_pixel(int, int, Color) {}
void HUB75::fill_rect(int, int, int, int, Color) {}

void HUB75::clear() {
    g_drawn.clear();
    g_draw_ran_off_string = false;
}

void HUB75::draw_text(int, int, const char* text, Color, int) {
    if (text == nullptr) {
        g_draw_ran_off_string = true;
        g_drawn.emplace_back();
        return;
    }
    // The real draw_text walks until a zero byte. Stop at the lap-line size
    // so a missing terminator is reported instead of scanning the test heap.
    constexpr size_t kLimit = 64;
    size_t n = 0;
    while (n < kLimit && text[n] != '\0') {
        n++;
    }
    if (n == kLimit) {
        g_draw_ran_off_string = true;
    }
    g_drawn.emplace_back(text, text + n);
}

void HUB75::drawFullWidth(const char*, Color, int, bool) {}

#include "hub75_8484.h"

static int g_failures = 0;

static void expect(bool ok, const char* name, const std::string& detail) {
    if (ok) {
        std::cout << "PASS " << name << "\n";
        return;
    }
    std::cout << "FAIL " << name;
    if (!detail.empty()) {
        std::cout << ": " << detail;
    }
    std::cout << "\n";
    g_failures++;
}

static bool drawn_contains(char marker) {
    for (const auto& line : g_drawn) {
        if (line.find(marker) != std::string::npos) {
            return true;
        }
    }
    return false;
}

static std::string drawn_joined() {
    std::string out;
    for (size_t i = 0; i < g_drawn.size(); i++) {
        if (i) out += " | ";
        out += g_drawn[i];
    }
    return out;
}

// Command 0x03 with no subcommand clears stored lap lines.
static void clear_laps() {
    const uint8_t clear[] = {0x03};
    on_ble_command(clear, sizeof(clear));
    g_drawn.clear();
    g_draw_ran_off_string = false;
}

// A name that already contains a zero byte is within the eight-byte copy and
// must still be shown. This stays green on the unfixed handler.
static void test_interior_nul_name_is_displayed() {
    clear_laps();
    uint8_t packet[13] = {
        0x04, 0x00, 0x00, 0x00, 0x00,
        'C', 'A', 'R', '\0', 'Z', 'Z', 'Z', 'Z'
    };
    on_ble_command(packet, sizeof(packet));
    const bool shown = drawn_contains('C') && !drawn_contains('Z') && !g_draw_ran_off_string;
    expect(shown, "test_interior_nul_name_is_displayed",
           "drawn=\"" + drawn_joined() + "\"");
}

// The ATT write callback is only allowed to read `len` bytes (btstack passes
// request_len - 3). Bytes after that are leftover contents of the fixed
// request buffer. They must not be copied onto the lap line.
static void test_bytes_past_write_are_not_displayed() {
    clear_laps();
    // Value length 11: type + 4 time bytes + 6 name bytes. The handler's
    // eight-byte copy reaches two bytes past the value. Those two bytes are
    // leftover buffer contents, then a zero so the formatter stops inside the
    // name array and this case can be observed on the panel.
    constexpr uint16_t len = 11;
    uint8_t buffer[len + 2];
    std::memset(buffer, 0, sizeof(buffer));
    buffer[0] = 0x04;
    for (int i = 0; i < 6; i++) {
        buffer[5 + i] = 'N';
    }
    buffer[len] = 'Z';
    buffer[len + 1] = '\0';

    on_ble_command(buffer, len);

    const bool clean = !drawn_contains('Z') && !g_draw_ran_off_string;
    expect(clean, "test_bytes_past_write_are_not_displayed",
           "drawn=\"" + drawn_joined() + "\"");
}

static int run_in_child(void (*fn)()) {
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return 1;
    }
    if (pid == 0) {
        fn();
        _exit(0);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) {
        perror("waitpid");
        return 1;
    }
    return (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 0 : 1;
}

// A five-byte lap write has no name field. Reading data[5] .. data[12] walks
// off the end of the value the stack delivered.
static void child_short_write() {
    uint8_t* packet = static_cast<uint8_t*>(std::malloc(5));
    if (packet == nullptr) _exit(2);
    packet[0] = 0x04;
    packet[1] = packet[2] = packet[3] = packet[4] = 0;
    on_ble_command(packet, 5);
    std::free(packet);
}

static void test_short_write_does_not_read_past_end() {
    const int rc = run_in_child(child_short_write);
    expect(rc == 0, "test_short_write_does_not_read_past_end",
           "handler read past the five-byte write");
}

// Thirteen-byte write: type, four time bytes, eight non-zero name bytes.
// The eight-byte array is passed to "%s" with no terminator, so the formatter
// keeps scanning until it finds a zero byte.
static void child_unterminated_name() {
    uint8_t packet[13];
    packet[0] = 0x04;
    packet[1] = packet[2] = packet[3] = packet[4] = 0;
    for (int i = 0; i < 8; i++) {
        packet[5 + i] = 'A';
    }
    on_ble_command(packet, sizeof(packet));
}

static void test_unterminated_name_is_not_scanned_past_buffer() {
    const int rc = run_in_child(child_unterminated_name);
    expect(rc == 0, "test_unterminated_name_is_not_scanned_past_buffer",
           "formatter read past the eight-byte name");
}

int main() {
    test_interior_nul_name_is_displayed();
    test_bytes_past_write_are_not_displayed();
    test_short_write_does_not_read_past_end();
    test_unterminated_name_is_not_scanned_past_buffer();
    if (g_failures != 0) {
        std::cout << g_failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "all tests passed\n";
    return 0;
}
