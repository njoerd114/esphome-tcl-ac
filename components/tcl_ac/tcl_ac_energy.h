#pragma once

// Decoder for the AC's 0x0A diagnostics reply, which carries a cumulative
// energy counter in packed BCD plus a tick counter.
//
// This header deliberately has no ESPHome dependencies so the decode can be
// unit tested on the host (tests/test_energy_decode.cpp). The byte layout is
// documented in PROTOCOL.md and derived from captures/ in POWER_ANALYSIS.md.
//
// The counter measures the electrical input of the outdoor/compressor unit.
// The indoor unit is not included, and the counter does not advance at all
// while the AC runs in fan-only mode.

#include <cstdint>

namespace esphome {
namespace tcl_ac {

namespace detail {
// Packed BCD to its decimal value: 0x45 -> 45.
inline uint32_t bcd2(uint8_t v) {
  return (v >> 4) * 10 + (v & 0x0F);
}
}  // namespace detail

// The AC latches its energy counter once per tick.
static const uint32_t ENERGY_TICK_SECONDS = 120;

// A delta outside this range is not a plausible electrical load and is
// rejected rather than published.
static const float ENERGY_MAX_POWER_W = 5000.0f;

// One decoded 0x0A reply.
struct EnergyReading {
  uint64_t counter;  // cumulative energy in 1e-6 kWh units (1 mWh per LSB)
  uint16_t tick;     // tick counter, one increment every ENERGY_TICK_SECONDS
};

// Outcome of comparing two energy readings.
enum EnergyDelta {
  ENERGY_DELTA_OK = 0,            // a new tick with a usable power reading
  ENERGY_DELTA_NO_NEW_TICK,       // same tick as before, nothing accumulated
  ENERGY_DELTA_BACKWARDS,         // the counter went backwards, ignore it
  ENERGY_DELTA_IMPLAUSIBLE,       // the implied power is not believable
};

// Decode the 45 payload bytes of a 0x0A reply.
//
// The energy is stored as six BCD digits split over payload[3], payload[16]
// and payload[15] - the middle and low pairs are not adjacent in the packet.
// The whole-kWh part lives in payload[6], payload[5] and payload[4].
//
// Returns false if any of the six energy bytes is not valid BCD.
inline bool decode_energy(const uint8_t *p, EnergyReading *out) {
  // Every energy byte must be valid BCD: both nibbles 0-9.
  const uint8_t energy_bytes[6] = {p[3], p[4], p[5], p[6], p[15], p[16]};
  for (uint8_t i = 0; i < 6; i++) {
    if ((energy_bytes[i] >> 4) > 9 || (energy_bytes[i] & 0x0F) > 9)
      return false;
  }

  const uint64_t whole_kwh = detail::bcd2(p[6]) * 10000ull + detail::bcd2(p[5]) * 100ull + detail::bcd2(p[4]);
  const uint64_t fraction = detail::bcd2(p[3]) * 10000ull + detail::bcd2(p[16]) * 100ull + detail::bcd2(p[15]);

  out->counter = whole_kwh * 1000000ull + fraction;
  out->tick = static_cast<uint16_t>(p[17] | (p[18] << 8));
  return true;
}

// Average active power over the ticks between two readings.
//
// The tick counter makes the interval length exact, so a lost poll costs
// accuracy in neither the value nor the interval: the power is the average
// over exactly d_tick * ENERGY_TICK_SECONDS seconds. Only the wall-clock
// window the average applies to is uncertain, by up to one poll interval.
//
// Writes *power_w only when the result is ENERGY_DELTA_OK.
inline EnergyDelta energy_delta(const EnergyReading &prev, const EnergyReading &cur, float *power_w) {
  if (cur.tick == prev.tick)
    return ENERGY_DELTA_NO_NEW_TICK;

  if (cur.counter < prev.counter)
    return ENERGY_DELTA_BACKWARDS;

  // Unsigned arithmetic wraps, so this is correct across the 16-bit rollover.
  const uint16_t d_tick = static_cast<uint16_t>(cur.tick - prev.tick);
  // More than half the range means the tick moved backwards rather than
  // wrapped. A genuine gap that large is impossible in practice, so treating
  // it as unusable costs at most one skipped reading.
  if (d_tick > 32768)
    return ENERGY_DELTA_BACKWARDS;

  const uint64_t d_counter = cur.counter - prev.counter;

  const float power = static_cast<float>(d_counter) * 3.6f / (static_cast<float>(d_tick) * ENERGY_TICK_SECONDS);
  if (power < 0.0f || power > ENERGY_MAX_POWER_W)
    return ENERGY_DELTA_IMPLAUSIBLE;

  *power_w = power;
  return ENERGY_DELTA_OK;
}

}  // namespace tcl_ac
}  // namespace esphome
