# COP Measurement Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Publish the indoor unit's airflow and sensible thermal power so a COP can be composed in YAML, and document the multisplit rule for the shared outdoor energy counter.

**Architecture:** The airflow-curve interpolation and the thermal-power formula live in a new ESPHome-free header (`tcl_ac_thermal.h`) so they can be unit tested on the host. The component gains two optional sensors (`airflow` in m³/h, `thermal_power` in W) plus an optional external supply-air temperature sensor and an optional calibration curve. COP itself is not computed by the component; the user composes it from `thermal_power` and `active_power`.

**Tech Stack:** ESPHome custom component (C++ / Arduino), Python codegen (`climate.py`), plain C++ host tests with `assert`, ESPHome CLI for config + compile verification.

**Spec:** `docs/superpowers/specs/2026-12-20-cop-multisplit-design.md`

**Depends on:** the energy-counter work (`0x0A` counter, `energy` and `active_power` sensors), which is on the parent branch. This branch is based on it; rebase onto `main` once that PR lands.

## Global Constraints

- The component must **not** compute a COP. It publishes `thermal_power`; the user divides by `active_power` in YAML.
- `thermal_power` **requires** a configured `supply_temperature` sensor. Missing it is a **compile-time configuration error**, not a silently dead sensor.
- `airflow` and `energy` / `active_power` work **without** a supply sensor.
- The thermal formula is `Q[W] = 0.335 · flow[m³/h] · (T_supply − T_room)`, signed: **positive is heat delivered to the room, negative is heat removed from it**.
- `T_room` is the component's `current_temperature` (external `sensor:` if configured, else the AC's own room sensor), so both sides of ΔT come from the same reference.
- `thermal_power` is published as **NaN in dry mode** (latent load dominates and air temperature cannot express it) and NaN when the supply sensor has no reading.
- The airflow curve is keyed on **the values the `fan_speed` sensor shows** (`payload[29] × 10`), interpolated linearly between points and clamped outside the range.
- The curve is sorted by speed before use.
- The unit for airflow is `m³/h` (`UNIT_CUBIC_METER_PER_HOUR`), device class `volume_flow_rate`.
- `thermal_power` gets **no device class** — Home Assistant's `power` device class means *electrical* power and would be misleading here.
- New YAML keys: `supply_temperature`, `airflow_curve` (config), `airflow`, `thermal_power` (sensors).
- The multisplit rule: **exactly one** instance in a multisplit may configure `energy` / `active_power`, because the counter is the outdoor unit's.

## Review Focus

Five input classes the spec implies that a task's own steps might miss:

1. **A supply sensor that goes offline or has no state yet.** `thermal_power` must be NaN, not 0 and not a stale value — publishing 0 would look like "no heat is being delivered" when the truth is "unknown".
2. **A dry-mode unit.** NaN, not the sensible-only value, which would overstate the COP.
3. **An empty or single-point airflow curve.** Must not divide by zero or read out of bounds.
4. **A curve whose points are not in ascending speed order.** The user will get this wrong; the component must sort rather than trust.
5. **A reported fan speed outside the curve's range.** Clamp to the ends rather than extrapolate — extrapolating a fan curve past its measured range is how you get a 3× flow error.

---

### Task 1: Airflow curve and thermal power math

**Files:**
- Create: `components/tcl_ac/tcl_ac_thermal.h`
- Create: `tests/test_thermal.cpp`

**Interfaces:**
- Consumes: nothing.
- Produces (namespace `esphome::tcl_ac`, header `components/tcl_ac/tcl_ac_thermal.h`, no ESPHome includes):
  - `struct AirflowPoint { float speed; float flow; };`
  - `static const float AIR_HEAT_FACTOR = 0.335f;`
  - `std::vector<AirflowPoint> prepare_airflow_curve(std::vector<AirflowPoint> curve)` — returns the points sorted ascending by speed.
  - `float interpolate_airflow(const std::vector<AirflowPoint> &curve, float speed)` — linear between the bracketing points, clamped to the ends, `0` for an empty curve.
  - `float thermal_power(float flow_m3h, float t_supply, float t_room)` — signed sensible heat flow.

- [ ] **Step 1: Write the failing test**

