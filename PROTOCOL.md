# TCL AC UART Protocol

UART protocol between the WiFi module (Realtek RTL8710C in the original unit) and the
main board of a TCL split air conditioner.

Sources:

- **2025 capture**: 1,757 packets sniffed between the original WiFi module and the AC.
  The framing, the SET layout, the poll packet and the time sync come from it.
- **2026-12-15 test series**: scripted commands sent through this component while
  recording both UART directions, an external DHT22 next to the unit, two weather
  stations and a mains power meter. The STATUS layout below comes from it. The raw
  recordings are in `captures/`.

Every field is marked with how it was established:

| Mark | Meaning |
|------|---------|
| ✔ | Switched on purpose and seen to change, or cross-checked against another instrument |
| ~ | Plausible from the data, scale or meaning not cross-checked |
| ? | Observed, meaning unknown |

## Serial settings

9600 baud, 8 data bits, **even parity**, 1 stop bit (8E1).

## Framing

```
[0]      0xBB
[1][2]   direction: 00 01 = module → AC, 01 00 = AC → module
[3]      command
[4]      payload length N
[5..]    payload (N bytes)
[5+N]    XOR of all preceding bytes
```

"packet[n]" below counts from the 0xBB header, "payload[n]" from packet[5].

## Timing ✔

The AC handles one request at a time and answers about 300 ms after the request.
**A request sent before that answer arrives is dropped without any reply.** A SET that
went out 130 ms after a poll was lost this way in the test series. A client therefore
has to wait for the answer (or a timeout) before sending the next packet.

## Commands

| Cmd | Module → AC | AC → module |
|------|-------------|-------------|
| 0x03 | SET, 38 bytes | STATUS, 61 bytes |
| 0x04 | POLL, 31 bytes | STATUS, 61 bytes |
| 0x05 | 38 bytes, seen 16× in the 2025 capture, layout not analysed | 17 bytes ? |
| 0x09 | `BB 00 01 09 02 04 00 B5` | 51 bytes, constant |
| 0x0A | `BB 00 01 0A 03 02 00 05 B4` | 51 bytes, energy counter + tick counter |
| 0x0B | time sync, 22 bytes (2025 capture) | 8 bytes |

Polling with 0x04 alone is enough to read the complete state.

## POLL (module → AC, 31 bytes) ✔

Identical in all captures:

```
BB 00 01 04 19 00 00 00 08 0F 00 00 00 06 00 00
00 00 00 00 1F 1F 1F 1F 1F 1F 1F 1F 1F 1F A6
```

## SET (module → AC, 38 bytes)

```
packet  default  meaning
[3]     0x03     command
[4]     0x20     payload length 32
[5]     0x03     constant
[6]     0x01     constant
[7]              power / display / beeper / eco
[8]              mode + quiet / turbo / health / comfort
[9]              target temperature: 111 - °C (16..31 °C)
[10]             fan speed (bits 0-2) + vertical swing enable (0x38)
[11]             horizontal swing enable (0x08)
[13]    0x01     constant, the AC ignores the packet without it
[14]             0x20 sets a half-degree flag in other TCL firmware; no visible
                 effect on this unit (status unchanged)
[19]             sleep: 0x01
[29]    0x20     constant
[32]             vertical louver
[33]             horizontal louver
[37]             checksum
```

All other bytes are 0.

### packet[7] ✔

| Bit | Meaning |
|------|---------|
| 0x80 | eco |
| 0x40 | display on |
| 0x20 | beeper (the AC beeps on this packet) |
| 0x04 | power on; cleared = off |

### packet[8] ✔

| Bits | Meaning |
|------|---------|
| 0x80 | quiet (mute) |
| 0x40 | turbo |
| 0x20 | health |
| 0x10 | comfort |
| 0x0F | mode: 1 heat, 2 dry, 3 cool, 7 fan only, 8 auto |

Eco works in heat mode; it does not need auto mode.

### packet[10] bits 0-2: fan speed ✔

All eight values were sent in fan-only mode. There are five real speeds:

