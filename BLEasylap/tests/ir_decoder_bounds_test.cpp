// Bounds tests for the EasyLap infrared decoder in BLEasylap/main.cpp.
//
// They compile that file and drive decodeIR with the same durations core 1
// computes from the PIO RX FIFO (raw count + 4). Rising-edge gaps come from a
// cycle-accurate model of ir_timing.pio at the 2 MHz state-machine clock that
// program configures.
//
// Required behavior (these checks fail until the firmware does this):
//   * After every sample, the bit index is in 0..31.
//   * A sample whose rounded width is 15 us while the index is 0 resets the
//     decoder to WAITING_FOR_PACKET, leaves the index at 0, and stores no bit.
//   * A later sample must not store 0 or 1 before bits[0], including when
//     earlier 15 us samples would have walked the index backward.
//   * Widths that fall inside the array still store bits: a 10 us gap stores
//     one 1, and a 20 us gap stores a 0 followed by a 1.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#define main firmware_main
#include "main.cpp"
#undef main

namespace {

constexpr int kHighUs = 1;
constexpr int kPrefix = 64;

struct Image {
    unsigned char prefix[kPrefix];
    unsigned char bit_bytes[50];
    int bit_pos;
    int decoder_state;
};

unsigned char* bits_bytes() {
    return reinterpret_cast<unsigned char*>(const_cast<bool*>(bits));
}

bool object_contains(const volatile void* obj, size_t size, const unsigned char* p) {
    auto* begin = reinterpret_cast<const volatile unsigned char*>(obj);
    return p >= begin && p < begin + size;
}

bool is_index_or_state_byte(const unsigned char* p) {
    return object_contains(&bitPos, sizeof(bitPos), p) ||
           object_contains(&state, sizeof(state), p);
}

Image capture() {
    Image image{};
    unsigned char* base = bits_bytes();
    std::memcpy(image.prefix, base - kPrefix, kPrefix);
    std::memcpy(image.bit_bytes, base, 50);
    image.bit_pos = bitPos;
    image.decoder_state = static_cast<int>(state);
    return image;
}

void arm_waiting() {
    resetDecoder(false);
    unsigned char* base = bits_bytes();
    for (int i = 0; i < 50; ++i) base[i] = 0xA5;
    // Poison bytes before the array so a 0-store and a 1-store are both visible.
    // Skip the index and state objects; those are allowed to change only to the
    // values the checks below require.
    for (int delta = -kPrefix; delta < 0; ++delta) {
        unsigned char* p = base + delta;
        if (is_index_or_state_byte(p)) continue;
        *p = 0x3C;
    }
}

const char* state_name(int value) {
    switch (value) {
    case IDLE: return "IDLE";
    case WAITING_FOR_PACKET: return "WAITING_FOR_PACKET";
    case RECEIVING_BITS: return "RECEIVING_BITS";
    case PROCESS_PACKET: return "PROCESS_PACKET";
    default: return "UNKNOWN";
    }
}

// core1_entry adds 4 to each PIO RX word before decodeIR.
void accept_pio_sample(uint32_t raw_fifo_word) {
    uint32_t duration = raw_fifo_word + 4;
    decodeIR(duration);
}

// ir_timing.pio, one instruction per state-machine cycle.
// At the configured 2 MHz clock, two cycles are one microsecond.
// PC follows the instruction order in that file:
//   0 wait 0 pin 0
//   1 wait 1 pin 0
//   2 mov x, ~null
//   3 jmp pin, high_dec
//   4 jmp low_phase
//   5 jmp x--, high_phase
//   6 jmp pin, got_edge
//   7 jmp x--, low_phase
//   8 jmp measure
//   9 mov isr, ~x
//  10 push noblock
//  11 jmp measure
std::vector<uint32_t> simulate_rising_edges(const std::vector<int>& rise_us, int high_us) {
    const int high_cycles = high_us * 2;
    std::vector<int> rise_cycles;
    rise_cycles.reserve(rise_us.size());
    int max_cycle = 0;
    for (int us : rise_us) {
        int cycle = us * 2;
        rise_cycles.push_back(cycle);
        if (cycle + high_cycles + 40 > max_cycle) max_cycle = cycle + high_cycles + 40;
    }

    auto pin_at = [&](int cycle) {
        for (int rise : rise_cycles) {
            if (rise <= cycle && cycle < rise + high_cycles) return 1;
        }
        return 0;
    };

    int pc = 0;
    uint32_t x = 0;
    uint32_t isr = 0;
    std::vector<uint32_t> fifo;
    for (int cycle = 0; cycle < max_cycle; ++cycle) {
        const int pin = pin_at(cycle);
        switch (pc) {
        case 0:
            if (pin == 0) pc = 1;
            break;
        case 1:
            if (pin == 1) pc = 2;
            break;
        case 2:
            x = 0xFFFFFFFFu;
            pc = 3;
            break;
        case 3:
            pc = pin ? 5 : 4;
            break;
        case 4:
            pc = 6;
            break;
        case 5: {
            uint32_t before = x;
            x = x - 1u;
            pc = (before != 0u) ? 3 : 6;
            break;
        }
        case 6:
            pc = pin ? 9 : 7;
            break;
        case 7: {
            uint32_t before = x;
            x = x - 1u;
            pc = (before != 0u) ? 6 : 8;
            break;
        }
        case 8:
            pc = 2;
            break;
        case 9:
            isr = ~x;
            pc = 10;
            break;
        case 10:
            fifo.push_back(isr);
            pc = 11;
            break;
        case 11:
            pc = 2;
            break;
        default:
            break;
        }
    }
    return fifo;
}

uint32_t steady_raw_count(int gap_us, int high_us = kHighUs) {
    std::vector<int> rises;
    int t = 30;
    for (int i = 0; i < 4; ++i) {
        rises.push_back(t);
        t += gap_us;
    }
    std::vector<uint32_t> fifo = simulate_rising_edges(rises, high_us);
    if (fifo.size() < 2) return 0xFFFFFFFFu;
    return fifo.back();
}

std::vector<int> edges_for_gaps(const std::vector<int>& gaps_us) {
    std::vector<int> rises;
    int t = 30;
    rises.push_back(t);
    for (int gap : gaps_us) {
        t += gap;
        rises.push_back(t);
    }
    return rises;
}

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL %s\n", message.c_str());
        return false;
    }
    return true;
}

