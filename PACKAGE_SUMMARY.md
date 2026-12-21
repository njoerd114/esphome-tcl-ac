# Package Summary

Overview of what the repository contains and what the component supports.

## Structure

```
esphome-tcl-ac/
├── components/
│   └── tcl_ac/
│       ├── __init__.py            # Namespace and config keys
│       ├── climate.py             # Climate platform and optional sensors
│       ├── select.py              # Select platform for the louvers
│       ├── tcl_ac.h               # C++ header with protocol constants
│       └── tcl_ac.cpp             # C++ implementation
├── captures/                      # JSON-lines UART captures (2026-12-15)
├── tools/
│   ├── capture.py                 # Capture UART traffic via the ESPHome API
│   └── timeline.py                # Timeline from a capture
├── examples/
│   ├── basic.yaml                 # Minimal configuration
│   ├── advanced.yaml              # Sensors, switches and selects reflecting the AC state
│   └── debug.yaml                 # Verbose logging, UART debug, send_raw action
├── API_SERVICES.md                # Runtime control from lambdas, send_raw
├── CHANGELOG.md
├── INSTALLATION.md
├── PROTOCOL.md                    # Protocol documentation
├── QUICKSTART.md
├── README.md
├── TROUBLESHOOTING.md
└── LICENSE
```

## Climate Entity

- HVAC modes: Off, Cool, Heat, Dry, Fan Only, Auto
- Fan modes: Auto, Quiet, Low, Middle, Medium, High, Focus (five real speeds, slowest to fastest: Low, Middle, Medium, High, Focus; Quiet is the AC's mute flag)
- Presets: None, ECO, Boost (turbo), Sleep, Comfort (ECO does not force Auto mode)
- Swing: Off, Vertical, Horizontal, Both
- Target temperature: 16-31°C in 1°C steps
- Current temperature: external `sensor:` if configured and available, otherwise the AC's own indoor sensor (whole °C)

## Additional Control

Through methods on the component (see API_SERVICES.md): vertical and horizontal louver position, vertical and horizontal swing zones, display, health mode, beeper.

The louvers also have a select platform of their own, because the ESPHome climate abstraction has no fixed airflow direction: `vertical_position`, `horizontal_position`, `vertical_swing` and `horizontal_swing` (see README.md).

Turbo, eco, sleep, comfort, display, health mode and louver positions are read back from the AC, so changes made with the IR remote show up. Only the beeper is write-only.

## Auto Louver

Optional `auto_louver` on the climate entry: points the vertical louver max down when heating and max up when cooling. The rule runs when the mode changes to heat or cool, also when the mode is changed at the AC with the IR remote, and it switches the vertical swing off so the louver rests at the position.

## Optional Sensors

`indoor_temperature`, `indoor_coil_temperature`, `outdoor_temperature`, `outdoor_coil_temperature`, `discharge_temperature`, `compressor_frequency`, `fan_speed`, `current`, `voltage`. The scaling of `outdoor_coil_temperature`, `discharge_temperature` and `fan_speed` is inferred and not cross-checked against a reference instrument.

## Communication

- UART 9600 baud, 8E1, XOR checksum
- 38-byte SET packets, 31-byte POLL packets, 61-byte status packets (see PROTOCOL.md)
- Poll every 5 s
- Requests are sent strictly one at a time, a SET is retried up to twice, quick successive changes are merged into one SET

## Documentation

| File | Content |
|------|---------|
| README.md | Features, configuration, usage in Home Assistant |
| QUICKSTART.md | Minimal setup |
| INSTALLATION.md | Step-by-step setup and testing |
| TROUBLESHOOTING.md | Build and connection problems |
| API_SERVICES.md | Runtime methods, template switches/selects, send_raw |
| PROTOCOL.md | Packet layouts |
| CHANGELOG.md | Version history |

## Examples

- `basic.yaml`: minimal setup with display, health and beeper switches
- `advanced.yaml`: optional sensors, state-reflecting switches and selects, commented automations
- `debug.yaml`: verbose logging, UART debug and the `send_raw` API action
