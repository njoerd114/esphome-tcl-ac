# Changelog

All notable changes to the ESPHome TCL AC component will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [2.0.0] - 2026-12-15

Rewrite of the component. Breaking: several C++ methods were removed.

### Breaking
- Removed `set_eco_mode`, `set_turbo_mode`, `set_quiet_mode`, `get_eco_mode`, `get_turbo_mode`, `get_quiet_mode`, `set_force_mode`, `set_vertical_swing_direction` and `set_horizontal_swing_direction`. Use the climate presets (`eco`, `boost`, `sleep`, `comfort`) and the `quiet` fan mode, and `set_vertical_swing` / `set_horizontal_swing` for swing zones.
- ECO no longer forces AUTO mode.
- Target temperature range is 16-31 °C (was 16-32 °C).
- Fan modes are now auto, quiet, low, middle, medium, high, focus (five real speeds). Quiet is the AC's mute flag, no longer a preset.
- The periodic 0x09/0x0A queries were removed. Their answers carry no usable data.

### Added
- Presets: none, eco, boost (turbo), sleep, comfort.
- Turbo, eco, sleep, comfort, display, health mode and louver positions are read back from the AC, so changes made with the IR remote show up. Only the beeper stays write-only.
- Optional sensors under the climate entry: `indoor_temperature` (whole °C), `indoor_coil_temperature`, `outdoor_temperature`, `outdoor_coil_temperature`, `discharge_temperature`, `compressor_frequency`, `fan_speed`, `current` (whole A), `voltage`. The scaling of `outdoor_coil_temperature`, `discharge_temperature` and `fan_speed` is inferred and not cross-checked against a reference instrument.
- `send_raw_hex(std::string)` for protocol analysis, with an optional `send_raw` API action.
- `captures/` (UART captures from 2026-12-15) and `tools/capture.py`, `tools/timeline.py`.
- Template switches and selects can reflect the real state through `lambda:` (see `examples/advanced.yaml`).

### Changed
- Requests to the AC are sent strictly one at a time, because the AC drops a command sent while it is still answering a poll.
- A SET is retried up to twice. Several changes made in quick succession are merged into one SET.
- The external `sensor:` is still preferred for the current temperature. If it is unavailable, the AC's own indoor sensor is used.
- Documentation and examples updated to match.

### Fixed
- Turbo was read as "AC off", and the next command switched the unit off.
- Quiet was read back as fan LOW and stuck.
- Comfort and quiet were mixed up.
- Commands were occasionally lost when they collided with a poll.
- Room temperature decoding was wrong. The value formerly taken from CMD 0x0A was a counter.

---

## [1.0.0] - 2025-10-16

### Added
- Initial release of TCL AC ESPHome component
- Complete climate integration with Home Assistant
- Support for all climate modes (Cool, Heat, Dry, Fan, Auto, Off)
- Fan speed control (Auto, Low, Medium, High)
- Preset modes (ECO, Turbo/Boost, Quiet/Comfort, Sleep)
- Swing control (Vertical, Horizontal, Both)
- Beeper and Display control
- Validated protocol implementation from 53 real UART packets
- Comprehensive documentation (README, INSTALLATION, PROTOCOL)
- Example configurations (basic and advanced)
- XOR checksum validation (100% success rate)
- Temperature control (16-32°C range)

### Validated
- ✅ All 5 HVAC modes (Cool, Heat, Dry, Fan, Auto)
- ✅ ECO mode (Byte 7 bit 7) - 1x observed
- ✅ Display ON/OFF (Byte 7 bit 6) - 7x observed
- ✅ Beeper ON/OFF (Byte 7 bit 5) - 52/53 observed (98% default ON)
- ✅ Fan speeds 0-7 (Byte 8 bits 0-2) - 44x Low observed
- ✅ Quiet mode (Byte 8 bit 7) - 1x observed
- ✅ Turbo mode (Byte 8 bit 6) - 3x observed
- ✅ Health mode position (Byte 8 bit 5) - not observed but position identified
- ✅ Sleep modes 0/1/2 (Byte 19) - 48x/1x/2x observed
- ✅ Vertical direction (Byte 32) - 40x default observed
- ✅ Horizontal direction (Byte 33) - 32x default observed
- ✅ Temperature encoding (Byte 31, formula: raw-12=°C)
- ✅ XOR checksum algorithm (100% validation)

### Not Found
- ❌ Generator Mode - position unknown (not in any of 53 packets)

### Known Limitations
- Room temperature reading may not always be available
- Current temperature formula (raw-7) needs more validation
- Byte 10 bits 0-2 purpose unknown (not fan speed on this model)
- Protocol differs from other TCL models (e.g., I-am-nightingale/tclac)

### Documentation
- README.md with full feature list and usage examples
- INSTALLATION.md with step-by-step setup guide
- PROTOCOL.md with complete protocol documentation
- Example YAML files (basic and advanced)
- GitHub Actions workflow for automated testing

### Technical Details
- Protocol: UART 9600 baud, 8E1 (Even parity)
- Packet size: 38 bytes (SET command)
- Checksum: XOR algorithm
- Platform: ESP8266 / ESP32
- ESPHome: Compatible with latest version

### Credits
- Based on reverse engineering of real TCL AC UART logs
- Validated against 48,861 log lines with 53 SET packets
- Reference comparison with I-am-nightingale/tclac repository

---

## [Unreleased]

### Added
- `auto_louver` on the climate entry: points the vertical louver max down when heating and max up when cooling. The rule runs when the mode changes to heat or cool, also when the mode is changed at the AC with the IR remote, and it switches the vertical swing off so the louver rests at the position. The positions are configurable (`heat_position`, `cool_position`).
- Select platform for the louvers (`select: - platform: tcl_ac`): `vertical_position`, `horizontal_position`, `vertical_swing` and `horizontal_swing`. The state comes from the AC, so a change with the IR remote shows up in Home Assistant. The ESPHome climate abstraction has no fixed airflow direction, its swing modes only say whether the louver sweeps.

### Changed
- `examples/advanced.yaml` uses the new select platform instead of template selects. The template selects still work.

### Planned Features
- Timer control (if position can be identified)
- Generator mode (if found through additional hardware testing)
- Additional AC models support (community contributions)
- Energy usage estimation

### To Investigate
- Byte 9 meaning (hypothesis: room temperature with raw-64=°C)
- Byte 10 bits 0-2 purpose
- Current temperature formula improvement
- Comfort mode flag (Byte 8 bit 4) - identified but never observed

---

## Version History

- **v2.0.0** (2026-12-15): Rewrite, state read-back, optional sensors, serialized requests
- **v1.0.0** (2025-10-16): Initial production-ready release with 95% parameter validation