bool expect_state(int expected) {
    if (static_cast<int>(state) != expected) {
        std::fprintf(stderr, "FAIL state: actual %s (%d) expected %s (%d), bitPos %d\n",
                     state_name(static_cast<int>(state)), static_cast<int>(state),
                     state_name(expected), expected, static_cast<int>(bitPos));
        return false;
    }
    return true;
}

bool expect_bit_pos(int expected) {
    if (bitPos != expected) {
        std::fprintf(stderr, "FAIL bitPos: actual %d expected %d, state %s\n",
                     static_cast<int>(bitPos), expected, state_name(static_cast<int>(state)));
        return false;
    }
    return true;
}

bool expect_index_in_range(const char* where) {
    if (bitPos < 0 || bitPos > 31) {
        std::fprintf(stderr, "FAIL %s: bitPos %d is outside 0..31, state %s\n",
                     where, static_cast<int>(bitPos), state_name(static_cast<int>(state)));
        return false;
    }
    return true;
}

bool bits_unchanged(const Image& before) {
    bool ok = true;
    unsigned char* now = bits_bytes();
    for (int i = 0; i < 50; ++i) {
        if (now[i] != before.bit_bytes[i]) {
            std::fprintf(stderr, "FAIL bits[%d] changed 0x%02x -> 0x%02x\n",
                         i, before.bit_bytes[i], now[i]);
            ok = false;
        }
    }
    return ok;
}