Create `tests/test_thermal.cpp` with a `main()` using `assert` (mirror the style of `tests/test_energy_decode.cpp`). It must contain:

  - `test_curve_is_sorted()`: `prepare_airflow_curve({{100, 560}, {60, 380}, {80, 470}})` returns speeds `60, 80, 100` in that order.
  - `test_interpolation_between_points()`: curve `{60→380, 100→560}`, `interpolate_airflow(curve, 80)` == `470` (within 0.01).
  - `test_interpolation_on_a_point()`: `interpolate_airflow(curve, 60)` == `380`.
  - `test_interpolation_clamps_below()`: `interpolate_airflow(curve, 10)` == `380` (the first point's flow, not an extrapolation).
  - `test_interpolation_clamps_above()`: `interpolate_airflow(curve, 200)` == `560`.
  - `test_interpolation_empty_curve()`: `interpolate_airflow({}, 80)` == `0`.
  - `test_interpolation_single_point()`: curve `{60→380}`, `interpolate_airflow(curve, 10)` == `380` and `interpolate_airflow(curve, 200)` == `380`.
  - `test_thermal_power_is_signed()`: `thermal_power(500, 38, 21)` > 0 (heat delivered) and `thermal_power(500, 15, 21)` < 0 (heat removed).
  - `test_thermal_power_magnitude()`: `thermal_power(500, 31, 21)` == `1675` W within 0.1 (`0.335 · 500 · 10`).
  - `test_thermal_power_zero_flow()`: `thermal_power(0, 40, 20)` == `0`.
  - A `main()` that calls each test, prints `ok` per test, and returns non-zero on any failure.

- [ ] **Step 2: Run the test to verify it fails**

Run: `c++ -std=c++11 -Wall -Wextra -o /tmp/tcl_thermal_test tests/test_thermal.cpp`
Expected: compile failure — `tcl_ac_thermal.h` does not exist.

- [ ] **Step 3: Implement `components/tcl_ac/tcl_ac_thermal.h`**

`#pragma once`, `#include <algorithm>`, `#include <cstdint>`, `#include <vector>`, namespace `esphome::tcl_ac`.

`prepare_airflow_curve` sorts by `speed` ascending using `std::sort` with a lambda comparing `speed`.

`interpolate_airflow`:
- empty curve → `0`;
- one point → that point's flow;
- `speed` ≤ the first point's speed → the first point's flow;
- `speed` ≥ the last point's speed → the last point's flow;
- otherwise find the bracketing pair and interpolate linearly:
  `flow = a.flow + (b.flow - a.flow) * (speed - a.speed) / (b.speed - a.speed)`.

`thermal_power` returns `AIR_HEAT_FACTOR * flow_m3h * (t_supply - t_room)`.

- [ ] **Step 4: Run the test to verify it passes**

Run: `c++ -std=c++11 -Wall -Wextra -o /tmp/tcl_thermal_test tests/test_thermal.cpp && /tmp/tcl_thermal_test`
Expected: prints `ok` for each test, exit code 0.

- [ ] **Step 5: Commit**

```bash
git add components/tcl_ac/tcl_ac_thermal.h tests/test_thermal.cpp
git commit -m "Add the airflow curve and thermal power math"
```

---

### Task 2: Component wiring (C++)

**Files:**
- Modify: `components/tcl_ac/tcl_ac.h`
- Modify: `components/tcl_ac/tcl_ac.cpp`

**Interfaces:**
- Consumes: `prepare_airflow_curve`, `interpolate_airflow`, `thermal_power`, `AirflowPoint` from `components/tcl_ac/tcl_ac_thermal.h` (Task 1).
- Produces:
  - `void TclAcClimate::set_supply_temperature_sensor(sensor::Sensor *s)`
  - `void TclAcClimate::set_airflow_sensor(sensor::Sensor *s)`
  - `void TclAcClimate::set_thermal_power_sensor(sensor::Sensor *s)`
  - `void TclAcClimate::set_airflow_curve(const std::vector<AirflowPoint> &curve)`
  - `float TclAcClimate::current_airflow_() const`

- [ ] **Step 1: Declare the new state in `components/tcl_ac/tcl_ac.h`**

Add `#include "tcl_ac_energy.h"` is already there; add `#include "tcl_ac_thermal.h"` and
`#include <utility>` if needed for the pair type.

Add the four setters next to `set_active_power_sensor`:

```cpp
void set_supply_temperature_sensor(sensor::Sensor *s) { supply_temperature_sensor_ = s; }
void set_airflow_sensor(sensor::Sensor *s) { airflow_sensor_ = s; }
void set_thermal_power_sensor(sensor::Sensor *s) { thermal_power_sensor_ = s; }
void set_airflow_curve(const std::vector<AirflowPoint> &curve) { airflow_curve_ = prepare_airflow_curve(curve); }
```

Add the protected method declaration:

```cpp
float current_airflow_() const;
```

Add the member variables near the other sensors:

```cpp
sensor::Sensor *supply_temperature_sensor_{nullptr};
sensor::Sensor *airflow_sensor_{nullptr};
sensor::Sensor *thermal_power_sensor_{nullptr};
std::vector<AirflowPoint> airflow_curve_;
```

- [ ] **Step 2: Implement the calculation and publication in `components/tcl_ac/tcl_ac.cpp`**

Add a helper next to `publish_measurements_`:

```cpp
// Volumetric flow at the fan speed the AC currently reports.
float TclAcClimate::current_airflow_() const {
  if (this->airflow_curve_.empty()) return 0.0f;
  // payload[29] is the raw fan speed field; the curve is keyed on the same
  // value the `fan_speed` sensor shows, which is this field times ten.
  return interpolate_airflow(this->airflow_curve_, (float) this->last_fan_speed_ * 10.0f);
}
```

The raw `payload[29]` must be remembered because `publish_measurements_` is where the
curve is evaluated. Add `uint16_t last_fan_speed_{0};` to the header and set it in
`publish_measurements_` before the sensors are published.

Inside `publish_measurements_`, after the existing publishes:

```cpp
  // Airflow and thermal power, if the user configured them.
  const float airflow = this->current_airflow_();
  publish_if_changed(this->airflow_sensor_, airflow);

  if (this->thermal_power_sensor_ != nullptr) {
    float value = NAN;
    const bool have_supply = this->supply_temperature_sensor_ != nullptr &&
                             this->supply_temperature_sensor_->has_state() &&
                             !std::isnan(this->supply_temperature_sensor_->state);
    const bool dry = (this->mode == climate::CLIMATE_MODE_DRY);
    if (have_supply && !dry && !std::isnan(this->current_temperature)) {
      value = thermal_power(airflow, this->supply_temperature_sensor_->state, this->current_temperature);
    }
    if (!this->thermal_power_sensor_->has_state() ||
        std::isnan(this->thermal_power_sensor_->get_raw_state()) != std::isnan(value) ||
        this->thermal_power_sensor_->get_raw_state() != value) {
      this->thermal_power_sensor_->publish_state(value);
    }
  }
```

Note: `publish_if_changed` compares with `!=`, and `NAN != NAN` is true, so NaN would
be republished on every frame. The explicit check above publishes a NaN exactly once
and then stays quiet until the value changes. Keep that behaviour.

- [ ] **Step 3: Verify the component compiles**

Build a local-component config that configures the new sensors (see Task 3 Step 2
for the YAML) and run `esphome config` and `esphome compile` on it.

Expected: config validates and the compile succeeds with no new warnings.

- [ ] **Step 4: Commit**

```bash
git add components/tcl_ac/tcl_ac.h components/tcl_ac/tcl_ac.cpp
git commit -m "Publish the indoor unit's airflow and sensible thermal power"
```

---

### Task 3: YAML schema, example and CI

**Files:**
- Modify: `components/tcl_ac/climate.py`
- Modify: `examples/advanced.yaml`
- Modify: `.github/workflows/build.yml`

**Interfaces:**
- Consumes: the four setters (Task 2).
- Produces: YAML keys `supply_temperature`, `airflow_curve`, `airflow`, `thermal_power`.

- [ ] **Step 1: Add the schema entries in `components/tcl_ac/climate.py`**

Add to the `esphome.const` import list: `DEVICE_CLASS_VOLUME_FLOW_RATE`,
`UNIT_CUBIC_METER_PER_HOUR`. (`UNIT_VOLUME_FLOW_RATE` does not exist.)

Add a config key for the supply sensor and the curve, outside `MEASUREMENTS` (they
are not measurements):

```python
cv.Optional("supply_temperature"): cv.use_id(sensor.Sensor),
cv.Optional("airflow_curve"): cv.Schema({cv.int: cv.positive_float}),
```

Add the two sensors to `MEASUREMENTS`:

```python
"airflow": _measurement(UNIT_CUBIC_METER_PER_HOUR, DEVICE_CLASS_VOLUME_FLOW_RATE),
"thermal_power": _measurement(UNIT_WATT),
```

`thermal_power` deliberately gets no device class.

Add a validator and wrap the schema so the requirement is enforced at compile time:

```python
def _validate_thermal_power(config):
    if "thermal_power" in config and "supply_temperature" not in config:
        raise cv.Invalid(
            "'thermal_power' needs a 'supply_temperature' sensor: the AC does not "
            "report the outlet air temperature, so it cannot be derived"
        )
    return config
```

and

```python
CONFIG_SCHEMA = cv.All(
    _BASE_SCHEMA.extend({...}).extend(cv.COMPONENT_SCHEMA).extend(uart.UART_DEVICE_SCHEMA),
    _validate_thermal_power,
)
```

In `to_code`, after the existing measurement loop, add:

```python
    if "supply_temperature" in config:
        sens = await cg.get_variable(config["supply_temperature"])
        cg.add(var.set_supply_temperature_sensor(sens))

    if "airflow_curve" in config:
        points = [
            (int(speed), float(flow))
            for speed, flow in config["airflow_curve"].items()
        ]
        cg.add(var.set_airflow_curve([(int(speed), float(flow)) for speed, flow in points]))
```

The C++ setter takes `std::vector<AirflowPoint>`; if the generated call does not
compile with a plain list of tuples, add an overload in `tcl_ac.h` that takes
`std::vector<std::pair<uint16_t, float>>` and converts. Verify with the compile.

- [ ] **Step 2: Verify the schema**

Write a local test config with `supply_temperature`, `airflow_curve`, `airflow` and
`thermal_power` configured, and check:
- `esphome config` passes;
- a config with `thermal_power` but **without** `supply_temperature` fails with the
  expected message;
- a config with neither passes (the sensors are all optional).

- [ ] **Step 3: Add the sensors to `examples/advanced.yaml`**

In the optional-sensors block of the `climate:` entry:

```yaml
    # Airflow and thermal power for a COP. They need an external supply
    # (outlet) air temperature sensor and an airflow calibration curve.
    airflow:
      name: "AC Airflow"
    thermal_power:
      name: "AC Thermal Power"
```

plus the config keys:

```yaml
    supply_temperature: supply_air
    airflow_curve:
      600: 380
      800: 470
      1000: 560
```

and a `supply_air` sensor in the `sensor:` block. Because ESPHome 2026.12 has no
`temperature` platform, use a `template` sensor with a fixed value in the example,
clearly marked as a placeholder.

- [ ] **Step 4: Add the second host test to CI in `.github/workflows/build.yml`**

```yaml
      - name: Unit test the thermal math
        run: |
          c++ -std=c++11 -Wall -Wextra -o thermal_test tests/test_thermal.cpp
          ./thermal_test
```

- [ ] **Step 5: Verify config validation and compile**

Run `esphome config` and `esphome compile` on both examples with the local component.

Expected: both validate and compile.

- [ ] **Step 6: Commit**

```bash
git add components/tcl_ac/climate.py examples/advanced.yaml .github/workflows/build.yml
git commit -m "Expose the airflow and thermal power sensors in the YAML config"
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

Add the two sensors to the sensor table:

| Key | Unit | Notes |
|---|---|---|
| `airflow` | m³/h | From the airflow calibration curve and the reported fan speed |
| `thermal_power` | W | Signed sensible heat flow; `+` delivered to the room |

Add a "COP" section covering:
- the formula and that the component does **not** compute COP;
- the required `supply_temperature` sensor and `airflow_curve`;
- a copy-pasteable template sensor for the COP;
- **the error budget: ≈ ±30%**, and that it is a comparator, not a certified figure;
- that `thermal_power` is NaN in dry mode and that the cooling figure is sensible
  heat only.

Add a "Multisplit" section covering:
- one `tcl_ac` instance per indoor unit, each on its own UART (ESP32: 3 UARTs);
- **the energy counter is the outdoor unit's: configure `energy` / `active_power` on
  exactly one instance**, and the test to run to check whether the units share it;
- the system COP template.

- [ ] **Step 2: Update `PROTOCOL.md`**

Correct the `payload[29]` row. It is currently "indoor fan speed; 0 when stopped,
60..110 running (probably rpm/10)". The new text must record that it is a
**continuous actual speed**, not the commanded step: within one commanded fan step
it takes many values (list the observed sets), so it can be used to derive the
airflow. Keep the scale marked unverified.

- [ ] **Step 3: Update `CHANGELOG.md`**

Add a version entry for the new sensors, the required supply sensor, the NaN
behaviour in dry mode, and the multisplit rule. Do not rewrite the 2.1.0 history.

- [ ] **Step 4: Verify nothing contradicts the code**

Re-read the three files and check every claim about units, signs, NaN behaviour and
the YAML keys against `tcl_ac_thermal.h` and `climate.py`.

- [ ] **Step 5: Commit**

```bash
git add README.md CHANGELOG.md PROTOCOL.md
git commit -m "Document the COP sensors and the multisplit rule"
```
