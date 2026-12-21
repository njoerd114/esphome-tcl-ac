# Energy Counter Sensor Exposure — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Expose the AC's `0x0A` cumulative energy counter and its tick-aligned average active power as optional ESPHome sensors.

**Architecture:** The decode logic lives in a new ESPHome-free header (`tcl_ac_energy.h`) so it can be unit-tested on the host against the real captured frames. The component polls command `0x0A` only when one of the two new sensors is configured, decodes the 51-byte reply, and publishes a cumulative kWh total plus a 2-minute average power derived from the device's own tick counter.

**Tech Stack:** ESPHome custom component (C++ / Arduino), Python codegen (`climate.py`), plain C++ host test with `assert` (no test framework), ESPHome CLI for config + compile verification.

**Spec:** `docs/superpowers/specs/2026-12-20-energy-counter-design.md`

## Global Constraints

- The energy counter's least-significant unit is **1e-6 kWh (1 mWh)**. Counter value `550245` means `0.550245 kWh`.
- The BCD digit order is `payload[3]`, `payload[16]`, `payload[15]` — **not** adjacent in the packet. The alternative order `(p[3], p[15], p[16])` produces a decreasing sequence and is wrong.
- The tick counter is `payload[17] | (payload[18] << 8)`, uint16 little-endian, incrementing once every **120 s**. It wraps at 65536 (≈91 days); the delta must be computed with wrap-safe unsigned arithmetic.
- Average active power: `P[W] = Δcounter × 3.6 / (Δtick × 120)`.
- `ENERGY_MAX_POWER_W = 5000.0f`. A delta outside `0…5000 W` is implausible and must not be published.
- The `0x0A` request is `BB 00 01 0A 03 02 00 05` + XOR checksum (9 bytes). These bytes are the ones verified working on this unit in `captures/`.
- The `0x0A` reply is 51 bytes: 5-byte header, 45-byte payload, 1-byte XOR checksum. `payload[0] == 0x04`, `payload[2] == 0x0C`.
- Polling interval for `0x0A`: **60 s**. The counter latches every 120 s, so a 60 s poll sees every tick and a lost poll is recoverable from the tick counter.
- **No `0x0A` traffic at all when neither `energy` nor `active_power` is configured.**
- The energy sensor value must never decrease.
- YAML keys: `energy` (kWh, `total_increasing`, `DEVICE_CLASS_ENERGY`) and `active_power` (W, `measurement`, `DEVICE_CLASS_POWER`).
- C++ setter names must be `set_energy_sensor` and `set_active_power_sensor` — `climate.py` derives them as `set_{key}_sensor` from the `MEASUREMENTS` dict.
- Do not publish any power value derived from `V × I`.

## Review Focus

Five input classes the spec implies that a task's own steps might miss:

1. **BCD digit order.** A swapped middle/low pair yields a plausible-looking counter that is silently wrong (e.g. `551877` instead of `557718`) and would still be monotonic in the wrong direction only for some sequences. Pinned by the 23 real frames in Task 1.
2. **Corrupt energy bytes.** A frame with a nibble > 9 must be rejected outright, not decoded into a large bogus counter that then looks like a rollover.
3. **Tick counter wrap at 65536.** The 16-bit tick wraps roughly every 91 days; a naive signed difference would read the delta as −65535 and stall the power sensor permanently.
4. **Device counter reset.** The counter going backwards must not publish a decreasing energy value (HA treats a decrease in `total_increasing` as a reset, which would silently restart cost statistics).
5. **The unverified 1 kWh rollover.** `payload[4..6]` (whole kWh) were `0x00` in every recorded frame, so their byte order is unconfirmed; if it is wrong the counter jumps by ~10 000 kWh at the rollover. The plausibility guard must catch that jump rather than publish it.

---

### Task 1: Host-testable energy decoder

**Files:**
- Create: `components/tcl_ac/tcl_ac_energy.h`
- Create: `tests/test_energy_decode.cpp`