bool prefix_outside_index_and_state_unchanged(const Image& before) {
    bool ok = true;
    unsigned char* base = bits_bytes();
    for (int delta = -kPrefix; delta < 0; ++delta) {
        unsigned char* p = base + delta;
        unsigned char now = *p;
        unsigned char old = before.prefix[delta + kPrefix];
        if (now == old) continue;
        if (is_index_or_state_byte(p)) continue;
        std::fprintf(stderr,
                     "FAIL byte %d before bits[0] changed 0x%02x -> 0x%02x (addr %p)\n",
                     -delta, old, now, static_cast<void*>(p));
        ok = false;
    }
    return ok;
}

void print_layout() {
    unsigned char* base = bits_bytes();
    auto show = [&](const char* name, const volatile void* addr) {
        auto* bytes = reinterpret_cast<const volatile unsigned char*>(addr);
        auto delta = bytes - base;
        std::printf("layout %s delta_from_bits=%ld addr=%p\n", name,
                    static_cast<long>(delta),
                    const_cast<void*>(static_cast<const volatile void*>(bytes)));
    };
    show("bitPos", &bitPos);
    show("bits", bits);
    show("dataBytes", dataBytes);
    show("state", &state);
    show("s_scan_timer", &s_scan_timer);
    show("s_heartbeat_timer", &s_heartbeat_timer);
    show("s_cmd_timer", &s_cmd_timer);
    show("transponders", transponders);
    show("msLedTime", &msLedTime);
    show("ir_sm", &ir_sm);
    std::printf("sizeof bool=%zu sizeof bitPos=%zu\n", sizeof(bool), sizeof(bitPos));
}

bool feed_waveform(const std::vector<int>& gaps_us, bool check_each_sample) {
    std::vector<int> rises = edges_for_gaps(gaps_us);
    std::vector<uint32_t> fifo = simulate_rising_edges(rises, kHighUs);
    if (!expect(fifo.size() == gaps_us.size(),
                "PIO model did not emit one count per rising-edge gap")) {
        std::fprintf(stderr, "  gaps %zu fifo %zu\n", gaps_us.size(), fifo.size());
        return false;
    }
    bool ok = true;
    for (size_t i = 0; i < fifo.size(); ++i) {
        accept_pio_sample(fifo[i]);
        if (check_each_sample) {
            char where[64];
            std::snprintf(where, sizeof(where), "after gap[%zu]=%d us (raw %u)",
                          i, gaps_us[i], fifo[i]);
            ok = expect_index_in_range(where) && ok;
        }
    }
    return ok;
}

bool quantizer_maps_attack_window_to_15() {
    bool ok = true;
    for (uint32_t n = 13; n <= 17; ++n) {
        uint32_t rounded = roundToNearest5Int(n);
        if (rounded != 15) {
            std::fprintf(stderr, "FAIL roundToNearest5Int(%u)=%u, expected 15\n", n, rounded);
            ok = false;
        }
    }
    struct Sample {
        uint32_t in;
        uint32_t out;
    };
    const Sample edges[] = {{12, 10}, {18, 20}, {400, 400}, {403, 405}, {500, 500}};
    for (const Sample& sample : edges) {
        uint32_t rounded = roundToNearest5Int(sample.in);
        if (rounded != sample.out) {
            std::fprintf(stderr, "FAIL roundToNearest5Int(%u)=%u, expected %u\n",
                         sample.in, rounded, sample.out);
            ok = false;
        }
    }
    return ok;
}

