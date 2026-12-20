# Active Power, Current and Power-Factor Analysis

Analysis of the 2026-12-15 captures (`captures/*.jsonl`) plus external protocol sources,
focused on whether the TCL AC can report **active power in watts**, and on how well
`voltage × current` from the STATUS payload works.

All byte offsets below use the repo convention: `payload[n]` counts from packet byte 5
(first byte after the length field).

---

## Verdict

- **STATUS (0x03/0x04, 61-byte answer): NO.** There is no instantaneous active-power,
  power-factor or energy field in the 55-byte STATUS payload. `payload[41]` is whole
  amperes only (`0..5`), and every candidate neighbour/field (`payload[42]`–`[45]`,
  `[48]`–`[52]`) is constant across all 428 valid STATUS frames; `[53]`/`[54]` only ever
  show a `0x02` transient unrelated to load. Consequently `V × I` from STATUS is **not**
  accurate: at the documented 4 A / 985 W point it reads only 900–908 VA (−7.8 % to
  −8.6 %), and in standby it reads 0 VA against ~80 W measured on the mains meter (−100 %),
  because 80 W / 230 V ≈ 0.35 A rounds to `0 A` in a 1 A-LSB byte.
- **Device overall: PARTIALLY — via command 0x0A, not STATUS.** The 0x0A diagnostic reply
  carries a **cumulative active-energy counter in kWh (packed BCD)** in
  `payload[3]`, `payload[15]` and `payload[16]` (fraction), with
  `payload[4..6]` as the integer kWh part, plus a 16-bit tick counter at
  `payload[17..18]` (little-endian, +1 per ~120 s). This matches the layout documented in
  `adaasch/AC-hack` and is present and advancing in all 23 `0x0A` replies in the captures
  **(captures A and B; capture D has no 0x0A query)**. Differencing consecutive values
  gives **average** active power per ~2-minute tick; in capture B the counter rises from
  `0.550245 kWh` to `0.724164 kWh` (0.173919 kWh over 960.3 s = 652.0 W average) and
  yields 684 W, 886 W, 1029 W and 1142 W on the steady 64 Hz load intervals — and
  **~35–46 W in an interval where STATUS reports `0 A` / 0 VA** (bound in
  [§4](#4-active-power-from-the-0x0a-energy-counter); the lower bound is the worst case
  for the tick phase, not a measurement error). It is **not** instantaneous watts, and
  it meters the compressor/outdoor unit only: in capture A (fan-only, compressor idle)
  it did not advance at all over 360 s.

The user's standby hypothesis is confirmed: whole-amp STATUS current cannot represent the
~80 W idle draw (`payload[41] == 0x00`, `payload[40] × payload[41] = 0 VA`).

> Note: this report also corrects the local `PROTOCOL.md` description of 0x0A (see
> [0x0A byte map](#0x0a-energy-reply-byte-map) below): the tick counter is at
> `payload[17..18]` in the recorded frames, not `payload[16..17]`, and `payload[3]`,
> `[15]`, `[16]` are not constant — they are the BCD energy value. `PROTOCOL.md` has
> since been corrected, and the component now exposes the counter — see
> [As of this commit](#as-of-this-commit) at the top.

### As of this commit

This report is a snapshot of the repository at `795aa30`, before the energy sensors
were added. Two statements below were true when it was written and are no longer:

- The `0x0A` counter is now exposed by the component as the optional `energy` and
  `active_power` sensors. See `README.md` → "Energy Sensors" and `CHANGELOG.md` 2.1.0.
- `PROTOCOL.md`'s `0x0A` section has been corrected as described above.

The analysis itself — the byte layout, the measurements, the error budget — is
unaffected.

---

## Scope and data

| Capture | Lines | Valid STATUS frames (cmd 0x04 / 0x03) | 0x0A replies | 0x09 replies |
|---|---:|---:|---:|---:|
| `2026-12-15-A-fan-display-louvers.jsonl` | 297 | 93 (62 / 31) | 7 | 7 |
| `2026-12-15-B-heat-presets.jsonl` | 533 | 188 (164 / 24) | 16 | 16 |
| `2026-12-15-D-raw-fan-steps-verification.jsonl` | 412 | 147 (105 / 42) | 0 | 0 |
| **Total** | **1242** | **428 (331 / 97)** | **23** | **23** |

- Selection rule: `k == "rx"`, 61 bytes, command byte `b[3] ∈ {0x03, 0x04}`, payload length
  `b[4] == 0x37` (55), and XOR checksum verified. All 428 frames passed the checksum check.
  8 malformed/truncated RX fragments in capture A (lengths 5, 12, 28, 33, 49, 56) were
  ignored.
- The captures log only one external sensor, `raum_temperatur` (DHT22). **No mains
  power-meter readings are logged in the capture files**; the watt figures used below
  (80 W, 455–490 W, 985 W) are the prose cross-checks in `PROTOCOL.md` lines 232–240.
- Representative STATUS frames cited below:
  - `I=0`: `captures/2026-12-15-A-fan-display-louvers.jsonl:4` t=1797347793.30 V=233 freq=0;
    `captures/2026-12-15-B-heat-presets.jsonl:7` t=1797348228.27 V=231 freq=0.
  - `I=1`: `captures/2026-12-15-B-heat-presets.jsonl:30` t=1797348263.37 V=230 freq=44.
  - `I=2`: `captures/2026-12-15-B-heat-presets.jsonl:48` t=1797348288.38 V=230 freq=52.
  - `I=3`: `captures/2026-12-15-B-heat-presets.jsonl:231` t=1797348603.45 V=229 freq=64.
  - `I=4`: `captures/2026-12-15-B-heat-presets.jsonl:295` t=1797348753.51 V=227 freq=64;
    `captures/2026-12-15-D-raw-fan-steps-verification.jsonl:328` t=1797351198.33 V=226 freq=64.
  - `I=5`: `captures/2026-12-15-B-heat-presets.jsonl:389` t=1797348968.51 V=226 freq=64.

---

## Evidence table

| # | What was measured | How / source | Result |
|---:|---|---|---|
| 1 | STATUS frame census | All captures, 61-byte cmd 0x03/0x04 responses | 428 valid frames (93 A + 188 B + 147 D); 331 cmd 0x04, 97 cmd 0x03; all checksums valid |
| 2 | Does `payload[41]` have a fractional-amp neighbour? | Distinct values of `payload[42]`, `[43]` over 428 frames | **No.** Both are `0x00` in all 428 frames; `payload[41]` takes only `00,01,02,03,04,05` |
| 3 | Hidden active-power / PF / energy field in STATUS? | Distinct values of every payload byte 0..54 (Appendix) | **None.** `p[36..39]` = `0x00`, `p[42..43]` = `0x00`, `p[44]=0x54`, `p[45]=0x40`, `p[48..49]=0x00`, `p[50]=0x7A`, `p[51..52]=0x00` — all constant in all 428 frames. Only `p[53]/p[54]` toggle, to `0x02` in 10/11 frames, unrelated to current |
| 4 | Is `payload[41]` whole amps only? | Value distribution over 428 frames | `0 A`: 269; `1 A`: 12; `2 A`: 34; `3 A`: 54; `4 A`: 50; `5 A`: 9. No fractional step anywhere |
| 5 | Voltage `payload[40]` | Distinct values over 428 frames | 11 values `0xE0..0xEA` = 224..234 V; falls with load: I=0 → 228..234 V; I=4 → 225..227 V; I=5 → 224..226 V |
| 6 | `V × I` range from STATUS | `payload[40] * payload[41]` for all 428 frames | 0..1130 VA (by display current: 0; 228–230; 454–460; 678–687; 900–908; 1120–1130) |
| 7 | Any byte changing in step with freq[34]/state[35]/V[40]/I[41]? | Grouped every varying byte by each driver byte | No candidate power byte: every varying byte other than `p[34]`, `p[35]`, `p[40]`, `p[41]` itself still varies *within* a single driver value (so depends on other inputs such as louvers/test steps). None of `p[42]`–`p[52]` vary at all |
| 8 | `p[42]`, `[43]`, `[44]`, `[45]`, `[46..54]` load probe | Values/counts over 428 frames | `p[42]=0x00` (428), `p[43]=0x00` (428), `p[44]=0x54` (428), `p[45]=0x40` (428); `p[46]`/`p[47]` vary only with louver test steps (A, D); `p[48]=0x00`, `p[49]=0x00`, `p[50]=0x7A`, `p[51]=0x00`, `p[52]=0x00` all 428; `p[53]=p[54]=0x00` in 418/417 frames, `0x02` in 10/11 frames only |
| 9 | `p[53]`/`p[54]` transient | Occurrences in B | t=1797349118.56–1797349163.55 (`B:437..469`): `p54=0x02` first, `p53=0x02` from t=1797349123.40; both back to 0 at t=1797349168.5 when freq→0. During `I=5` and steady `I=4` they are `0x00`, so not a load/power field |
| 10 | STATUS apparent vs documented meter | PROTOCOL.md lines 232–240 + STATUS values | 4 A / 985 W: `V×I` = 900–908 VA (**−7.8 % to −8.6 %**; mean 904.6, **−8.2 %**); implied naive PF 1.085–1.094 (>1, impossible). 2 A / 455–490 W: `V×I` = 454–460 VA (−0.2 %..+1.1 % at 455 W; −7.3 %..−6.1 % at 490 W); naive PF 0.989–1.079. Rest / 80 W: `V×I` = 0 VA (−100 %) |
| 11 | 0x0A energy counter (new) | 23 `0x0A` frames, BCD decode (see below) | Capture A: constant `0.550245 kWh` over 360.1 s (7 frames, `A:32..295`) while in fan-only. Capture B: `0.550245 → 0.724164 kWh` over 960.3 s (`B:23,114,183,235,287,339,391,423,501`), +0.173919 kWh = 652.0 W average |
| 12 | 0x0A tick counter | `payload[17] | payload[18]<<8` across all 23 frames | `0xBF8B` (`49035`) → `0xBF97` (`49047`), 12 increments over 1380.3 s (A start to B end); in B 8 increments over 960.3 s = 120.0 s/tick |
| 13 | 0x0A vs STATUS cross-check | `P = ΔE / Δt` per tick vs integrated `V×I` | Steady-load intervals (aligned grid): energy-derived 684 W / 886 W / 1029 W / 1142 W vs displayed `V×I` 642 W / 810 W / 903 W / 1075 W (ratios 1.06, 1.09, 1.14, 1.06). Total B: 652.0 W vs 566.0 W (+15.2 %). On steady-load intervals energy is **≥** displayed `V×I` — only possible because displayed current is below true current |
| 14 | 0x0A low-load visibility | Capture B tick 49041 | +0.001537 kWh over 120 s = **46.1 W** while STATUS shows `I=0`, freq=0, state `0xC0`, 0 VA across the whole interval. Bound: the AC's internal tick moment lies somewhere in the 60 s between the two polls that bracket it, so the window can contain up to **3.0 s** of compressor running (the unit stopped at t+95.1). Worst case (compressor at 985 W) the residual standby draw is **21.5 W**; best case (compressor fully outside) it is **46.1 W**. Defensible statement: **~35 W of real standby draw that STATUS cannot report at all** |
| 15 | External repos (STATUS) | Raw source reads at pinned commits | Neither `I-am-nightingale/tclac` nor `lNikazzzl/tcl_ac_esphome` documents or parses current, voltage, power, power factor or energy at any STATUS offset (see References) |
| 16 | External protocol source (0x0A) | `adaasch/AC-hack` `Readme.md` §0x0A | Documents 0x0A as "Diagnostics, energy": BCD energy fraction at `[3]`, `[0x10]`, `[0x0F]`, kWh integer at `[6]`, `[5]`, `[4]`, tick u16 LE at `[0x11]`, `[0x12]`; states it meters compressor/outdoor unit only and does not advance in fan-only. Matches the local captures |

---

## Byte map: STATUS measurement region `payload[24..54]`

Marks follow `PROTOCOL.md`: ✔ cross-checked or switched; ~ plausible/scale not checked; ? unknown.

| payload | Observed in 428 frames | Meaning | Mark |
|---|---|---|---:|
| [24] | `0x20` constant in all 428 | unknown | ? |
| [25] | 34 values `0x5C..0xB1` (92..177) | indoor coil temp `raw × 0.4 − 20 °C` | ~ |
| [26] | `0xFF` constant in all 428 | unknown | ? |
| [27] | `0x42` constant in all 428 | unknown | ? |
| [28] | `0x00`, `0x80` | quiet | ✔ |
| [29] | 21 values `0x00`, `0x3C..0x6E` (0, 60..110) | indoor fan speed (probably rpm/10) | ~ |
| [30] | `0x1D`, `0x1E` | outdoor temperature `raw − 20 °C` | ✔ |
| [31] | 27 values `0x0B..0x25` | outdoor coil temp `raw − 20 °C` | ~ |
| [32] | 81 values `0x1B..0x7B` | compressor discharge temp `raw − 20 °C` | ~ |
| [33] | 29 values `0x00..0x53` (0..83) | requested compressor frequency Hz | ~ |
| [34] | 17 values `0x00..0x40` (0..64) | actual compressor frequency Hz | ~ |
| [35] | `0x80`, `0xC0`, `0xCA` | off / on / compressor running | ~ |
| [36] | `0x00` constant in all 428 | no data | ? |
| [37] | `0x00` constant in all 428 | no data | ? |
| [38] | `0x00` constant in all 428 | no data | ? |
| [39] | `0x00` constant in all 428 | no data | ? |
| [40] | 11 values `0xE0..0xEA` (224..234) | mains voltage V | ~ |
| [41] | 6 values `0x00..0x05` (0..5) | current draw, whole A only | ✔ |
| [42] | `0x00` constant in all 428 | **empty** — no fractional amps, no PF, no power | ? |
| [43] | `0x00` constant in all 428 | **empty** — no fractional amps, no PF, no power | ? |
| [44] | `0x54` constant in all 428 | unknown | ? |
| [45] | `0x40` constant in all 428 | unknown | ? |
| [46] | `0x00,01,02,03,05,0D,15,1D` | vertical louver (SET packet[32] coding) | ✔ |
| [47] | `0x01,02,03,04,05,15,1D,25` | horizontal louver (SET packet[33] coding) | ✔ |
| [48] | `0x00` constant in all 428 | no data | ? |
| [49] | `0x00` constant in all 428 | no data | ? |
| [50] | `0x7A` constant in all 428 | unknown | ? |
| [51] | `0x00` constant in all 428 | no data | ? |
| [52] | `0x00` constant in all 428 | no data | ? |
| [53] | `0x00` / `0x02` (10 frames, B only) | transient flag, not load-related (`B:437..469`) | ? |
| [54] | `0x00` / `0x02` (11 frames, B only) | transient flag, not load-related (`B:437..469`) | ? |

No byte in `payload[41..54]` other than the whole-amp current and the unrelated
`[53]/[54]` transient ever changes; in particular **there is no hidden byte that steps
with compressor frequency, state or current**.

### Fractional-amp probe

At every current step in the captures, the six bytes `p[38..43]` were inspected
(`p[40]` = V, `p[41]` = I, `p[42]` = `p[43]` = `0x00`):

| Step event | Frame | `p[38..45]` hex | freq | state |
|---|---|---|---|---|
| `0→1 A` | B t=1797348263.37 | `00 00 E6 01 00 00 54 40` | 44 | 0xCA |
| `1→2 A` | B t=1797348288.38 | `00 00 E6 02 00 00 54 40` | 52 | 0xCA |
| `2→3 A` | B t=1797348603.45 | `00 00 E5 03 00 00 54 40` | 64 | 0xCA |
| `3→4 A` | B t=1797348753.51 | `00 00 E3 04 00 00 54 40` | 64 | 0xCA |
| `4→5 A` | B t=1797348968.51 | `00 00 E2 05 00 00 54 40` | 64 | 0xCA |

Only `p[40]` (voltage) and `p[41]` (current) move; `p[42]`/`p[43]` never change. There is
no tenths-of-an-amp byte and no power-factor byte.

### 0x0A energy reply byte map

From the 23 `0x0A` replies (51 bytes total: 5 header + 45 payload + XOR). All have
`p[0]=0x04`, `p[2]=0x0C`. Non-zero payload bytes observed:

| payload | Observed in 23 frames | Meaning | Mark |
|---|---|---|---:|
| [0] | `0x04` constant | response marker (same as adaaasch) | ✔ |
| [2] | `0x0C` constant | counters present (adaasch: `0x04` = no data, `0x0C` = counters present) | ✔ |
| [3] | `55,56,58,61,65,68,72` (all valid BCD) | energy fraction, most-significant BCD pair: `bcd(p3) × 10^4` in 10^-6 kWh | ✔ |
| [4] | `0x00` constant | energy integer kWh, low BCD pair | ~ (all frames <1 kWh) |
| [5] | `0x00` constant | energy integer kWh, middle BCD pair | ~ |
| [6] | `0x00` constant | energy integer kWh, high BCD pair | ~ |
| [7..14] | `0x00` constant | zero | ? |
| [15] | varying valid BCD (`45,18,55,60,83,97,68,64`) | energy fraction, least-significant BCD pair: `bcd(p15)` in 10^-6 kWh (1 mWh/LSB) | ✔ |
| [16] | varying valid BCD (`02,77,92,38,66,61,04,85,41`) | energy fraction, middle BCD pair: `bcd(p16) × 100` in 10^-6 kWh | ✔ |
| [17] | `8B..97` (13 values) | tick counter low byte | ✔ |
| [18] | `0xBF` constant | tick counter high byte; u16 LE `0xBF8B..0xBF97` = 49035..49047, +1 per ~120 s | ✔ |
| [19..44] | `0x00` constant | zero | ? |

Decode (matching `adaasch/AC-hack`):

```
bcd(v)   = (v >> 4) * 10 + (v & 0x0F)
kWh      = bcd(p[6])*10000 + bcd(p[5])*100 + bcd(p[4])
         + (bcd(p[3])*10000 + bcd(p[16])*100 + bcd(p[15])) / 1e6
tick     = p[17] | (p[18] << 8)
```

Worked example, `captures/2026-12-15-B-heat-presets.jsonl:23` t=1797348253.23:
`p3=0x55(55), p15=0x45(45), p16=0x02(2)` → `55×10000 + 2×100 + 45 = 550245` →
**0.550245 kWh**; `p17=0x8F, p18=0xBF` → tick 49039.
Final frame, `B:501` t=1797349213.49: `p3=0x72(72), p15=0x64(64), p16=0x41(41)` →
`72×10000 + 41×100 + 64 = 724164` → **0.724164 kWh**; tick 49047.

The integer kWh bytes `p[4..6]` were always zero because the meter was below 1 kWh
throughout; that part of the layout comes from `adaasch/AC-hack`, not from local data.

---

## Numeric analysis

### 1. Apparent power from STATUS (`payload[40] × payload[41]`)

| Displayed I | n | Observed V (V) | `V×I` min–max (VA) | Mean `V×I` (VA) |
|---:|---:|---:|---:|---:|
| 0 A | 269 | 228..234 | 0 | 0.0 |
| 1 A | 12 | 228..230 | 228..230 | 229.4 |
| 2 A | 34 | 227..230 | 454..460 | 456.5 |
| 3 A | 54 | 226..229 | 678..687 | 680.8 |
| 4 A | 50 | 225..227 | 900..908 | 904.6 |
| 5 A | 9 | 224..226 | 1120..1130 | 1125.0 |

Overall range **0..1130 VA**. The 5 A readings (1120–1130 VA) occurred only at
64 Hz in capture B (`B:389` onward) and capture D (`D:328`); `PROTOCOL.md` records no
meter value for 5 A. At 4 A the largest `V×I` is 908 VA — still below the documented
985 W.

### 2. Pairing device readings with the documented mains-meter values

The captures cannot pair a frame with a meter reading (no meter log). Using only the
documented statements in `PROTOCOL.md` lines 232–240 plus the STATUS readings, the
consistent pairings are:

| Documented meter | Compatible STATUS readings | `V×I` (VA) | Naive PF `W/(V×I)` | PF bounds if true I in nearest bin `[I−0.5, I+0.5)` | PF bounds if true I in trunc bin `[I, I+1)` | `V×I` error vs W |
|---|---:|---:|---:|---:|---:|---:|
| Rest ~80 W | `I=0`, V 228..234 (`A:4`, `B:7`) | 0 | undefined | ≥0.684 (for I_true<0.5 A) | ≥0.342 (for I_true<1 A) | **−100 %** |
| 4 A at 985 W | `I=4`, V 225..227 (`B:295`, `D:328`) | 900..908 | **1.085..1.094** (impossible, >1) | **0.964..1.000** | **0.868..1.000** | **−7.8 %..−8.6 %** (mean −8.2 %) |
| 2 A at 455 W | `I=2`, V 227..230 (`B:48`) | 454..460 | 0.989..1.002 | 0.791..1.000 | 0.659..1.000 | −0.2 %..+1.1 % |
| 2 A at 490 W | `I=2`, V 227..230 | 454..460 | **1.065..1.079** (impossible, >1) | 0.852..1.000 | 0.710..1.000 | −7.3 %..−6.1 % |
| 1 A at 455 W | `I=1`, V 228..230 (`B:30`) | 228..230 | **1.978..1.996** (impossible) | cannot reach 455 W (max 345 W) | 0.989..1.000 (max 460 W at 230 V×2 A) | −49.9 %..−49.5 % |
| 1 A at 490 W | `I=1`, V 228..230 | 228..230 | **2.130..2.149** (impossible) | cannot reach 490 W | max 460 W at PF=1 → **cannot reach 490 W** | −53.5 %..−53.1 % |

Key points:

- **The documented "1..2 A at 455..490 W" cannot be a single instant.** A 1 A display
  means 228–230 VA at the observed voltages; producing 455 W from that would require
  PF 1.98, which is impossible. In capture B the current ramps 1 A at 44 Hz
  (`B:30`, t=1797348263.37) → 2 A at 52 Hz (`B:48`, t=1797348288.38); the 455–490 W
  figure matches the **2 A** samples (454–460 VA; at PF≈1 the true current is
  1.98–2.15 A, which still displays as 2 A if rounded to nearest). The 1 A samples
  correspond to the lower ~230 VA step.
- **At 4 A / 985 W the naive PF is >1**, so `V×I` from the displayed bytes cannot be the
  true apparent power. Either the current byte is rounded/truncated (true I ≈ 4.34–4.40 A
  at PF=1, still in the 4 A rounding bin), and/or the voltage byte reads low. The
  voltage range at rest matches the documented 229–234 V, so current quantization is the
  supported explanation. At the top of the nearest-rounding bin (4.5 A), PF would be
  0.964 at 227 V; under truncation (up to 5 A), PF could be as low as 0.868.
- **At rest the true current is ~0.35 A** (`80 W / 230 V = 0.348 A`; 0.342–0.351 A over
  228–234 V at PF=1) — below the 0.5 A rounding threshold and far below 1 A. So 80 W is
  reported as `0 A`.

### 3. Constant power factor test

| Assumed constant PF | 4 A / 985 W predicted | 2 A / 455 W predicted | 2 A / 490 W predicted | Rest / 80 W predicted |
|---:|---:|---:|---:|---:|
| 1.00 | 904.0 W (−8.2 %) | 457.0 W (+0.4 %) | 457.0 W (−6.7 %) | 0 W (−100 %) |
| 0.95 | 858.8 W (−12.8 %) | 434.1 W (−4.6 %) | 434.1 W (−11.4 %) | 0 W (−100 %) |
| 0.90 | 813.6 W (−17.4 %) | 411.3 W (−9.6 %) | 411.3 W (−16.1 %) | 0 W (−100 %) |
| 0.85 | 768.4 W (−22.0 %) | 388.4 W (−14.6 %) | 388.4 W (−20.7 %) | 0 W (−100 %) |
| 0.80 | 723.2 W (−26.6 %) | 365.6 W (−19.6 %) | 365.6 W (−25.4 %) | 0 W (−100 %) |

(Using mean observed V: 226 V at 4 A, 228.5 V at 2 A, 231.5 V at rest.)

No constant PF reconciles the whole range: PF=1.0 still misses 4 A/985 W by −8.2 %
and standby by −100 %; PF<1 only makes the high-load under-read worse. Conversely,
the 0x0A energy counter gives active power **above** the displayed `V×I` on the steady
64 Hz intervals (ratios 1.06–1.14), which is impossible for true apparent power with
PF≤1 unless the displayed current is below the true current. So the dominant error is
**current quantization**, not a varying power factor.

### 4. Active power from the 0x0A energy counter

Every `0x0A` tick increments the BCD energy value; intervals between tick changes are
~120 s. Capture B (heat run):

| Tick | First seen | `E` (kWh) | ΔE (kWh) | Δt (s) | **Average P (W)** | STATUS over the same window |
|---:|---:|---:|---:|---:|---:|---|
| 49039 | 1797348253.23 | 0.550245 | — | — | — | start of heat test |
| 49040 | 1797348373.34 | 0.557718 | 0.007473 | 120 | **224.0** | ramp 0→54 Hz, 0→2 A |
| 49041 | 1797348493.38 | 0.559255 | 0.001537 | 120 | **46.1** (bound 21.5–46.1) | compressor off for the whole window; STATUS `I=0`, 0 VA |
| 49042 | 1797348613.39 | 0.563860 | 0.004605 | 120 | **138.1** | second ramp 0→52 Hz, 0→2 A |
| 49043 | 1797348733.44 | 0.586660 | 0.022800 | 120 | **683.7** | 64 Hz, 3 A (`B:231`) |
| 49044 | 1797348853.43 | 0.616183 | 0.029523 | 120 | **885.8** | 64 Hz, 3→4 A (`B:295`) |
| 49045 | 1797348973.46 | 0.650497 | 0.034314 | 120 | **1029.2** | 64 Hz, 4 A |
| 49046 | 1797349093.47 | 0.688568 | 0.038071 | 120 | **1142.0** | 64 Hz, 4→5 A (`B:389`) |
| 49047 | 1797349213.49 | 0.724164 | 0.035596 | 120 | **1067.7** | 5→4→3 A, then stops; alignment ±60 s (see caveat) |

- Total across capture B: `0.724164 − 0.550245 = 0.173919 kWh` over 960.26 s =
  **652.0 W average**. Integrated displayed `V×I` over the same period is
  `0.150962 kWh` = **566.0 W**, i.e. energy is **+15.2 %** above displayed `V×I`.
- Steady-state comparisons (aligned grid, ±60 s phase): 683.7 W vs 642.3 W (ratio 1.06),
  885.8 W vs 810.2 W (1.09), 1029.2 W vs 903.3 W (1.14), 1142.0 W vs 1075.1 W (1.06).
  These active values sit around the documented 985 W maximum for 4–5 A at 64 Hz, while
  the failing `ΣV×I` sits ~8–12 % lower.
- The last interval has a larger apparent mismatch (energy 1067.7 W vs aligned status
  window 757.8 W) because the AC's internal 2-minute tick boundary is only known to
  within the 60 s poll period and the load collapses inside that window; the energy
  delta corresponds to the preceding high-load part of the window. This does not affect
  the total-energy calculation.
- Capture A (fan-only, compressor `freq=0` and `I=0` for all 93 STATUS frames, e.g.
  `A:4`) has energy `0.550245 kWh` constant across all 7 `0x0A` frames
  (`A:32,77,122,165,208,252,295` over 360.1 s) even though the indoor fan is running and
  changing speeds. This matches `adaasch/AC-hack`'s statement that the counter meters the
  compressor/outdoor unit only and does not advance in fan-only operation. It also means
  the 0x0A counter is not necessarily a total-meter replacement for the indoor fan or
  all standby electronics.
- The ~35–46 W interval with `I=0` demonstrates the value: it reports a sub-amp load
  (~1.5 Wh/tick) that STATUS current rounds to zero; it is in the same order as the
  ~80 W rest figure from the mains meter (the difference could be indoor electronics /
  fan, or alignment/power-factor effects, and cannot be separated from this data).
  **Tick-phase bound:** the AC latches its energy counter at an internal 120 s tick whose
  phase is only known to within the 60 s poll period, so each interval's true window can
  be up to 60 s earlier than the poll that revealed it. For tick 49041 the unit stopped
  its compressor at t+95.1, so the window can contain at most 3.0 s of compressor running
  (0 s in the best case). Residual standby draw is therefore **21.5 W** (compressor at
  985 W for 3.0 s) to **46.1 W** (compressor entirely outside the window) — call it
  **~35 W**, and note that `STATUS` reports exactly `0 VA` for all of it.

### 5. Quantization analysis

- 1 LSB of `payload[41]` = **1 A** = 224–234 VA at the recorded voltages. Half-LSB
  = ±0.5 A = **±112–117 VA** (±112.8 VA at 225.5 V).
- Worst-case quantization error relative to power level (at 225.5 V):
  ±140.9 % at 80 W (unrepresentable: rounds to 0 A, observed −100 %), ±24.8 % at
  455 W, ±23.0 % at 490 W, ±16.5 % at 684 W, ±12.7 % at 886 W, ±11.4 % at 985 W,
  ±9.9 % at 1142 W.
- Active-power bands represented by each displayed current (using the observed V range
  for that current):

| Displayed I | Nearest-rounding band `[I−0.5, I+0.5)` | Truncation band `[I, I+1)` |
|---:|---:|---:|
| 0 A | 0..117 W | 0..234 W |
| 1 A | 114..345 W | 228..460 W |
| 2 A | 340.5..575 W | 454..690 W |
| 3 A | 565..801.5 W | 678..916 W |
| 4 A | 787.5..1021.5 W | 900..1135 W |
| 5 A | 1008..1243 W | 1120..1356 W |

  The documented 80 W fits the 0 A bin, 455–490 W fits the 2 A bin, 985 W fits the 4 A
  bin — under both rounding models for 80 W and 4 A/985 W. The 1 A/455 W pairing fits
  only the truncation bin (and even then only near its upper edge: 455/460), reinforcing
  that it is a different-instant/ramp artifact.
- At low load the error is unbounded relative: any load below 0.5 A (≈117 W at 234 V)
  is displayed as 0 A and any 0.5–1.5 A load (≈114–345 W) as 1 A, so apparent power
  cannot distinguish 0 W from ~115 W or resolve standby.
- The energy counter does not have this LSB problem: its fraction is BCD with 10^-6 kWh
  (= 1 mWh) least-significant unit (p15), though the value only updates once per
  ~120 s tick, so time resolution of derived power is ~2 minutes, not instantaneous.

---

## How to read it (implementation notes)

**Request.** The capture firmware sent the 0x0A diagnostics query as (51-byte reply,
`payload[17..18]` tick counter):

```
BB 00 01 0A 03 02 00 05 B4
```

The AC answers after ~300 ms with the 51-byte frame. Poll it no faster than once per
60 s; the value only changes once per ~120 s tick, so polling faster buys nothing.

**Decode.** Take the 51-byte reply, strip the 5-byte header and the trailing XOR byte,
giving 45 payload bytes. Then:

```c
uint8_t bcd2(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }

// Counter value in units of 1e-6 kWh (= 1 mWh). 550245 -> 0.550245 kWh = 550.245 Wh.
uint32_t frac     = bcd2(p[3]) * 10000 + bcd2(p[16]) * 100 + bcd2(p[15]);
// Whole kWh part; always 0 in the captures (the meter never reached 1 kWh).
uint32_t kwh_int  = bcd2(p[6]) * 10000 + bcd2(p[5]) * 100 + bcd2(p[4]);
uint32_t energy_u = kwh_int * 1000000 + frac;   // 1e-6 kWh units
float energy_kwh  = energy_u * 1e-6f;

// 16-bit tick counter, little-endian, +1 per ~120 s
uint16_t tick = p[17] | (p[18] << 8);
```

**Unit warning.** The counter's least significant unit is **1 mWh (10⁻⁶ kWh)**, not 1 Wh.
`frac = 550245` means **0.550245 kWh**, i.e. 550.245 Wh — dividing the raw counter by
1000 to get "Wh" would be off by 1000×. Derived power is:

```
P[W] = delta_counter * 3.6 / delta_t_seconds
```

(check: 7473 counter units over a 120 s tick → 7473 × 3.6 / 120 = 224.2 W).

Note the digit order: the BCD pairs are `payload[3]`, then `payload[16]`, then
`payload[15]` — the middle and low pairs are **not** adjacent in the packet. The
alternative reading `(p[3], p[15], p[16])` produces a sequence that *decreases*
(554502 → 551877 → 555592) and is therefore ruled out.

**Deriving power.** `Δwh` between two ticks divided by the tick interval gives average
active power over that interval. Because the tick phase is only known to ±60 s, treat
each derived value as a 2-minute average with ±60 s of edge uncertainty, not an
instantaneous reading. For a rolling average, keep the last N tick deltas and average
them — that removes the phase problem entirely at the cost of latency.

**Cross-check against STATUS.** The derived active power should be ≥ the displayed
`V×I`, because `payload[41]` is truncated down. In the captures the ratio was 1.00–1.12.

> **`CHANGELOG.md` line 17 is now known to be wrong.** It states "The periodic 0x09/0x0A
> queries were removed. Their answers carry no usable data." The 0x0A answer carries the
> only active-energy reading the device produces.

---

## What could not be determined from the data

1. **No synchronized power-meter log** exists in `captures/*.jsonl` (only
   `raum_temperatur`). The 80 W / 455–490 W / 985 W values are prose summaries in
   `PROTOCOL.md`; exact per-frame pairing and exact instantaneous PF cannot be
   reconstructed, only the bounds in the table above.
2. **Rounding mode of `payload[41]`** (round-to-nearest vs truncation) is not uniquely
   resolved. The 4 A/985 W and energy-derived 4 A interval are compatible with
   round-to-nearest and PF≈1 (e.g. 885.8 W at V≈226 gives I_true≈3.92–3.99 A); the
   documented "1 A at 455 W" is only compatible with truncation and is more likely a
   different-instant summary. A dedicated ramp with a meter could settle it.
3. **Whether the mains meter measures active W or apparent VA** is assumed from
   `PROTOCOL.md` ("985 W"); no meter model/log is in the repo. If it reported VA, PF
   would be unknown rather than the bounds above.
4. **Exact scope of the 0x0A energy counter.** It did not advance during 360 s of
   fan-only operation in capture A, and advanced 46 W average during one compressor-off
   tick in capture B. Whether that 46 W is outdoor-unit electronics standby, a
   shutdown transient, or the counter's own behavior could not be determined from one
   interval (longer idle captures with a meter would be needed). It is also not
   known whether it meters the indoor unit at all (it did not in fan-only).
5. **Integer kWh BCD bytes `p[4..6]`** were always `0x00` because the total stayed
   below 1 kWh; their ordering/range is taken from `adaasch/AC-hack`, not verified
   locally.
6. **Tick boundary phase:** 0x0A was polled every ~60 s in the captures while the AC
   tick updates every ~120 s, so each energy interval's start/end can be off by up to
   ±60 s relative to STATUS frames. One 0x0A poll is missing around t=1797349033.
   Capture D contains no 0x0A exchanges at all.
7. **Voltage scale** (`payload[40]` in volts) is marked `~` in `PROTOCOL.md` and was not
   cross-checked against a calibrated voltmeter; a systematic voltage-byte offset could
   also contribute to the >1 naive PF. (The rest values 228–234 V match the documented
   229–234 V range.)
8. **`payload[53]`/`payload[54]`** transient (`0x02` for ~45 s during a preset change,
   not tied to load) remains unexplained; it is definitively not a power/energy field.
9. **The component now polls 0x0A** (added in 2.1.0). It sends the capture-verified
   `BB 00 01 0A 03 02 00 05 B4` request every 60 s when the `energy` or `active_power`
   sensor is configured, and the reply is decoded in
   `components/tcl_ac/tcl_ac_energy.h`. adaasch's `05 00 00` request variant remains
   untested on this unit.

---

## Appendix: every STATUS payload byte 0..54 (428 frames)

| idx | ndist | min..max | Distinct values (hex; long sets truncated) |
|---:|---:|---:|---|
| 0 | 1 | 04..04 | `04` (constant in all 428) |
| 1 | 1 | 00..00 | `00` (constant in all 428) |
| 2 | 8 | 00..94 | `00 12 14 32 34 54 55 94` |
| 3 | 10 | 80..D8 | `80 84 88 8F 96 98 A8 B8 C8 D8` |
| 4 | 3 | 00..08 | `00 04 08` |
| 5 | 4 | 00..60 | `00 20 40 60` |
| 6 | 1 | 00..00 | `00` (constant in all 428) |
| 7 | 1 | 00..00 | `00` (constant in all 428) |
| 8 | 1 | 00..00 | `00` (constant in all 428) |
| 9 | 1 | 00..00 | `00` (constant in all 428) |
| 10 | 1 | 00..00 | `00` (constant in all 428) |
| 11 | 1 | 00..00 | `00` (constant in all 428) |
| 12 | 6 | 66..73 | `66 69 6B 6E 70 73` |
| 13 | 4 | 03..2B | `03 0B 23 2B` |
| 14 | 3 | 08..89 | `08 88 89` |
| 15 | 1 | 00..00 | `00` (constant in all 428) |
| 16 | 1 | 00..00 | `00` (constant in all 428) |
| 17 | 1 | 00..00 | `00` (constant in all 428) |
| 18 | 1 | 00..00 | `00` (constant in all 428) |
| 19 | 1 | 00..00 | `00` (constant in all 428) |
| 20 | 1 | 00..00 | `00` (constant in all 428) |
| 21 | 1 | 00..00 | `00` (constant in all 428) |
| 22 | 1 | 00..00 | `00` (constant in all 428) |
| 23 | 1 | 00..00 | `00` (constant in all 428) |
| 24 | 1 | 20..20 | `20` (constant in all 428) |
| 25 | 34 | 5C..B1 | `5C 5F 61 64 66 69 6B 6E 70 73 75 78 7A 7D 7F 82 84 87 89 8C …(+14)` |
| 26 | 1 | FF..FF | `FF` (constant in all 428) |
| 27 | 1 | 42..42 | `42` (constant in all 428) |
| 28 | 2 | 00..80 | `00 80` |
| 29 | 21 | 00..6E | `00 3C 44 4A 4E 50 52 54 55 56 58 5A 5C 60 62 64 66 68 6A 6C 6E` |
| 30 | 2 | 1D..1E | `1D 1E` |
| 31 | 27 | 0B..25 | `0B 0C 0D 0E 0F 10 11 12 13 14 15 16 17 18 19 1A 1B 1C 1D 1E …(+7)` |
| 32 | 81 | 1B..7B | `1B 1D 1F 21 24 25 28 29 2A 2C 2D 2E 2F 30 31 32 33 34 35 36 …(+61)` |
| 33 | 29 | 00..53 | `00 09 0F 10 15 1A 1D 1E 21 25 26 27 28 2A 2C 2D 2E 2F 30 33 …(+9)` |
| 34 | 17 | 00..40 | `00 11 16 19 1D 1E 1F 25 2C 2E 30 32 34 36 3B 3E 40` |
| 35 | 3 | 80..CA | `80 C0 CA` |
| 36 | 1 | 00..00 | `00` (constant in all 428) |
| 37 | 1 | 00..00 | `00` (constant in all 428) |
| 38 | 1 | 00..00 | `00` (constant in all 428) |
| 39 | 1 | 00..00 | `00` (constant in all 428) |
| 40 | 11 | E0..EA | `E0 E1 E2 E3 E4 E5 E6 E7 E8 E9 EA` (224..234) |
| 41 | 6 | 00..05 | `00 01 02 03 04 05` |
| 42 | 1 | 00..00 | `00` (constant in all 428) |
| 43 | 1 | 00..00 | `00` (constant in all 428) |
| 44 | 1 | 54..54 | `54` (constant in all 428) |
| 45 | 1 | 40..40 | `40` (constant in all 428) |
| 46 | 8 | 00..1D | `00 01 02 03 05 0D 15 1D` |
| 47 | 8 | 01..25 | `01 02 03 04 05 15 1D 25` |
| 48 | 1 | 00..00 | `00` (constant in all 428) |
| 49 | 1 | 00..00 | `00` (constant in all 428) |
| 50 | 1 | 7A..7A | `7A` (constant in all 428) |
| 51 | 1 | 00..00 | `00` (constant in all 428) |
| 52 | 1 | 00..00 | `00` (constant in all 428) |
| 53 | 2 | 00..02 | `00 02` |
| 54 | 2 | 00..02 | `00 02` |

---

## References

Local primary sources (read-only; not modified):

- `captures/2026-12-15-A-fan-display-louvers.jsonl` — 93 STATUS, 7 `0x0A`, 7 `0x09` frames.
- `captures/2026-12-15-B-heat-presets.jsonl` — 188 STATUS, 16 `0x0A`, 16 `0x09` frames;
  heating run used for energy/power comparisons.
- `captures/2026-12-15-D-raw-fan-steps-verification.jsonl` — 147 STATUS frames, no `0x0A`.
- `PROTOCOL.md` — STATUS layout, `0x0A` section, meter cross-checks, References.
  (Line numbers have moved since; the section headings are unchanged.)
- `components/tcl_ac/tcl_ac_energy.h` — the 0x0A decoder and the publish tracker,
  added in 2.1.0. It has no ESPHome dependencies and is unit tested against the
  frames above (`tests/test_energy_decode.cpp`).
- `components/tcl_ac/tcl_ac.cpp` — `parse_energy_` publishes the `energy` and
  `active_power` sensors (added in 2.1.0).
- `CHANGELOG.md` — 2.1.0 records the added sensors and corrects the 2.0.0 note that
  the `0x0A` answers carry no usable data.

External sources:

- **I-am-nightingale/tclac** — https://github.com/I-am-nightingale/tclac
  (commit `64651e99ef5f2387be1b631ec62e5da7af05e57a`). Read `README.md`,
  `components/tclac/tclac.cpp`, `components/tclac/tclac.h`,
  `components/tclac/climate.py`. It uses packet offsets `dataRX[7]`, `[8]`, `[9]`,
  `[10]`, `[17]`, `[18]`, `[19]`, `[33]`, `[60]` (mode/temp/fan/swing/room temp/quiet/
  checksum) and does not parse current, voltage, power, energy or power factor.
- **lNikazzzl/tcl_ac_esphome** — https://github.com/lNikazzzl/tcl_ac_esphome
  (commit `e705009c26538555128e6a0eecf84a73c6f3debc`). Read `README.md`,
  `components/tcl_climate/tcl_climate.cpp`, `components/tcl_climate/tcl_climate.h`.
  Its `get_cmd_resp_t` union maps packet bytes through `byte_52` (mode/power/display/
  eco/turbo, temp/fan, swing, mute, louver positions) and computes room temperature
  from packet bytes 17–18; no current/voltage/power/energy/PF field is documented or
  parsed.
- **adaasch/AC-hack** — https://github.com/adaasch/AC-hack
  (commit `1ac84a1964406780b48478d90e71bac0e4adaf2e`). Read `Readme.md` §"0x0A:
  Diagnostics, energy" (lines ~199–229) and `AC_uart_Proto`. Documents the 0x0A BCD
  energy counter, its integer/fraction byte layout, the 16-bit tick counter at
  `[0x11]`/`[0x12]`, and states it meters the compressor/outdoor unit only and does not
  advance in fan-only operation. This is a community reverse-engineering source, not an
  official TCL document; the local captures independently confirm its layout on this
  unit (23/23 `0x0A` frames).
- General web search for TCL AC UART protocol energy-meter fields returned service
  manuals and a mirror of this repo's `PROTOCOL.md` (`Kannix2005/esphome-tcl-ac`);
  `adaasch/AC-hack` was the only independent protocol source found with an energy
  field. No official TCL UART protocol documentation was found.