**Interfaces:**
- Consumes: nothing.
- Produces (namespace `esphome::tcl_ac`, header `components/tcl_ac/tcl_ac_energy.h`, no ESPHome includes):
  - `struct EnergyReading { uint64_t counter; uint16_t tick; };`
  - `bool decode_energy(const uint8_t *p, EnergyReading *out)` — `p` points at the 45 payload bytes of a `0x0A` reply. Returns `false` if any of `p[3]`, `p[4]`, `p[5]`, `p[6]`, `p[15]`, `p[16]` contains a nibble > 9.
  - `enum EnergyDelta { ENERGY_DELTA_OK, ENERGY_DELTA_NO_NEW_TICK, ENERGY_DELTA_BACKWARDS, ENERGY_DELTA_IMPLAUSIBLE };`
  - `EnergyDelta energy_delta(const EnergyReading &prev, const EnergyReading &cur, float *power_w)` — `*power_w` is only written on `ENERGY_DELTA_OK`.
  - `static const uint32_t ENERGY_TICK_SECONDS = 120;`
  - `static const float ENERGY_MAX_POWER_W = 5000.0f;`

- [ ] **Step 1: Write the failing test**

Create `tests/test_energy_decode.cpp` with a `main()` that uses `assert`. It must contain:

  - A table of the 23 captured `0x0A` reply frames, each as the full frame hex string, with the expected `counter` and `tick` values:
    - capture A (7 frames): counter `550245` for all; ticks `49035, 49036, 49036, 49037, 49037, 49038, 49038`
    - capture B (16 frames): counters `550245, 550245, 557718, 557718, 559255, 559255, 563860, 563860, 586660, 586660, 616183, 616183, 650497, 688568, 688568, 724164`; ticks `49039, 49039, 49040, 49040, 49041, 49041, 49042, 49042, 49043, 49043, 49044, 49044, 49045, 49046, 49046, 49047`
    - The exact frame hexes are in the plan's Fixtures section below.
  - `test_decode_all_frames()`: for each frame, strip the 5-byte header and the trailing checksum, call `decode_energy`, assert it returns `true`, and assert `counter` and `tick` match the table. (This is the BCD digit-order pin.)
  - `test_decode_rejects_invalid_bcd()`: take the first frame, set `payload[15] = 0x1A` (nibble `0xA` > 9), assert `decode_energy` returns `false`. Repeat for `payload[3] = 0x5F`.
  - `test_delta_power_values()`: walk the capture-B frames; for each consecutive pair whose tick advanced, assert `energy_delta` returns `ENERGY_DELTA_OK` and that `*power_w` equals `Δcounter × 3.6 / 120` within 0.01 W. The expected sequence is `224.19, 46.11, 138.15, 684.00, 885.69, 1029.42, 1142.13, 1067.88`.
  - `test_delta_same_tick()`: two readings with the same tick and the same counter → `ENERGY_DELTA_NO_NEW_TICK`.
  - `test_delta_counter_backwards()`: `prev = {550245, 49039}`, `cur = {550000, 49040}` → `ENERGY_DELTA_BACKWARDS`.
  - `test_delta_implausible()`: `prev = {550245, 49039}`, `cur = {550245 + 100000000ULL, 49040}` (≈300 MW) → `ENERGY_DELTA_IMPLAUSIBLE`.
  - `test_delta_tick_wrap()`: `prev = {550245, 65535}`, `cur = {550245 + 38071, 0}` → `ENERGY_DELTA_OK` and power `1142.13` W (the delta is 1 tick, not 65535).
  - `test_delta_zero_energy()`: `prev = {550245, 49038}`, `cur = {550245, 49039}` → `ENERGY_DELTA_OK` with power `0.0` W (the compressor-off / fan-only case seen in capture A).
  - A `main()` that calls each test and prints `ok` per test, returning non-zero on any assertion failure.

- [ ] **Step 2: Run the test to verify it fails**

Run: `c++ -std=c++11 -Wall -o /tmp/tcl_energy_test tests/test_energy_decode.cpp && /tmp/tcl_energy_test`
Expected: compile failure — `tcl_ac_energy.h` does not exist.