bool pio_rising_gap_compensation() {
    bool ok = true;
    for (int gap = 8; gap <= 60; ++gap) {
        uint32_t raw = steady_raw_count(gap);
        if (raw + 4u != static_cast<uint32_t>(gap)) {
            std::fprintf(stderr, "FAIL steady gap %d us -> raw %u, raw+4=%u\n",
                         gap, raw, raw + 4u);
            ok = false;
        }
    }
    for (int gap = 13; gap <= 17; ++gap) {
        uint32_t compensated = steady_raw_count(gap) + 4u;
        uint32_t rounded = roundToNearest5Int(compensated);
        if (rounded != 15) {
            std::fprintf(stderr,
                         "FAIL gap %d us compensates to %u and rounds to %u, expected 15\n",
                         gap, compensated, rounded);
            ok = false;
        }
    }
    uint32_t gap500 = roundToNearest5Int(steady_raw_count(500) + 4u);
    uint32_t gap403 = roundToNearest5Int(steady_raw_count(403) + 4u);
    uint32_t gap400 = roundToNearest5Int(steady_raw_count(400) + 4u);
    ok = expect(gap500 > 400, "500 us gap does not clear the >400 entry test") && ok;
    ok = expect(gap403 > 400, "403 us gap does not clear the >400 entry test") && ok;
    ok = expect(gap400 == 400, "400 us gap should round to 400 and not enter receiving") && ok;

    // After a long gap the next 15 us edges alternate by one count because the
    // edge phase slips against the 2-cycle measurement loop. Both phases still
    // have to round to 15, which is the decrement input.
    std::vector<int> rises = edges_for_gaps({20, 500, 15, 15, 15, 15});
    std::vector<uint32_t> fifo = simulate_rising_edges(rises, kHighUs);
    ok = expect(fifo.size() == 6, "phase waveform did not emit one count per gap") && ok;
    if (fifo.size() == 6) {
        uint32_t entered = roundToNearest5Int(fifo[1] + 4u);
        ok = expect(entered > 400, "long gap in the attack waveform did not enter receiving") && ok;
        for (size_t i = 2; i < fifo.size(); ++i) {
            uint32_t rounded = roundToNearest5Int(fifo[i] + 4u);
            if (rounded != 15) {
                std::fprintf(stderr,
                             "FAIL post-gap 15 us sample %zu raw %u rounds to %u, expected 15\n",
                             i, fifo[i], rounded);
                ok = false;
            }
        }
    }
    return ok;
}

bool decoder_idle_image_preserved(const Image& armed) {
    bool ok = true;
    ok = expect_bit_pos(0) && ok;
    ok = expect_state(WAITING_FOR_PACKET) && ok;
    ok = bits_unchanged(armed) && ok;
    ok = prefix_outside_index_and_state_unchanged(armed) && ok;
    return ok;
}

bool gap_over_400_then_15us_resets_instead_of_decrement() {
    arm_waiting();
    Image armed = capture();
    // Warmup interval is the first measured gap after PIO sync. It stays under
    // the entry threshold. The 500 us gap enters receiving. The 15 us gap is
    // the steady-state interval that rounds to 15.
    bool ok = feed_waveform({20, 500, 15}, true);
    ok = decoder_idle_image_preserved(armed) && ok;
    return ok;
}

bool repeated_15us_pulses_do_not_walk_below_zero() {
    arm_waiting();
    Image armed = capture();
    std::vector<int> gaps = {20, 500};
    for (int i = 0; i < 16; ++i) gaps.push_back(15);
    bool ok = feed_waveform(gaps, true);
    ok = decoder_idle_image_preserved(armed) && ok;
    return ok;
}

bool underflow_then_medium_pulse_does_not_write_before_bits() {
    arm_waiting();
    Image armed = capture();
    std::vector<int> gaps = {20, 500};
    // One 15 us gap walks one byte back; sixteen walk further. The following
    // widths are inside the 20..400 us store window and exercise both the
    // 0-bit store (duration > 15) and the 1-bit store (the remainder).
    gaps.push_back(15);
    gaps.push_back(30);
    // Forty more 15 us gaps walk the index back through the bytes that sit
    // ahead of bits[] (padding, the bit index, and the timer objects).
    for (int i = 0; i < 40; ++i) gaps.push_back(15);
    gaps.push_back(50);
    bool ok = feed_waveform(gaps, true);
    ok = decoder_idle_image_preserved(armed) && ok;
    return ok;
}

