# ESPHome TCL AC Component

Custom ESPHome component for controlling TCL air conditioners via UART (Realtek RTL8710C WiFi module protocol).

## Features

✅ **Complete Protocol Implementation** (validated from real UART logs)
- All climate modes: Cool, Heat, Dry, Fan, Auto
- Fan modes: Auto, Quiet, Low, Middle, Medium, High, Focus
- Temperature control: 16°C - 31°C in 1°C steps
- Swing control: Vertical, Horizontal, Both
- Louver selects for the fixed vertical and horizontal positions and for the swing ranges
- Optional auto louver: points the louver max down when heating and max up when cooling
- Presets: ECO, Boost (turbo), Sleep, Comfort
- Health mode, display and beeper control
- Optional sensors: temperatures, compressor frequency, fan speed, current, voltage
- Settings changed with the IR remote are read back from the AC

## Hardware Requirements

- ESP8266 or ESP32 board
- TCL AC unit with Realtek RTL8710C WiFi module
- UART connection to the AC (9600 baud, 8E1)

### UART Connection

```
ESP TX  → AC RX (GPIO13 on RTL8710C)
ESP RX  → AC TX (GPIO14 on RTL8710C)
GND     → GND
```

⚠️ **Note**: The AC operates at 3.3V logic levels. Most ESP boards use 3.3V, but verify before connecting.

## Installation

### Method 1: GitHub External Component (Recommended)

Add to your ESPHome YAML:

```yaml
external_components:
  - source: github://yourusername/esphome-tcl-ac
    components: [ tcl_ac ]
```

### Method 2: Local Component

1. Clone this repository
2. Copy the `components/tcl_ac` folder to your ESPHome config directory
3. Reference it as a local component

## Configuration

### Basic Example

```yaml
# Enable UART for AC communication
uart:
  tx_pin: GPIO1  # TX pin (adjust for your board)
  rx_pin: GPIO3  # RX pin (adjust for your board)
  baud_rate: 9600
  parity: EVEN
  data_bits: 8
  stop_bits: 1

# TCL AC Climate
climate:
  - platform: tcl_ac
    name: "Living Room AC"
    beeper: true          # Beeper on button press (default: true)
    display: false        # Display always on (default: false)
    vertical_direction: "down"      # down, up, center, max_down, max_up, swing
    horizontal_direction: "max_right"  # left, right, center, max_left, max_right, swing
```

### Full Example with All Options

```yaml
# ESPHome Configuration
esphome:
  name: tcl-ac-controller
  platform: ESP8266
  board: d1_mini

# WiFi
wifi:
  ssid: !secret wifi_ssid
  password: !secret wifi_password
  
  # Fallback AP
  ap:
    ssid: "TCL AC Fallback"
    password: "fallback123"

# Enable logging
logger:
  level: DEBUG
  baud_rate: 0  # Disable serial logging (using UART for AC)

# Enable Home Assistant API
api:
  encryption:
    key: !secret api_key

# OTA Updates
ota:
  password: !secret ota_password

# UART for AC communication
uart:
  tx_pin: GPIO1   # D1 on D1 Mini (TX)
  rx_pin: GPIO3   # D2 on D1 Mini (RX)
  baud_rate: 9600
  parity: EVEN
  data_bits: 8
  stop_bits: 1

# External Component
external_components:
  - source: github://yourusername/esphome-tcl-ac
    components: [ tcl_ac ]

# TCL AC Climate
climate:
  - platform: tcl_ac
    name: "TCL Air Conditioner"
    
    # Beeper: Enable/disable button beeps (default: true = ON)
    # 98% of packets in log had beeper ON, so this is the recommended default
    beeper: true
    
    # Display: Keep display ON/OFF (default: false = OFF)
    # 87% of packets in log had display OFF
    # Note: Heating mode often enables display automatically
    display: false
    
    # Vertical direction: Position or swing mode
    # Options: max_up, up, center, down, max_down, swing
    # Default: down (most common in logs - 75%)
    vertical_direction: "down"
    
    # Horizontal direction: Position or swing mode
    # Options: max_left, left, center, right, max_right, swing
    # Default: max_right (most common in logs - 60%)
    horizontal_direction: "max_right"

    # Optional: point the louver max down when heating and max up when cooling
    # auto_louver:
    #   heat_position: max_down   # max_up, up, center, down, max_down (default: max_down)
    #   cool_position: max_up     # max_up, up, center, down, max_down (default: max_up)

    # Optional external room sensor (preferred for current_temperature).
    # If it is unavailable, the AC's own indoor sensor is used.
    # sensor: room_temperature

    # Optional sensors, each takes a normal sensor config
    indoor_temperature:
      name: "Indoor Temperature"
    indoor_coil_temperature:
      name: "Indoor Coil Temperature"
    outdoor_temperature:
      name: "Outdoor Temperature"
    outdoor_coil_temperature:
      name: "Outdoor Coil Temperature"
    discharge_temperature:
      name: "Discharge Temperature"
    compressor_frequency:
      name: "Compressor Frequency"
    fan_speed:
      name: "Fan Speed"
    current:
      name: "Current"
    voltage:
      name: "Voltage"

# Optional: Status LED
status_led:
  pin:
    number: GPIO2
    inverted: true
```