- [ ] **Step 3: Implement `components/tcl_ac/tcl_ac_energy.h`**

Create the header with `#pragma once`, `#include <cstdint>`, namespace `esphome { namespace tcl_ac {`, the `EnergyReading` struct, the `EnergyDelta` enum, and the three constants above.

`decode_energy` must:
- validate the six BCD bytes `p[3]`, `p[4]`, `p[5]`, `p[6]`, `p[15]`, `p[16]` (nibble > 9 → return `false`);
- compute `counter = bcd(p[6])*10000 + bcd(p[5])*100 + bcd(p[4])` (whole kWh) scaled by `1e6`, plus the fraction `bcd(p[3])*10000 + bcd(p[16])*100 + bcd(p[15])`;
- set `tick = p[17] | (p[18] << 8)`;
- where `bcd(v) = (v >> 4) * 10 + (v & 0x0F)`.

`energy_delta` must:
- return `ENERGY_DELTA_NO_NEW_TICK` when `cur.tick == prev.tick`;
- return `ENERGY_DELTA_BACKWARDS` when `cur.counter < prev.counter`;
- compute `d_tick` as wrap-safe unsigned 16-bit difference `uint16_t d_tick = (uint16_t)(cur.tick - prev.tick);`;
- compute `power_w = (float)(cur.counter - prev.counter) * 3.6f / ((float) d_tick * ENERGY_TICK_SECONDS);`;
- return `ENERGY_DELTA_IMPLAUSIBLE` when `power_w < 0 || power_w > ENERGY_MAX_POWER_W`, otherwise `ENERGY_DELTA_OK` with `*power_w` written.

- [ ] **Step 4: Run the test to verify it passes**

Run: `c++ -std=c++11 -Wall -o /tmp/tcl_energy_test tests/test_energy_decode.cpp && /tmp/tcl_energy_test`
Expected: prints `ok` for each test, exit code 0.

- [ ] **Step 5: Commit**

```bash
git add components/tcl_ac/tcl_ac_energy.h tests/test_energy_decode.cpp
git commit -m "Add host-testable decoder for the 0x0A energy counter"
```

#### Fixtures

The 23 captured `0x0A` reply frames, as full-frame hex (header + 45 payload bytes + checksum):

```
BB01000A2D04000C55000000000000000000000045028BBF0000000000000000000000000000000000000000000000000000B3
BB01000A2D04000C55000000000000000000000045028CBF0000000000000000000000000000000000000000000000000000B4
BB01000A2D04000C55000000000000000000000045028CBF0000000000000000000000000000000000000000000000000000B4
BB01000A2D04000C55000000000000000000000045028DBF0000000000000000000000000000000000000000000000000000B5
BB01000A2D04000C55000000000000000000000045028DBF0000000000000000000000000000000000000000000000000000B5
BB01000A2D04000C55000000000000000000000045028EBF0000000000000000000000000000000000000000000000000000B6
BB01000A2D04000C55000000000000000000000045028EBF0000000000000000000000000000000000000000000000000000B6
BB01000A2D04000C55000000000000000000000045028FBF0000000000000000000000000000000000000000000000000000B7
BB01000A2D04000C55000000000000000000000045028FBF0000000000000000000000000000000000000000000000000000B7
BB01000A2D04000C550000000000000000000000187790BF000000000000000000000000000000000000000000000000000080
BB01000A2D04000C550000000000000000000000187790BF000000000000000000000000000000000000000000000000000080
BB01000A2D04000C550000000000000000000000559291BF000000000000000000000000000000000000000000000000000029
BB01000A2D04000C550000000000000000000000559291BF000000000000000000000000000000000000000000000000000029
BB01000A2D04000C560000000000000000000000603892BF0000000000000000000000000000000000000000000000000000B6
BB01000A2D04000C560000000000000000000000603892BF0000000000000000000000000000000000000000000000000000B6
BB01000A2D04000C580000000000000000000000606693BF0000000000000000000000000000000000000000000000000000E7
BB01000A2D04000C580000000000000000000000606693BF0000000000000000000000000000000000000000000000000000E7
BB01000A2D04000C610000000000000000000000836194BF00000000000000000000000000000000000000000000000000003D
BB01000A2D04000C610000000000000000000000836194BF00000000000000000000000000000000000000000000000000003D
BB01000A2D04000C650000000000000000000000970495BF000000000000000000000000000000000000000000000000000049
BB01000A2D04000C680000000000000000000000688596BF000000000000000000000000000000000000000000000000000039
BB01000A2D04000C680000000000000000000000688596BF000000000000000000000000000000000000000000000000000039
BB01000A2D04000C720000000000000000000000644197BF0000000000000000000000000000000000000000000000000000EA
```