| SET value | STATUS step | Fan speed value (payload[29]) | Name |
|-----------|-------------|-------------------------------|------|
| 0 | 0 | follows the AC | auto |
| 1 | 1 | 80 | low |
| 6 | 4 | 86 | middle |
| 3 | 2 | 92 | medium |
| 7 | 5 | 98 | high |
| 5 | 3 | 108 | focus |
| 2, 4 | 1 | 80 | same as low |

### packet[32] / packet[33]: louvers ✔

```
packet[32]  bits 3-4: vertical swing range   0 off, 1 full, 2 upper half, 3 lower half
            bits 0-2: fixed position         0 last, 1 max up, 2 up, 3 centre, 4 down, 5 max down
packet[33]  bits 3-5: horizontal swing range 0 off, 1 full, 2 left, 3 centre, 4 right
            bits 0-2: fixed position         0 last, 1 max left, 2 left, 3 centre, 4 right, 5 max right
```

The swing enable bits in packet[10] / packet[11] switch the swinging itself on.

The two are separate: the enable bit says whether the louver sweeps, the range
bits say how far it sweeps. Both round-trip exactly in the captures of
2026-12-15, and the enable state comes back in payload[5] (0x40 vertical, 0x20
horizontal). A louver that rests at a fixed position needs the range bits at 0.

### Example

Heat, 24 °C, fan auto, louvers max down / max right, beeper off:

```
BB 00 01 03 20 03 01 04 01 57 00 00 00 01 00 00
00 00 00 00 00 00 00 00 00 00 00 00 00 20 00 00
05 05 00 00 00 E8
```

## STATUS (AC → module, 61 bytes)

Answer to both SET and POLL. The layout is **not** the SET layout.

| payload | Mark | Meaning |
|---------|------|---------|
| [0] [1] | | 0x04 0x00 |
| [2] | ✔ | power, mode, display, eco, turbo (see below) |
| [3] | ✔ | bits 0-3: target temperature - 16; bits 4-6: fan step (table above); bit 7 always 1 |
| [4] | ✔ | 0x04 comfort, 0x08 health |
| [5] | ✔ | 0x20 horizontal swing on, 0x40 vertical swing on |
| [12] | ✔ | room temperature, see below |
| [13] | ✔ / ? | bit 3: half step of the room temperature; bit 5 toggles (?); bits 0-1 always 1 |
| [14] | ✔ / ? | bit 0 sleep; bit 3 always 1; bit 7 set once heating was requested, stays set after power off (?) |
| [24] | ? | 0x20 |
| [25] | ~ | indoor coil temperature: value × 0.4 - 20 °C |
| [26] [27] | ? | 0xFF 0x42 |
| [28] | ✔ | 0x80 quiet |
| [29] | ~ | indoor fan speed; 0 when stopped, 60..110 running (probably rpm / 10). A **continuous actual speed**, not the commanded step — see below |
| [30] | ✔ | outdoor temperature: value - 20 °C |
| [31] | ~ | outdoor coil temperature: value - 20 °C |
| [32] | ~ | compressor discharge temperature: value - 20 °C |
| [33] | ~ | requested compressor frequency in Hz |
| [34] | ~ | actual compressor frequency in Hz |
| [35] | ~ | 0x80 off, 0xC0 on, 0xCA on with compressor running |
| [40] | ~ | mains voltage in V |
| [41] | ✔ | current draw in whole A |
| [44] [45] | ? | 0x54 0x40 |
| [46] | ✔ | vertical louver, same coding as SET packet[32] |
| [47] | ✔ | horizontal louver, same coding as SET packet[33] |
| [50] | ? | 0x7A |
| [53] [54] | ? | 0x02 seen for a few seconds after a compressor frequency change |

Bytes not listed were 0 in all recordings.

### payload[2] ✔

| Bit | Meaning |
|------|---------|
| 0x80 | turbo |
| 0x40 | eco |
| 0x20 | display on |
| 0x10 | power on |
| 0x0F | mode: 1 cool, 2 fan only, 3 dry, 4 heat, 5 auto |

After a SET with power off the whole byte is 0x00. Earlier revisions of this document
called bit 7 a "standby" flag and bit 5 "part of the ON pattern"; both were wrong. With
turbo active the byte reads 0x94 in heat mode, which the old interpretation took for
"off".