### Auto Louver

The louver can follow the mode: max down when heating, max up when cooling. This
is off by default and enabled with the `auto_louver` key:

```yaml
climate:
  - platform: tcl_ac
    id: my_ac
    name: "Living Room AC"
    auto_louver:
      heat_position: max_down   # max_up, up, center, down, max_down (default: max_down)
      cool_position: max_up     # max_up, up, center, down, max_down (default: max_up)
```

`auto_louver: true` enables the rule with those defaults.

How it behaves:

- The rule runs when the mode changes to heat or cool, not on every packet. A
  position picked by hand therefore survives until the mode changes again.
- It also runs when the mode is changed at the AC with the IR remote.
- The vertical swing is switched off with it, otherwise the louver would keep
  swinging and never rest at the position. The horizontal swing is left alone.
- The position is sent in the same SET packet as the mode, so no extra traffic.
- Modes other than heat and cool (off, dry, fan, auto) leave the louver alone.
- The AC has the last word: the position is read back like every other setting,
  so the entity shows where the louver really is.

### Louver Selects

The ESPHome climate abstraction has no fixed airflow direction. Its swing modes
only say whether the louver sweeps, so the positions get their own `select`
entities:

```yaml
select:
  - platform: tcl_ac
    climate_id: my_ac          # the id of the climate entry
    vertical_position:
      name: "AC Louver Vertical"
    horizontal_position:
      name: "AC Louver Horizontal"
    vertical_swing:
      name: "AC Vertical Swing"
    horizontal_swing:
      name: "AC Horizontal Swing"
```

Every key is optional, so you can expose only the ones you want. The options are:

| Entity | Options |
|--------|---------|
| `vertical_position` | Last, Max Up, Up, Center, Down, Max Down |
| `horizontal_position` | Last, Max Left, Left, Center, Right, Max Right |
| `vertical_swing` | Off, Up/Down, Upper Half, Lower Half |
| `horizontal_swing` | Off, Left/Right, Left Side, Center, Right Side |

The state comes from the AC, so a change with the IR remote shows up in Home
Assistant as well.

The swing of the AC has two parts: the swing mode of the climate entity says
whether the louver sweeps, the `vertical_swing` and `horizontal_swing` selects
say how far it sweeps. To sweep in a range, set the swing mode of the climate
entity and the range in the select.

## Usage in Home Assistant

Once configured, the AC will appear as a Climate entity in Home Assistant with the following controls:

### HVAC Modes
- **Off**: Turn AC off
- **Cool**: Cooling mode (most common - 83% of packets in log)
- **Heat**: Heating mode
- **Dry**: Dehumidification mode
- **Fan Only**: Fan mode without cooling/heating
- **Auto**: Automatic mode (adjusts heating/cooling automatically)

### Fan Modes
- **Auto**: Automatic fan speed
- **Quiet**: The AC's mute flag
- **Low, Middle, Medium, High, Focus**: Five real speeds, slowest to fastest

### Presets
- **None**: Normal operation
- **ECO**: Energy-saving mode (does not change the HVAC mode)
- **Boost**: Turbo mode for rapid cooling/heating
- **Sleep**: Sleep mode
- **Comfort**: Comfort mode

Turbo, eco, sleep, comfort, display, health mode and the louver positions are read back from the AC, so changes made with the IR remote show up in Home Assistant. Only the beeper is write-only.

### Swing Modes
- **Off**: Fixed direction (uses configured position)
- **Vertical**: Vertical swing only
- **Horizontal**: Horizontal swing only
- **Both**: Both directions swing

The swing range (full, upper half, lower half, left side, ...) is a separate
setting of the AC and lives in the louver selects, not in the climate entity.

### Louver Position