---

### Task 2: Component wiring (C++)

**Files:**
- Modify: `components/tcl_ac/tcl_ac.h`
- Modify: `components/tcl_ac/tcl_ac.cpp`

**Interfaces:**
- Consumes: `decode_energy`, `energy_delta`, `EnergyReading`, `EnergyDelta`, `ENERGY_TICK_SECONDS` from `components/tcl_ac/tcl_ac_energy.h` (Task 1).
- Produces:
  - `void TclAcClimate::set_energy_sensor(sensor::Sensor *s)`
  - `void TclAcClimate::set_active_power_sensor(sensor::Sensor *s)`
  - `void TclAcClimate::parse_energy_(const uint8_t *p)` (protected)

- [ ] **Step 1: Declare the new state in `components/tcl_ac/tcl_ac.h`**

Add near the other command constants:

```cpp
static const uint8_t CMD_ENERGY = 0x0A;      // diagnostics reply carries the energy counter
static const size_t ENERGY_PAYLOAD_SIZE = 45;
static const uint32_t ENERGY_POLL_INTERVAL = 60000;  // ms; the counter latches every 120 s
```

Add the two setters next to `set_current_sensor` / `set_voltage_sensor`:

```cpp
void set_energy_sensor(sensor::Sensor *s) { energy_sensor_ = s; }
void set_active_power_sensor(sensor::Sensor *s) { active_power_sensor_ = s; }
```

Add the protected method declaration next to `parse_status_`:

```cpp
void parse_energy_(const uint8_t *p);
```

Add the member variables near `current_sensor_` / `voltage_sensor_`:

```cpp
sensor::Sensor *energy_sensor_{nullptr};
sensor::Sensor *active_power_sensor_{nullptr};
EnergyReading last_energy_{0, 0};
bool energy_baseline_valid_{false};
bool energy_suspect_{false};
uint32_t last_energy_poll_{0};
```

Include the new header: `#include "tcl_ac_energy.h"`.

- [ ] **Step 2: Add the request, the parser and the scheduler to `components/tcl_ac/tcl_ac.cpp`**

In `setup()`, next to the existing `this->last_poll_ = millis() - POLL_INTERVAL;`, add
`this->last_energy_poll_ = millis() - ENERGY_POLL_INTERVAL;` so the first energy query
goes out early.

In `loop()`, extend the existing `if / else if` chain after the POLL branch with a new
branch that sends the energy request. It must be **last** in the chain so SET, raw and
POLL keep priority, and it must be guarded so nothing is sent when neither sensor is
configured:

```cpp
} else if ((this->energy_sensor_ != nullptr || this->active_power_sensor_ != nullptr) &&
           now - this->last_energy_poll_ >= ENERGY_POLL_INTERVAL) {
  uint8_t req[9] = {0xBB, 0x00, 0x01, CMD_ENERGY, 0x03, 0x02, 0x00, 0x05, 0x00};
  req[8] = this->xor_checksum_(req, 8);
  this->send_packet_(req, 9);
  this->last_energy_poll_ = now;
}
```

In `handle_rx_byte_`, add a dispatch branch next to the existing STATUS dispatch:

