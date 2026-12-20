# COP measurement and multisplit — design

**Date:** 2026-12-20
**Status:** draft, decisions taken 2026-12-20
**Depends on:** `docs/superpowers/specs/2026-12-20-energy-counter-design.md` (the `0x0A` energy counter, shipped in 2.1.0)

## Intent and the why

The energy counter added in 2.1.0 measures the outdoor unit's **electrical** input.
A COP (coefficient of performance) needs the **thermal** side as well, so it needs the
heat the unit moves between the air and the refrigerant. That is an air-side
measurement:

```
Q̇ [W] = ρ · V̇ · c_p · ΔT  =  0.335 · V̇[m³/h] · ΔT[K]
```

with ρ ≈ 1.2 kg/m³ and c_p ≈ 1005 J/(kg·K). Every input is either already available,
calibratable by the user, or not available at all — this design says which.

## What the protocol does and does not give us

Established from `captures/` (428 STATUS frames) and written up in `POWER_ANALYSIS.md`:

| Quantity | Available? | Source |
|---|---|---|
| Electrical input | ✔ | `0x0A` energy counter (2.1.0) |
| Return/room air temperature | ✔ | `payload[12..13]`, whole °C, lags; or the external `sensor:` |
| **Supply (outlet) air temperature** | **✗** | **not in the protocol** — all 55 payload bytes are accounted for |
| **Volumetric airflow** | **~** | `payload[29]`, a *continuous* speed signal, but no flow measurement |
| Indoor coil temperature | ~ | `payload[25]`, refrigerant side, not supply air |

**Supply air temperature must come from an external sensor.** The indoor coil
temperature is not a substitute: it is the refrigerant-side coil (it reached ~51 °C
while heating, well above the supply air), and it is not a temperature the room air
ever reaches.

## Two findings that change the request

### The airflow table does not need to be per operation mode

`payload[29]` is a **continuous** fan-speed signal, not the commanded step. Within a
single commanded fan step it takes many values:

| commanded fan step | `payload[29]` values seen |
|---|---|
| 0 (auto) | 60, 68, 74, 78, 80, 82, 84, 88, 90, 92, 96, 98, 100, 102, 104, 106, 108, 110 |
| 1 | 60, 80, 85, 90, 92, 98, 100 |
| 2 | 80, 86, 92 |
| 3 | 80, 98, 108 |
| 4 | 80, 86, 108 |
| 5 | 86, 92, 98 |

So the AC reports what the fan is *actually* doing, and it picks a different speed in
different modes — for the same user setting. A per-mode × per-step table would have
to encode that, and would still be stuck at "unknown" in auto fan mode, where the
speed moves continuously.

**One calibration curve per indoor unit — reported speed → m³/h — covers every mode
including auto.** The curve is per unit because indoor units of different sizes have
different fans.

### The energy counter belongs to the outdoor unit

The counter tracks compressor load and does not advance at all during fan-only
operation while the indoor fan runs. So it is the **outdoor** unit's electricity.
On a multisplit all indoor units serve one outdoor unit, so every unit's `0x0A`
reply would report the same shared total. **This is inferred, not measured** — see
"Open points".

## Decisions taken

1. **The component publishes thermal power; COP is composed in YAML.** A single
   shared denominator makes per-unit COP physically meaningless, so the component
   does not compute one. The user writes a template sensor.
2. **A supply-air temperature sensor is required for the thermal features.** Without
   it, `airflow`, `energy` and `active_power` still work; `thermal_power` is not
   offered at all.
3. **Multisplit stays one component instance per indoor unit.** The component
   already supports N instances on N UARTs. The only new rule is about who owns the
   shared energy counter, plus documentation.

## Goals

- Publish the indoor unit's **airflow** in m³/h, from a user-supplied calibration
  curve and the reported fan speed.
- Publish the indoor unit's **thermal power** in W, signed: positive is heat
  delivered to the room (heating), negative is heat removed from it (cooling).