Observed: 0x00 off, 0x12 fan only, 0x14 heat, 0x34 heat + display, 0x54 heat + eco,
0x94 heat + turbo, 0x55 auto + eco.

### Indoor fan speed ✔ (scale ~)

`payload[29]` is the **actual** fan speed, not the commanded step. Within a single
commanded fan step it takes many values, because the AC varies the speed itself — in
auto fan mode it moves continuously:

| commanded fan step (payload[3] bits 4-6) | payload[29] values observed |
|---|---|
| 0 (auto) | 0, 60, 68, 74, 78, 80, 82, 84, 88, 90, 92, 96, 98, 100, 102, 104, 106, 108, 110 |
| 1 | 0, 60, 80, 85, 90, 92, 98, 100 |
| 2 | 80, 86, 92 |
| 3 | 80, 98, 108 |
| 4 | 80, 86, 108 |
| 5 | 86, 92, 98 |

**0 means the fan is stopped**, not that the speed is below the curve: 122 of the 428
recorded frames report 0, and 51 of those are with the unit powered on — defrost and
anti-cold-draft pauses where the compressor keeps running while the indoor fan stops.
The airflow is therefore zero in those frames, not the lowest value of a curve.

So the AC also picks a different speed in different modes for the same user setting.
That makes a single calibration curve (reported speed → volumetric flow) enough to
derive the airflow in every mode, including auto, where a table per mode and per step
would have no value to give. See README.md → "COP".

The scale itself (rpm / 10) is inferred, not cross-checked. The curve is keyed on the
numbers the `fan_speed` sensor publishes, so the airflow does not depend on the scale
being right.

### Room temperature ✔

```
celsius = (payload[12] * 2 + bit 3 of payload[13]) / 5 - 20
```

Observed raw values and the external sensor at the moment each value first appeared:

| payload[12] | payload[13] bit 3 | Decoded | DHT22 next to the unit |
|-------------|-------------------|---------|------------------------|
| 0x64 | 0 | 20 °C | 20.4 °C |
| 0x66 | 1 | 21 °C | 21.5 °C |
| 0x69 | 0 | 22 °C | 21.9 °C |
| 0x6B | 1 | 23 °C | 23.3 °C |
| 0x6E | 0 | 24 °C | 24.3 °C |
| 0x70 | 1 | 25 °C | not recorded |
| 0x73 | 0 | 26 °C | not recorded |

The unit only ever reports whole degrees, and the value lags behind a free-standing
sensor. It is valid in every state, on or off.

Earlier revisions decoded payload[12..13] as a 16-bit value with
`(raw / 374 - 32) / 1.8`. That lands within 0.25 °C of the table above but treats flag
bits of payload[13] as part of the number.

### Other measurements

- **Outdoor temperature ✔**: 9..10 °C decoded while two weather stations showed 8.4 and
  8.8 °C.
- **Current ✔**: 4 A decoded at 985 W on an external power meter, 1..2 A at 455..490 W.
  The byte is whole amperes with no fractional neighbour, and the values sit below the
  true current, so it appears to be truncated rather than rounded. `V × I` therefore
  under-reads: 900–908 VA against 985 W at 4 A, and 0 VA at the ~80 W rest draw.
  The `0x0A` energy counter is the better source; see below.
- **Indoor coil ~**: equals the room temperature in fan-only mode (20..21 °C), rises to
  about 51 °C while heating.
- **Outdoor coil ~**: equals the outdoor temperature at rest, drops to about -9 °C while
  heating.
- **Discharge ~**: near outdoor temperature at rest, up to about 100 °C at 64 Hz.
- **Compressor frequency ~**: 0 → 44 → 52 → 64 Hz while the power meter rose from 80 W to
  985 W; back to 0 on stop.
- **Voltage ~**: 229..234 V at rest, 224..227 V under load.

## Answer to 0x0A

```
BB 01 00 0A 2D 04 00 0C 55 00 .. 00 45 02 8B BF 00 .. 00 cs
                                     ^^ payload[15]
```