```cpp
if (pkt[3] == CMD_ENERGY && pkt[4] == ENERGY_PAYLOAD_SIZE) {
  this->parse_energy_(pkt + 5);
} else if ((pkt[3] == CMD_SET || pkt[3] == CMD_POLL) && pkt[4] == STATUS_PAYLOAD_SIZE) {
  this->parse_status_(pkt + 5);
} else {
  ... existing debug log ...
}
```

Implement `parse_energy_`:

```cpp
void TclAcClimate::parse_energy_(const uint8_t *p) {
  EnergyReading reading;
  if (!decode_energy(p, &reading)) {
    ESP_LOGW(TAG, "Invalid energy payload");
    return;
  }

  if (!this->energy_baseline_valid_) {
    this->energy_baseline_valid_ = true;
    this->last_energy_ = reading;
    publish_if_changed(this->energy_sensor_, (float) reading.counter * 1e-6f);
    return;
  }

  float power = 0.0f;
  EnergyDelta delta = energy_delta(this->last_energy_, reading, &power);
  switch (delta) {
    case ENERGY_DELTA_NO_NEW_TICK:
      return;  // same tick, nothing accumulated since the last reading
    case ENERGY_DELTA_BACKWARDS:
      ESP_LOGW(TAG, "Energy counter went backwards, ignoring");
      this->last_energy_ = reading;
      return;
    case ENERGY_DELTA_IMPLAUSIBLE:
      // The whole-kWh bytes (payload[4..6]) are unverified locally; a wrong
      // order there would jump the counter by ~10000 kWh at the 1 kWh rollover.
      ESP_LOGE(TAG, "Implausible energy delta, the counter total is not trustworthy");
      this->energy_suspect_ = true;
      this->last_energy_ = reading;
      return;
    case ENERGY_DELTA_OK:
      break;
  }

  if (!this->energy_suspect_) publish_if_changed(this->energy_sensor_, (float) reading.counter * 1e-6f);
  publish_if_changed(this->active_power_sensor_, power);
  this->last_energy_ = reading;
}
```

- [ ] **Step 3: Verify the component compiles**

Create a temporary config that uses the **local** component directory (not the GitHub
source) and configures both new sensors, then run ESPHome's config validation and
compile.

Write `/tmp/test-energy.yaml` by hand — do **not** try to do this with `sed`: BSD sed
on macOS cannot insert newlines in a replacement, so the multi-line `external_components`
swap has to be written out. The file is a copy of `examples/advanced.yaml` with:

- `external_components:` replaced by
  ```yaml
  external_components:
    - source:
        type: local
        path: /Users/njoerd114/orca/workspaces/esphome-tcl-ac/diagnosis/components
      components: [ tcl_ac ]
  ```
- every `!secret` replaced by a literal (`"TestSSID"`, `"TestPassword"`,
  `"MTIzNDU2Nzg5MDEyMzQ1Njc4OTAxMjM0NTY3ODkwMTI="`, `"testpass"`),
- the two new sensors added to the `climate:` entry.

Then run `esphome config /tmp/test-energy.yaml` and `esphome compile /tmp/test-energy.yaml`.
Expected: config validates; compile succeeds with no new warnings.

- [ ] **Step 4: Commit**

```bash
git add components/tcl_ac/tcl_ac.h components/tcl_ac/tcl_ac.cpp
git commit -m "Poll the 0x0A energy counter and publish energy and average power"
```

---

### Task 3: YAML schema, example and CI

**Files:**
- Modify: `components/tcl_ac/climate.py`
- Modify: `examples/advanced.yaml`
- Modify: `.github/workflows/build.yml`

**Interfaces:**
- Consumes: `set_energy_sensor` / `set_active_power_sensor` (Task 2).
- Produces: two YAML keys, `energy` and `active_power`, under the `climate:` entry.

- [ ] **Step 1: Add the schema entries in `components/tcl_ac/climate.py`**

Extend the `esphome.const` import list with
`DEVICE_CLASS_ENERGY`, `DEVICE_CLASS_POWER`, `STATE_CLASS_TOTAL_INCREASING`,
`UNIT_KILO_WATT_HOUR`, `UNIT_WATT`.

