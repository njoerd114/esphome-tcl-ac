// Host test for the 0x0A energy counter decoder.
//
// The decoder lives in components/tcl_ac/tcl_ac_energy.h so it can be tested
// without ESPHome. The fixtures are the real 0x0A replies recorded in
// captures/2026-12-15-A-*.jsonl and captures/2026-12-15-B-*.jsonl.
//
// Build and run:
//   c++ -std=c++11 -Wall -o energy_test tests/test_energy_decode.cpp && ./energy_test

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../components/tcl_ac/tcl_ac_energy.h"

using esphome::tcl_ac::decode_energy;
using esphome::tcl_ac::energy_delta;
using esphome::tcl_ac::energy_update;
using esphome::tcl_ac::EnergyAction;
using esphome::tcl_ac::EnergyDelta;
using esphome::tcl_ac::EnergyReading;
using esphome::tcl_ac::EnergyState;
using esphome::tcl_ac::EnergyUpdate;

namespace {

struct Fixture {
  const char *capture;   // "A" or "B"
  const char *frame;     // full frame hex: header + 45 payload bytes + checksum
  uint64_t counter;      // expected energy counter, 1e-6 kWh units
  uint16_t tick;         // expected tick counter
};

// The 23 recorded 0x0A replies. Capture A is the fan-only test, capture B the
// heating run. See POWER_ANALYSIS.md.
const Fixture FIXTURES[] = {
    {"A", "BB01000A2D04000C55000000000000000000000045028BBF0000000000000000000000000000000000000000000000000000B3", 550245, 49035},
    {"A", "BB01000A2D04000C55000000000000000000000045028CBF0000000000000000000000000000000000000000000000000000B4", 550245, 49036},
    {"A", "BB01000A2D04000C55000000000000000000000045028CBF0000000000000000000000000000000000000000000000000000B4", 550245, 49036},
    {"A", "BB01000A2D04000C55000000000000000000000045028DBF0000000000000000000000000000000000000000000000000000B5", 550245, 49037},
    {"A", "BB01000A2D04000C55000000000000000000000045028DBF0000000000000000000000000000000000000000000000000000B5", 550245, 49037},
    {"A", "BB01000A2D04000C55000000000000000000000045028EBF0000000000000000000000000000000000000000000000000000B6", 550245, 49038},
    {"A", "BB01000A2D04000C55000000000000000000000045028EBF0000000000000000000000000000000000000000000000000000B6", 550245, 49038},
    {"B", "BB01000A2D04000C55000000000000000000000045028FBF0000000000000000000000000000000000000000000000000000B7", 550245, 49039},
    {"B", "BB01000A2D04000C55000000000000000000000045028FBF0000000000000000000000000000000000000000000000000000B7", 550245, 49039},
    {"B", "BB01000A2D04000C550000000000000000000000187790BF000000000000000000000000000000000000000000000000000080", 557718, 49040},
    {"B", "BB01000A2D04000C550000000000000000000000187790BF000000000000000000000000000000000000000000000000000080", 557718, 49040},
    {"B", "BB01000A2D04000C550000000000000000000000559291BF000000000000000000000000000000000000000000000000000029", 559255, 49041},
    {"B", "BB01000A2D04000C550000000000000000000000559291BF000000000000000000000000000000000000000000000000000029", 559255, 49041},
    {"B", "BB01000A2D04000C560000000000000000000000603892BF0000000000000000000000000000000000000000000000000000B6", 563860, 49042},
    {"B", "BB01000A2D04000C560000000000000000000000603892BF0000000000000000000000000000000000000000000000000000B6", 563860, 49042},
    {"B", "BB01000A2D04000C580000000000000000000000606693BF0000000000000000000000000000000000000000000000000000E7", 586660, 49043},
    {"B", "BB01000A2D04000C580000000000000000000000606693BF0000000000000000000000000000000000000000000000000000E7", 586660, 49043},
    {"B", "BB01000A2D04000C610000000000000000000000836194BF00000000000000000000000000000000000000000000000000003D", 616183, 49044},
    {"B", "BB01000A2D04000C610000000000000000000000836194BF00000000000000000000000000000000000000000000000000003D", 616183, 49044},
    {"B", "BB01000A2D04000C650000000000000000000000970495BF000000000000000000000000000000000000000000000000000049", 650497, 49045},
    {"B", "BB01000A2D04000C680000000000000000000000688596BF000000000000000000000000000000000000000000000000000039", 688568, 49046},
    {"B", "BB01000A2D04000C680000000000000000000000688596BF000000000000000000000000000000000000000000000000000039", 688568, 49046},
    {"B", "BB01000A2D04000C720000000000000000000000644197BF0000000000000000000000000000000000000000000000000000EA", 724164, 49047},
};

// Expected average active power per tick in capture B, in watts.
const float EXPECTED_POWERS[] = {224.19f, 46.11f, 138.15f, 684.00f, 885.69f, 1029.42f, 1142.13f, 1067.88f};

std::vector<uint8_t> from_hex(const char *hex) {
  std::vector<uint8_t> out;
  int high = -1;
  for (const char *c = hex; *c != '\0'; c++) {
    int v;
    if (*c >= '0' && *c <= '9')
      v = *c - '0';
    else if (*c >= 'a' && *c <= 'f')
      v = *c - 'a' + 10;
    else if (*c >= 'A' && *c <= 'F')
      v = *c - 'A' + 10;
    else
      continue;
    if (high < 0) {
      high = v;
    } else {
      out.push_back(static_cast<uint8_t>((high << 4) | v));
      high = -1;
    }
  }
  return out;
}

// The 45 payload bytes of a 0x0A reply: skip the 5-byte header and the
// trailing checksum byte.
std::vector<uint8_t> payload_of(const Fixture &f) {
  std::vector<uint8_t> frame = from_hex(f.frame);
  return std::vector<uint8_t>(frame.begin() + 5, frame.end() - 1);
}

bool near(float a, float b, float eps = 0.01f) {
  float d = a - b;
  if (d < 0)
    d = -d;
  return d <= eps;
}

int failures = 0;

void check(bool condition, const char *what) {
  if (!condition) {
    std::printf("FAIL: %s\n", what);
    failures++;
  }
}

// The fixtures are the literal frames from the captures. If one is mistyped
// the XOR checksum catches it, so a typo cannot masquerade as a decode bug.
void test_fixtures_have_valid_checksum() {
  for (const Fixture &f : FIXTURES) {
    std::vector<uint8_t> frame = from_hex(f.frame);
    check(frame.size() == 51, "fixture is 51 bytes");
    uint8_t cs = 0;
    for (size_t i = 0; i + 1 < frame.size(); i++)
      cs ^= frame[i];
    check(cs == frame.back(), "fixture checksum is valid");
  }
}

// Pins the BCD digit order. Swapping the middle and low pair would still give
// a plausible-looking counter, so this is checked against the real frames.
void test_decode_all_frames() {
  for (const Fixture &f : FIXTURES) {
    std::vector<uint8_t> payload = payload_of(f);
    EnergyReading reading{};
    check(decode_energy(payload.data(), &reading), "decode_energy accepts a real frame");
    check(reading.counter == f.counter, "decoded counter matches the capture");
    check(reading.tick == f.tick, "decoded tick matches the capture");
  }
}

// A corrupt energy byte must be rejected outright, not decoded into a large
// bogus counter that would look like a rollover.
void test_decode_rejects_invalid_bcd() {
  {
    std::vector<uint8_t> payload = payload_of(FIXTURES[0]);
    payload[15] = 0x1A;  // low nibble 0xA
    EnergyReading reading{};
    check(!decode_energy(payload.data(), &reading), "payload[15] with nibble 0xA is rejected");
  }
  {
    std::vector<uint8_t> payload = payload_of(FIXTURES[0]);
    payload[3] = 0x5F;  // low nibble 0xF
    EnergyReading reading{};
    check(!decode_energy(payload.data(), &reading), "payload[3] with nibble 0xF is rejected");
  }
  {
    std::vector<uint8_t> payload = payload_of(FIXTURES[0]);
    payload[6] = 0xAA;  // whole-kWh byte
    EnergyReading reading{};
    check(!decode_energy(payload.data(), &reading), "payload[6] with nibble 0xA is rejected");
  }
}

// A reply that carries no data has a different marker in payload[2]. It must
// be rejected, not decoded into a zero counter that looks like a reset.
void test_decode_rejects_wrong_markers() {
  {
    std::vector<uint8_t> payload = payload_of(FIXTURES[0]);
    payload[2] = 0x04;  // "no data" marker instead of "counters present"
    EnergyReading reading{};
    check(!decode_energy(payload.data(), &reading), "payload[2] == 0x04 is rejected");
  }
  {
    std::vector<uint8_t> payload = payload_of(FIXTURES[0]);
    payload[0] = 0x05;
    EnergyReading reading{};
    check(!decode_energy(payload.data(), &reading), "payload[0] != 0x04 is rejected");
  }
}

// The power derived from two consecutive ticks of capture B.
void test_delta_power_values() {
  size_t expected = 0;
  for (size_t i = 1; i < sizeof(FIXTURES) / sizeof(FIXTURES[0]); i++) {
    // Both frames must be from capture B: the A/B boundary spans an idle
    // stretch between two separate recordings and is not one of the ticks
    // listed in EXPECTED_POWERS.
    if (std::strcmp(FIXTURES[i].capture, "B") != 0 || std::strcmp(FIXTURES[i - 1].capture, "B") != 0)
      continue;
    EnergyReading prev{};
    EnergyReading cur{};
    std::vector<uint8_t> prev_payload = payload_of(FIXTURES[i - 1]);
    std::vector<uint8_t> cur_payload = payload_of(FIXTURES[i]);
    check(decode_energy(prev_payload.data(), &prev), "decode prev");
    check(decode_energy(cur_payload.data(), &cur), "decode cur");
    if (cur.tick == prev.tick)
      continue;
    float power = 0.0f;
    EnergyDelta delta = energy_delta(prev, cur, &power);
    check(delta == esphome::tcl_ac::ENERGY_DELTA_OK, "delta over a tick is OK");
    check(expected < sizeof(EXPECTED_POWERS) / sizeof(EXPECTED_POWERS[0]), "expected power list is long enough");
    if (expected < sizeof(EXPECTED_POWERS) / sizeof(EXPECTED_POWERS[0]))
      check(near(power, EXPECTED_POWERS[expected]), "derived power matches the capture");
    expected++;
  }
  check(expected == sizeof(EXPECTED_POWERS) / sizeof(EXPECTED_POWERS[0]), "all expected powers were exercised");
}

// Two polls inside one tick: the counter has not moved yet.
void test_delta_same_tick() {
  EnergyReading prev{550245, 49039};
  EnergyReading cur{550245, 49039};
  float power = -1.0f;
  check(energy_delta(prev, cur, &power) == esphome::tcl_ac::ENERGY_DELTA_NO_NEW_TICK, "same tick yields NO_NEW_TICK");
}

// A device reset would send the counter backwards. Publishing that would
// restart Home Assistant's cost statistics.
void test_delta_counter_backwards() {
  EnergyReading prev{550245, 49039};
  EnergyReading cur{550000, 49040};
  float power = 0.0f;
  check(energy_delta(prev, cur, &power) == esphome::tcl_ac::ENERGY_DELTA_BACKWARDS, "counter backwards yields BACKWARDS");
}

// The whole-kWh bytes are unverified locally. If their order is wrong the
// counter jumps by ~10000 kWh at the rollover; that must not be published.
void test_delta_implausible() {
  EnergyReading prev{550245, 49039};
  EnergyReading cur{550245 + 100000000ULL, 49040};
  float power = 0.0f;
  check(energy_delta(prev, cur, &power) == esphome::tcl_ac::ENERGY_DELTA_IMPLAUSIBLE, "absurd delta yields IMPLAUSIBLE");
}

// The 16-bit tick wraps roughly every 91 days. A naive signed difference
// would read the delta as -65535 and stall the power sensor for good.
void test_delta_tick_wrap() {
  EnergyReading prev{550245, 65535};
  EnergyReading cur{550245 + 38071, 0};
  float power = 0.0f;
  check(energy_delta(prev, cur, &power) == esphome::tcl_ac::ENERGY_DELTA_OK, "tick wrap is OK");
  check(near(power, 1142.13f), "tick wrap yields the same power as a normal tick");
}

// A tick that moved backwards (the AC restarted its tick counter) is as
// unusable as a backwards energy counter. Without a guard the wrap-safe
// unsigned difference would read it as a ~65500 tick gap and publish a
// near-zero power.
void test_delta_tick_backwards() {
  EnergyReading prev{550245, 49039};
  EnergyReading cur{550245 + 38071, 49000};
  float power = 0.0f;
  check(energy_delta(prev, cur, &power) == esphome::tcl_ac::ENERGY_DELTA_BACKWARDS, "backwards tick yields BACKWARDS");
}

// The compressor-off / fan-only case seen in capture A: the tick advanced but
// no energy was accumulated.
void test_delta_zero_energy() {
  EnergyReading prev{550245, 49038};
  EnergyReading cur{550245, 49039};
  float power = -1.0f;
  check(energy_delta(prev, cur, &power) == esphome::tcl_ac::ENERGY_DELTA_OK, "zero energy delta is OK");
  check(near(power, 0.0f), "zero energy delta yields 0 W");
}

// ── The publish decision ──────────────────────────────────────────────────────
//
// The component must never publish an energy total lower than the last one it
// published: Home Assistant reads a decrease as a meter reset and restarts the
// cost statistics.

void test_tracker_first_reading_publishes_energy() {
  EnergyState state{};
  EnergyUpdate update = energy_update(&state, EnergyReading{550245, 49039});
  check(update.action == esphome::tcl_ac::ENERGY_ACTION_UPDATE, "first reading produces an update");
  check(update.publish_energy, "first reading publishes the total");
}

void test_tracker_same_tick_publishes_nothing() {
  EnergyState state{};
  EnergyReading reading{550245, 49039};
  energy_update(&state, reading);
  EnergyUpdate update = energy_update(&state, reading);
  check(update.action == esphome::tcl_ac::ENERGY_ACTION_NONE, "same tick produces no update");
}

void test_tracker_publishes_power_on_a_new_tick() {
  EnergyState state{};
  energy_update(&state, EnergyReading{550245, 49039});
  EnergyUpdate update = energy_update(&state, EnergyReading{550245 + 38071, 49040});
  check(update.action == esphome::tcl_ac::ENERGY_ACTION_UPDATE, "a new tick produces an update");
  check(near(update.power_w, 1142.13f), "the update carries the derived power");
  check(update.publish_energy, "the update publishes the total");
}

void test_tracker_rebaselines_on_a_backwards_counter() {
  EnergyState state{};
  energy_update(&state, EnergyReading{550245, 49039});
  EnergyUpdate update = energy_update(&state, EnergyReading{550000, 49040});
  check(update.action == esphome::tcl_ac::ENERGY_ACTION_REBASELINE, "a backwards counter rebaselines");
  check(!update.publish_energy, "a backwards counter publishes nothing");
}

void test_tracker_never_publishes_a_lower_total() {
  EnergyState state{};
  energy_update(&state, EnergyReading{550245, 49039});
  // The counter goes backwards and the unit recovers.
  energy_update(&state, EnergyReading{120000, 49040});
  EnergyUpdate update = energy_update(&state, EnergyReading{120500, 49041});
  check(update.action == esphome::tcl_ac::ENERGY_ACTION_UPDATE, "the recovery produces an update");
  check(!update.publish_energy, "the lower total is not published");

  // The counter climbs back at a plausible rate. The total stays unpublished
  // until it passes the last published value.
  uint64_t counter = 120500;
  uint16_t tick = 49041;
  bool republished = false;
  for (int i = 0; i < 20; i++) {
    counter += 38071;
    tick++;
    update = energy_update(&state, EnergyReading{counter, tick});
    if (update.publish_energy) {
      republished = true;
      check(counter > 550245, "the total is republished only once it climbs past the last value");
      break;
    }
  }
  check(republished, "the total is published again once it climbs past");
}

void test_tracker_suspect_latches_the_total() {
  EnergyState state{};
  energy_update(&state, EnergyReading{550245, 49039});
  EnergyUpdate update = energy_update(&state, EnergyReading{550245 + 100000000ULL, 49040});
  check(update.action == esphome::tcl_ac::ENERGY_ACTION_SUSPECT, "an implausible delta is suspect");
  // The power keeps working, the total does not.
  update = energy_update(&state, EnergyReading{550245 + 100000000ULL + 38071, 49041});
  check(update.action == esphome::tcl_ac::ENERGY_ACTION_UPDATE, "the next tick still updates");
  check(!update.publish_energy, "the suspect total is not published");
  check(near(update.power_w, 1142.13f), "the power is still published while suspect");
}

struct Test {
  const char *name;
  void (*fn)();
};

}  // namespace