- Keep the existing `energy` / `active_power` semantics untouched.
- Make the multisplit arrangement explicit and safe: exactly one instance owns the
  shared outdoor energy counter.

## Non-goals

- Computing COP inside the component (decision 1).
- Latent cooling / dry-mode capacity — it cannot be derived from air temperature
  alone.
- Any thermal output for the outdoor unit.
- Changing the `0x0A` polling behaviour.

## Anti-goals

- Publishing a number whose error bar the user cannot see. `thermal_power` must be
  `NAN` rather than a plausible-looking value when it cannot be computed.
- Publishing a per-unit COP that is really a share of a shared denominator.

## The error budget, stated up front

COP = Q̇ / W, and Q̇ carries every uncertainty:

| input | uncertainty | effect on Q̇ |
|---|---|---|
| airflow V̇ (uncalibrated) | ±15–25% | ±20% |
| ΔT: ±0.5 K on the supply sensor, ±0.5–1 K on the room sensor | — | ±10% on a 10 K span |
| ρ, c_p | ±1% | ±1% |
| → **Q̇** | | **±25–30%** |
| electrical W (energy counter) | ±3–5% | ±5% |
| → **COP** | | **≈ ±30%** |

A computed COP of 3.0 means roughly 2.1–3.9. **This is a comparator** — eco vs turbo,
unit A vs unit B, before vs after a change — not a certified figure. It becomes
meaningful once calibrated against one known reference (a measured airflow, or a
reference COP at one operating point).

Two mode-specific caveats:

- **Dry mode**: the latent load dominates and air temperature says nothing about it.
  `thermal_power` is published as `NAN` in dry mode rather than a sensible-only
  value that would overstate the COP.
- **Cooling**: only the sensible part is measured. The published value is the
  sensible cooling; the true capacity is higher, so the COP computed from it reads
  high unless latent load is added.

## Constraints

- The component must not compute a COP (decision 1).
- `thermal_power` requires a configured supply sensor (decision 2). This is a
  **compile-time** configuration error, not a silently dead sensor.
- The energy counter is the outdoor unit's: exactly one instance in a multisplit may
  configure `energy` / `active_power`.
- The airflow curve is per indoor unit and per installation. Dirt in the filter
  changes the fan curve over time; it is a calibration, not a constant.
- The `fan_speed` sensor's scale is inferred (`payload[29] × 10`, "probably rpm/10").
  The curve is keyed on the numbers that sensor shows, so the curve stays valid even
  though the scale is unconfirmed.

## Approaches considered

| | Approach | Trade-off |
|---|---|---|
| A | **Per-unit speed→flow curve, thermal power in the component, COP in YAML** | One calibration per unit; works in auto fan mode; COP composes for both single-unit and multisplit. Chosen. |
| B | Per-mode × per-step airflow table | Cannot express auto fan mode; 30 numbers per unit; the mode dependence is already reported by `payload[29]`. Rejected. |
| C | Component computes COP | Breaks for multisplit, where the denominator is shared. Rejected (decision 1). |
| D | Coil temperature as a supply-air proxy | The coil is refrigerant-side and runs 5–10 K above supply air; the error compounds to ≈ ±40% on Q̇. Rejected (decision 2). |

**Chosen: A.**

## The design

### Configuration

```yaml
climate:
  - platform: tcl_ac
    id: living
    name: "Living Room"
    uart_id: uart_living

    # Supply (outlet) air temperature, in the outlet air stream. Required for
    # thermal_power. Without it the energy sensors still work.
    supply_temperature: living_supply

    # Airflow calibration: reported fan speed -> volumetric flow in m³/h.
    # The keys are the values the `fan_speed` sensor shows.
    airflow_curve:
      600: 380
      800: 470
      1000: 560

    # New sensors
    airflow:
      name: "AC Airflow"
    thermal_power:
      name: "AC Thermal Power"
```

`airflow_curve` is a mapping of reported speed → m³/h. It is interpolated linearly
between points and clamped outside the range. Keys are the values the existing
`fan_speed` sensor publishes (`payload[29] × 10`), so a calibration is taken from
what the user can actually read.