The existing `_measurement()` helper hardcodes `STATE_CLASS_MEASUREMENT`, so add a
second helper for the cumulative sensor:

```python
def _energy(unit):
    return sensor.sensor_schema(
        unit_of_measurement=unit,
        device_class=DEVICE_CLASS_ENERGY,
        state_class=STATE_CLASS_TOTAL_INCREASING,
        accuracy_decimals=3,
    )
```

Add two entries to the `MEASUREMENTS` dict:

```python
"energy": _energy(UNIT_KILO_WATT_HOUR),
"active_power": _measurement(UNIT_WATT, DEVICE_CLASS_POWER),
```

No change to `to_code` is needed — it already derives `set_{key}_sensor` from the dict
keys.

- [ ] **Step 2: Add the sensors to `examples/advanced.yaml`**

In the optional-sensors block of the `climate:` entry, add:

```yaml
    energy:
      name: "AC Energy"
    active_power:
      name: "AC Active Power"
```

- [ ] **Step 3: Add the host test to CI in `.github/workflows/build.yml`**

Add a step to the existing job, before the ESPHome install step:

```yaml
      - name: Unit test the energy decoder
        run: |
          c++ -std=c++11 -Wall -o energy_test tests/test_energy_decode.cpp
          ./energy_test
```

- [ ] **Step 4: Verify config validation and compile with the local component**

Run the same two commands as Task 2 Step 3 against `examples/advanced.yaml`.
Expected: `esphome config` passes and `esphome compile` succeeds.

- [ ] **Step 5: Commit**

```bash
git add components/tcl_ac/climate.py examples/advanced.yaml .github/workflows/build.yml
git commit -m "Expose energy and active_power sensors in the YAML config"
```

---

### Task 4: Documentation

**Files:**
- Modify: `README.md`
- Modify: `CHANGELOG.md`
- Modify: `PROTOCOL.md`

**Interfaces:**
- Consumes: the sensor semantics from Tasks 2–3.
- Produces: no code.

- [ ] **Step 1: Update `README.md`**

Add the two sensors to the example YAML block and to the sensor table:

| Key | Unit | Notes |
|---|---|---|
| `energy` | kWh | Cumulative, outdoor unit only; `total_increasing` |
| `active_power` | W | Outdoor unit, 2-minute average, not instantaneous |

The table note must say plainly that both cover the **outdoor/compressor unit only** —
the indoor unit's ~34–45 W is not included — and that `active_power` is a 2-minute
average whose wall-clock alignment is uncertain by up to 60 s.

- [ ] **Step 2: Update `CHANGELOG.md`**

Add a new version section at the top for the added sensors, and correct the 2.0.0
bullet that says the `0x09`/`0x0A` answers "carry no usable data" — the `0x0A` answer
carries the energy counter. Do not rewrite the 2.0.0 history; add a "Changed" note
under the new version saying the claim was wrong.

- [ ] **Step 3: Correct the `0x0A` section in `PROTOCOL.md`**

The current section is wrong in three ways and the component now depends on it:
the tick counter is at `payload[17..18]`, not `payload[16..17]`; `payload[3]`,
`payload[15]` and `payload[16]` are the BCD energy value and are not constant; and the
reply is not a bare counter.

Replace the section with the byte map from `POWER_ANALYSIS.md`, marked ✔ for the parts
confirmed by the local captures (fraction digits, tick counter, tick period) and ~ for
the whole-kWh bytes `payload[4..6]`, which were `0x00` in every recorded frame.

Also add the `0x0A` request bytes (`BB 00 01 0A 03 02 00 05 B4`) to the commands
table, and record that the reply is 51 bytes with a 45-byte payload.

- [ ] **Step 4: Verify nothing contradicts the code**

Re-read the three files and check that every claim about byte offsets, units and the
sensor names matches `components/tcl_ac/tcl_ac_energy.h` and `components/tcl_ac/climate.py`.

- [ ] **Step 5: Commit**

```bash
git add README.md CHANGELOG.md PROTOCOL.md
git commit -m "Document the energy sensors and correct the 0x0A protocol section"
```