int main() {
  const Test tests[] = {
      {"fixtures_have_valid_checksum", test_fixtures_have_valid_checksum},
      {"decode_all_frames", test_decode_all_frames},
      {"decode_rejects_invalid_bcd", test_decode_rejects_invalid_bcd},
      {"decode_rejects_wrong_markers", test_decode_rejects_wrong_markers},
      {"delta_power_values", test_delta_power_values},
      {"delta_same_tick", test_delta_same_tick},
      {"delta_counter_backwards", test_delta_counter_backwards},
      {"delta_implausible", test_delta_implausible},
      {"delta_tick_backwards", test_delta_tick_backwards},
      {"delta_tick_wrap", test_delta_tick_wrap},
      {"delta_zero_energy", test_delta_zero_energy},
      {"tracker_first_reading_publishes_energy", test_tracker_first_reading_publishes_energy},
      {"tracker_same_tick_publishes_nothing", test_tracker_same_tick_publishes_nothing},
      {"tracker_publishes_power_on_a_new_tick", test_tracker_publishes_power_on_a_new_tick},
      {"tracker_rebaselines_on_a_backwards_counter", test_tracker_rebaselines_on_a_backwards_counter},
      {"tracker_never_publishes_a_lower_total", test_tracker_never_publishes_a_lower_total},
      {"tracker_suspect_latches_the_total", test_tracker_suspect_latches_the_total},
  };
  for (const Test &t : tests) {
    int before = failures;
    t.fn();
    if (failures == before)
      std::printf("ok %s\n", t.name);
  }
  if (failures != 0) {
    std::printf("%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all tests passed\n");
  return 0;
}