The fixed louver positions are select entities, see
[Louver Selects](#louver-selects). `Down`/`Max Down` blow towards the floor,
`Up`/`Max Up` towards the ceiling.

### Temperature
- Range: 16°C - 31°C
- Step: 1°C
- Current temperature comes from the external `sensor:` if configured and available, otherwise from the AC's own indoor sensor (whole °C only)

### Optional Sensors

Set as keys directly under the `climate:` entry, each with a normal sensor config (e.g. `name:`):

| Key | Unit | Notes |
|-----|------|-------|
| `indoor_temperature` | °C | Whole degrees only |
| `indoor_coil_temperature` | °C | |
| `outdoor_temperature` | °C | |
| `outdoor_coil_temperature` | °C | Scaling inferred |
| `discharge_temperature` | °C | Scaling inferred |
| `compressor_frequency` | Hz | |
| `fan_speed` | rpm | Raw value x10, inferred |
| `current` | A | Whole amperes |
| `voltage` | V | |

The scaling of `outdoor_coil_temperature`, `discharge_temperature` and `fan_speed` is inferred and has not been cross-checked against a reference instrument.

### Runtime Control from Lambdas

These methods can be called on the climate object (`id(my_ac)->...`); each call sends a SET packet:
`set_vertical_airflow`, `set_horizontal_airflow`, `set_vertical_swing`, `set_horizontal_swing`, `set_display_state`, `set_beeper_state`, `set_health_mode`, plus the matching `get_...` getters. See [API_SERVICES.md](API_SERVICES.md) and `examples/advanced.yaml`.

### Communication

Requests to the AC are sent strictly one at a time, because the AC drops a command that arrives while it is still answering a poll. A SET is retried up to twice, and several changes made in quick succession are merged into one SET.

## Protocol Details

This component is based on extensive UART log analysis from a real TCL AC unit:

- **Protocol**: Binary packet-based (XOR checksum)
- **Packet Structure**: 38 bytes for SET commands, 31 bytes for POLL, 61 bytes for AC status
- **Header**: 0xBB
- **Details**: see [PROTOCOL.md](PROTOCOL.md)

## Troubleshooting

### AC doesn't respond

1. Verify UART connection (TX/RX not swapped)
2. Check baud rate is 9600 with EVEN parity
3. Ensure ESP and AC share common ground
4. Check ESPHome logs for UART errors

### Incorrect temperature readings

- The AC reports the indoor temperature in whole °C only. Use an external `sensor:` for finer resolution.
- If readings seem off, see PROTOCOL.md for the decoding.

### Checksum errors in logs

- Should not occur with this implementation (100% validated)
- If you see checksum errors, check for electrical noise on UART lines

## Development

This component was developed through:
1. UART log capture from real TCL AC (48,861 lines, 53 SET packets)
2. Byte-by-byte protocol analysis
3. Statistical validation of all flag positions
4. C implementation with comprehensive test suite
5. ESPHome component integration

### Repository Structure

```
esphome-tcl-ac/
├── components/
│   └── tcl_ac/
│       ├── __init__.py       # Component setup and configuration
│       ├── climate.py        # Climate platform integration
│       ├── select.py         # Select platform for the louvers
│       ├── tcl_ac.h          # C++ header with protocol constants
│       └── tcl_ac.cpp        # C++ implementation
├── captures/                 # JSON-lines UART captures (2026-12-15)
├── tools/
│   ├── capture.py            # Capture UART traffic via the ESPHome API
│   └── timeline.py           # Print a timeline from a capture
├── examples/
│   ├── basic.yaml            # Basic configuration example
│   ├── advanced.yaml         # Advanced with all options
│   └── debug.yaml            # Verbose logging and UART debug
├── README.md                 # This file
└── LICENSE
```

## Contributing

Contributions are welcome! Please:
1. Test changes with real hardware
2. Validate against UART logs
3. Update documentation
4. Follow ESPHome coding standards

## Analysis Tools

`tools/capture.py` and `tools/timeline.py` need `aioesphomeapi`. `capture.py` reads the device's API key from a local ESPHome YAML and connects to the device IP, both passed as arguments (`capture.py <device.yaml> <ip> <seconds> [outfile]`). Adapt paths and IP to your setup. The captures in `captures/` were recorded on 2026-12-15.

## Limitations

- **Generator Mode**: Not found in any captured packets (position unknown)
- **Indoor temperature**: Whole °C only
- **Beeper**: Write-only, the AC does not report it
- **Inferred scaling**: `outdoor_coil_temperature`, `discharge_temperature` and `fan_speed`

## License

MIT License - See LICENSE file for details

## Credits

Developed by analyzing real TCL AC UART communication.
Based on validated protocol reverse engineering from 53 SET packets.

Special thanks to:
- ESPHome community for the framework
- I-am-nightingale/tclac repository for initial reference (note: different protocol variant)

## Support

For issues, questions, or contributions:
- GitHub Issues: [yourusername/esphome-tcl-ac/issues]
- ESPHome Discord: Share in #custom-components

---

**Last Updated**: December 2026