51 bytes: 5 header + 45 payload + checksum. The reply carries a **cumulative energy
counter** and a tick counter. The earlier revision of this document read `payload[16..17]`
as "a 16-bit counter that increases by one every two minutes whether the unit is on or
off" and called everything else constant. Both claims are wrong.

The request is sent by the module as:

```
BB 00 01 0A 03 02 00 05 B4
```

### Energy reply byte map

| payload | Mark | Meaning |
|---------|------|---------|
| [0] | ✔ | 0x04 |
| [1] | ✔ | 0x00 |
| [2] | ✔ | 0x0C, counters present |
| [3] | ✔ | energy fraction, most significant BCD pair |
| [4] [5] [6] | ~ | energy, whole kWh, BCD pairs (low, middle, high). Always 0x00 in the recordings, so the rollover at 1 kWh is untested |
| [7]–[14] | | 0x00 in all recordings |
| [15] | ✔ | energy fraction, least significant BCD pair |
| [16] | ✔ | energy fraction, middle BCD pair |
| [17] [18] | ✔ | tick counter, 16 bit little endian, +1 every 120 s |
| [19]–[44] | | 0x00 in all recordings |

The six BCD digits are **not adjacent in the packet**: they are `payload[3]`,
`payload[16]`, `payload[15]`, most significant pair first. The counter's unit is
10⁻⁶ kWh (1 mWh), so `550245` means 0.550245 kWh.

```
counter = bcd(p[6])*10000 + bcd(p[5])*100 + bcd(p[4])      // whole kWh
        + bcd(p[3])*10000 + bcd(p[16])*100 + bcd(p[15])    // fraction
tick    = p[17] | (p[18] << 8)
bcd(v)  = (v >> 4) * 10 + (v & 0x0F)
```

The alternative reading `(p[3], p[15], p[16])` produces a decreasing sequence over the
recorded frames and is ruled out.

### What the counter measures ✔

It counts the **electrical input of the outdoor/compressor unit**, not heat and not the
whole appliance:

- The counter did not advance at all over 360 s of fan-only operation, while the indoor
  fan was demonstrably running (`payload[29]` up to 98). The indoor unit is not metered.
- While heating it rises with the compressor load: 224 W, 46 W, 684 W, 886 W, 1029 W and
  1142 W for successive 120 s ticks, against a mains meter reading of 985 W at 64 Hz.
  A heat pump would deliver three to four times its electrical input as heat, so the
  counter is not a thermal measurement.
- During a compressor-off interval it still advanced by 1.537 Wh over 120 s, about 35 to
  46 W of outdoor-unit standby draw that `payload[41]` reports as 0 A.

The difference against the external meter is consistent with `payload[41]` being
truncated down rather than rounded.

### Derived power

Because the tick counter advances every 120 s, the interval length is exact:

```
P[W] = Δcounter * 3.6 / (Δtick * 120)
```

The value is exact; only the wall-clock window it covers is uncertain, by up to one
poll interval. See [POWER_ANALYSIS.md](POWER_ANALYSIS.md) for the full analysis.

## Answer to 0x09

51 bytes, identical in every recording:

```
BB 01 00 09 2D 04 00 00 00 00 00 00 00 FF 00 00 00 00 00 FF FF 00 00 00 00 00 00 F0 FF 00 .. 00 6A
```

## Time sync 0x0B (2025 capture, not retested)

```
BB 00 01 0B 10 05 00 E9 07 0A 10 09 2C 34 00 00 00 00 00 00 00 41
               year LE ^^ ^^ mo da ho mi se
```

= 2025-10-16 09:44:52. The AC acknowledges with 8 bytes.

## Checksum

XOR of all bytes before the checksum byte.

```c
uint8_t cs = 0;
for (size_t i = 0; i < len - 1; i++) cs ^= data[i];
```

## Open points

- Command 0x05 in both directions.
- payload[13] bit 5, payload[14] bit 7, payload[53..54].
- Scale of the coil, discharge and fan speed values against a reference instrument.
- Cool and dry mode were not re-run in December 2026 (winter); their mode numbers come
  from earlier live use.

## References

- https://github.com/I-am-nightingale/tclac
- https://github.com/lNikazzzl/tcl_ac_esphome (same STATUS bit layout for payload[2..5], [28], [46], [47])