bool durations_13_through_17_at_index_zero_reset() {
    bool ok = true;
    for (uint32_t duration = 13; duration <= 17; ++duration) {
        arm_waiting();
        Image armed = capture();
        decodeIR(500);
        if (state != RECEIVING_BITS || bitPos != 0) {
            std::fprintf(stderr,
                         "FAIL harness: 500 us sample left state %s bitPos %d\n",
                         state_name(static_cast<int>(state)), static_cast<int>(bitPos));
            ok = false;
            continue;
        }
        decodeIR(duration);
        if (roundToNearest5Int(duration) != 15) {
            std::fprintf(stderr, "FAIL harness: %u did not round to 15\n", duration);
            ok = false;
        }
        if (!decoder_idle_image_preserved(armed)) {
            std::fprintf(stderr, "  while applying compensated duration %u\n", duration);
            ok = false;
        }
    }
    return ok;
}

bool ten_and_twenty_microsecond_gaps_store_inside_the_array() {
    bool ok = true;

    arm_waiting();
    Image armed = capture();
    ok = feed_waveform({20, 500, 10}, false) && ok;
    ok = expect_state(RECEIVING_BITS) && ok;
    ok = expect_bit_pos(1) && ok;
    ok = expect(bits_bytes()[0] == 1, "10 us gap should store a 1 at bits[0]") && ok;
    for (int i = 1; i < 50; ++i) {
        if (bits_bytes()[i] != armed.bit_bytes[i]) {
            std::fprintf(stderr, "FAIL 10 us gap wrote bits[%d]\n", i);
            ok = false;
        }
    }
    ok = prefix_outside_index_and_state_unchanged(armed) && ok;

    arm_waiting();
    armed = capture();
    ok = feed_waveform({20, 500, 20}, false) && ok;
    ok = expect_state(RECEIVING_BITS) && ok;
    ok = expect_bit_pos(2) && ok;
    ok = expect(bits_bytes()[0] == 0, "20 us gap should store a 0 at bits[0]") && ok;
    ok = expect(bits_bytes()[1] == 1, "20 us gap should store a 1 at bits[1]") && ok;
    for (int i = 2; i < 50; ++i) {
        if (bits_bytes()[i] != armed.bit_bytes[i]) {
            std::fprintf(stderr, "FAIL 20 us gap wrote bits[%d]\n", i);
            ok = false;
        }
    }
    ok = prefix_outside_index_and_state_unchanged(armed) && ok;
    return ok;
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    print_layout();
    struct Case {
        const char* name;
        bool (*fn)();
    };
    const Case cases[] = {
        {"quantizer_maps_attack_window_to_15", quantizer_maps_attack_window_to_15},
        {"pio_rising_gap_compensation", pio_rising_gap_compensation},
        {"gap_over_400_then_15us_resets_instead_of_decrement",
         gap_over_400_then_15us_resets_instead_of_decrement},
        {"repeated_15us_pulses_do_not_walk_below_zero",
         repeated_15us_pulses_do_not_walk_below_zero},
        {"underflow_then_medium_pulse_does_not_write_before_bits",
         underflow_then_medium_pulse_does_not_write_before_bits},
        {"durations_13_through_17_at_index_zero_reset",
         durations_13_through_17_at_index_zero_reset},
        {"ten_and_twenty_microsecond_gaps_store_inside_the_array",
         ten_and_twenty_microsecond_gaps_store_inside_the_array},
    };

    int failed = 0;
    for (const Case& test : cases) {
        std::printf("RUN %s\n", test.name);
        bool passed = test.fn();
        std::printf("%s %s\n", passed ? "PASS" : "FAIL", test.name);
        if (!passed) ++failed;
    }
    std::printf("%d failed, %d passed\n", failed,
                static_cast<int>(sizeof(cases) / sizeof(cases[0])) - failed);
    return failed == 0 ? 0 : 1;
}
