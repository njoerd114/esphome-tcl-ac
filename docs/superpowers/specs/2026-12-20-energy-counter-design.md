# Energy counter sensor exposure — design

**Date:** 2026-12-20
**Status:** approved (2026-12-20, in conversation)

## Intent and the why

The AC's STATUS packet has no watt field and no power-factor field. Its current byte
(`payload[41]`) is whole amperes, so `V × I` is quantized to ~230 VA and reads exactly
`0 VA` whenever the load is below ~0.5 A. The user's original question — whether active
power is readable from the device — has the answer: **not from STATUS, but yes from
command `0x0A`**, whose 51-byte reply carries a cumulative energy counter in packed BCD
plus a 120 s tick counter (see `POWER_ANALYSIS.md`).

That counter is the only real energy measurement the device produces. It is free — no
hardware, no wiring — but it is currently unreachable because v2.0.0 removed the periodic
`0x0A` query (`CHANGELOG.md`: *"Their answers carry no usable data."* — which the
capture analysis has since disproved).

This change exposes it as ordinary ESPHome sensors so it can be charted, costed and
compared against an external meter.

## Goals

- Expose the `0x0A` cumulative energy counter as an optional sensor (`energy`, kWh,
  `total_increasing`).
- Expose tick-aligned average active power as an optional sensor (`active_power`, W,
  `measurement`).
- Both opt-in via YAML under the `climate:` entry, matching the existing
  `MEASUREMENTS` pattern exactly.
- **Zero behaviour change when neither sensor is configured** — no extra UART traffic
  on the default configuration.

## Non-goals

- Instantaneous watts. The counter latches every 120 s; the value is a 2-minute average.
- Whole-appliance energy. The counter meters the outdoor/compressor unit only; the
  indoor unit's ~34–45 W is not included.
- Thermal output or COP. The counter measures electrical input.
- Changing or deprecating the existing `current` / `voltage` sensors.
- Decoding command `0x05` (still the one unexplored response).

## Anti-goals

- **Never publish a power value derived from `V × I`.** It reads zero in standby and is
  biased ~8 % low at load. Publishing it beside the real number would invite misreading.
- **Never let the energy sensor decrease.** `total_increasing` breaks if the value goes
  backwards.

## Constraints

- The AC drops any request sent while it is still answering, so the `0x0A` request must
  share the component's existing one-request-at-a-time scheduler.
- The `0x0A` reply is 51 bytes with a 45-byte payload. The existing generic framing
  (`5 + length + 1`) already handles it; only command dispatch is new.
- The tick period is a device constant of 120 s, measured over 8 increments / 960.3 s.
- The BCD digit order is `payload[3]`, `payload[16]`, `payload[15]` — not adjacent in the
  packet. The alternative reading is ruled out because it produces a decreasing sequence.
- The integer-kWh bytes `payload[4..6]` were `0x00` in all 23 recorded frames, so the
  rollover at 1 kWh is **unverified locally** and their ordering comes from an external
  source.
- ESPHome sensor state is a float; the energy is published in kWh.

## Approaches considered

| | Approach | Trade-off |
|---|---|---|
| A | Publish the raw counter only; let the user differentiate | Simplest, but the tick phase is only known to ±60 s, so differencing consecutive polls yields alternating zero/spike values. A user differentiating naively gets nonsense. |
| B | **Counter + tick-aligned power derived in the component** | The tick counter makes the interval length exact (Δt = Δtick × 120 s), so the derived average is correct; only its wall-clock alignment is uncertain. Chosen. |
| C | Skip it; rely on an external meter only | An external meter is strictly better for whole-appliance instantaneous power, but the counter is free, covers the compressor (≈95 % of load while running) and is complementary to an external meter: `indoor draw = external total − counter`. |

**Chosen: B.**

## The design

### Config surface (YAML, under `climate:`)

```yaml
climate:
  - platform: tcl_ac
    id: my_ac
    name: "Living Room AC"

    energy:                    # optional, kWh, total_increasing
      name: "AC Energy"
    active_power:              # optional, W, measurement
      name: "AC Active Power"
```

### Behaviour

- The component polls `0x0A` **only if** `energy` or `active_power` is configured.
- Request: `BB 00 01 0A 03 02 00 05 B4` (9 bytes, checksum computed by the existing
  `xor_checksum_`). These are the bytes verified working on this unit in the captures;
  the `05 00 00` variant from the community source is untested here.
- Poll interval: 60 s. The counter latches every 120 s, so a 60 s poll catches every
  tick, and a lost poll is recoverable because the tick counter says how many ticks
  elapsed.
- Priority: SET → raw → POLL → `0x0A`. The core poll path keeps priority; the energy
  request goes out on the next scheduler slot.

### Decode

```
energy_u = bcd(p[6])*10000 + bcd(p[5])*100 + bcd(p[4])   // whole kWh
         + bcd(p[3])*10000 + bcd(p[16])*100 + bcd(p[15]) // fraction, 1e-6 kWh
tick    = p[17] | (p[18] << 8)                           // uint16 LE, +1 per 120 s
```

Published as `energy = energy_u * 1e-6` kWh.

### Derived power

```
P[W] = Δcounter × 3.6 / (Δtick × 120)
```

`Δtick` is taken from the tick counter, so a missed poll is handled exactly. The result
is the average over that tick interval; only *when* the interval fell is uncertain
(±60 s).

### Guards

- Non-BCD nibbles in any of the six energy bytes → reject the frame, log a warning.
- Counter moved backwards → do not publish; re-baseline.
- Derived power outside 0…5000 W → treat the reading as suspect (this is what catches
  the unverified kWh rollover if it ever misbehaves), log loudly, re-baseline.

### Naming caveat to document

`active_power` reads in Home Assistant as "the AC's power", but it is the **outdoor
unit's** 2-minute average electrical input. The README sensor table must say so.

## What's left for the builder

1. `components/tcl_ac/tcl_ac.h` — command/payload constants, poll interval, tick
   period, setters, member state, `parse_energy_` declaration.
2. `components/tcl_ac/tcl_ac.cpp` — request builder, reply parsing, publishing, scheduler
   entry, guards.
3. `components/tcl_ac/climate.py` — two schema entries and the needed
   `esphome.const` imports.
4. `README.md` — sensor table rows + example YAML.
5. `examples/advanced.yaml` — the two sensors, so CI compiles them.
6. `CHANGELOG.md` — new version entry; correct the 2.0.0 claim that `0x0A` carries no
   usable data.
7. `PROTOCOL.md` — correct the `0x0A` section (tick counter offset, the energy bytes,
   the "constant" claim). The component now depends on this layout, so the document
   must not contradict the code.

## Open item carried into the implementation

The kWh rollover at 1 000 000 (1 kWh) is unverified. From the recorded 0.550245 kWh,
roughly 30 minutes of heating at 900 W crosses it. Until that is observed, the
cumulative sensor should not be trusted for long-term cost accounting. This is called
out in the README and CHANGELOG.