### New sensors

| Key | Unit | Meaning |
|---|---|---|
| `airflow` | m³/h | Volumetric flow from the curve at the reported fan speed |
| `thermal_power` | W | Signed sensible heat flow: `+` delivered to the room, `−` removed from it |

`airflow` is published on every status frame (the fan speed moves continuously, so
this tracks at the 5 s poll rate). `thermal_power` is published on every status
frame too, from the current airflow and temperatures.

### Computation

```
flow     = interpolate(airflow_curve, reported_speed)
ΔT       = T_supply − T_room
thermal  = 0.335 · flow · ΔT          (NaN in dry mode, NaN if the supply sensor
                                       has no reading)
```

`T_room` is the component's `current_temperature`: the external `sensor:` when
configured, otherwise the AC's own room sensor. That keeps the COP internally
consistent — both sides of ΔT then come from the same room reference.

### COP in YAML

```yaml
sensor:
  - platform: template
    id: ac_cop
    name: "AC COP"
    accuracy_decimals: 2
    update_interval: 60s
    lambda: |-
      if (!isnan(id(ac_thermal_power).state) && id(ac_active_power).state > 0.0) {
        return id(ac_thermal_power).state / id(ac_active_power).state;
      }
      return NAN;
```

For cooling, divide by the magnitude instead: `fabsf(id(ac_thermal_power).state)`.

### Multisplit

Each indoor unit is an ordinary `tcl_ac` instance on its own UART — this already
works and needs no code change. ESP32 gives 3 UARTs; ESP8266 gives 1, so a larger
multisplit needs more than one controller.

The rule: **exactly one instance configures `energy` and `active_power`**, because
the counter is the outdoor unit's. The others leave them out and send no `0x0A`
query at all. A system COP is then:

```yaml
    lambda: |-
      const float heat = id(living_thermal_power).state + id(bedroom_thermal_power).state;
      if (!isnan(heat) && id(outdoor_power).state > 0.0) return heat / id(outdoor_power).state;
      return NAN;
```

## What's left for the builder

1. `components/tcl_ac/tcl_ac_thermal.h` — new, ESPHome-free: the airflow curve
   interpolation and the thermal power formula.
2. `tests/test_thermal.cpp` — host tests for both, including the curve's edges.
3. `components/tcl_ac/tcl_ac.h` / `.cpp` — the two sensors, the curve, the supply
   sensor id, and the publication in `publish_measurements_`.
4. `components/tcl_ac/climate.py` — `supply_temperature`, `airflow_curve`,
   `airflow`, `thermal_power`; a compile-time error when `thermal_power` is
   configured without `supply_temperature`.
5. `README.md` — the new sensors, the COP recipe, the error budget, the multisplit
   rule.
6. `PROTOCOL.md` — correct `payload[29]`: it is a continuous actual fan speed, not
   the commanded step.
7. `CHANGELOG.md` — new version entry.

## Open points

- **Is the `0x0A` counter shared between indoor units on a multisplit?** Inferred
  from the single-unit captures (it tracks compressor load, so it is the outdoor
  unit's) but never measured on a multisplit. *Measure before relying on the rule:*
  query `0x0A` from two indoor units on one outdoor unit and compare the counters.
  If they differ, each unit reports its own share and every instance should
  configure the energy sensors; if they are identical, only one may.
- **The `payload[29]` scale.** The curve is keyed on values the `fan_speed` sensor
  shows, so the scale does not have to be right for the airflow to be right. The
  label "rpm" remains inferred.
- **The fan curve drifts with filter loading and with the indoor unit's duct.**
  The calibration is per installation and should be re-checked occasionally.
- **A supply-air sensor in the outlet stream is awkward to mount** on a wall unit.
  It is the only route to the thermal side, so a unit that cannot host one simply
  does not get `thermal_power` — and does not get COP.
- **Dry-mode latent load** stays out of scope. If it matters, it needs a humidity
  measurement on the return air, which the protocol does not provide.
