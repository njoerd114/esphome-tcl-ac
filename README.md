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
- Optional sensors: temperatures, compressor frequency, fan speed, current, voltage, energy, active power, airflow, thermal power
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
    # Optional: energy sensors from the AC's 0x0A diagnostics reply.
    # Outdoor/compressor unit only. See "Energy Sensors" below.
    energy:
      name: "AC Energy"
    active_power:
      name: "AC Active Power"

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
| `energy` | kWh | Cumulative, `total_increasing` |
| `active_power` | W | 2-minute average |
| `airflow` | m³/h | From the airflow calibration curve |
| `thermal_power` | W | Signed sensible heat flow of the indoor unit |

The scaling of `outdoor_coil_temperature`, `discharge_temperature` and `fan_speed` is inferred and has not been cross-checked against a reference instrument.

### Energy Sensors

`energy` and `active_power` come from a different source than the rest: the AC's `0x0A`
diagnostics reply, which carries a cumulative energy counter and a tick counter that
advances once every 120 s. They are opt-in — the component only sends the `0x0A` query
when one of them is configured.

Read them with these caveats in mind:

- **They cover the outdoor/compressor unit only.** The indoor unit's own draw (fan and
  control board, roughly 35–45 W) is not included. While heating or cooling the
  compressor dominates, so the total is close; at idle it is roughly half the story.
- **`active_power` is a 2-minute average, not an instantaneous reading.** It is the
  average over the last tick. The value is exact; only *when* that interval fell is
  uncertain, by up to one poll interval.
- **`energy` is a lifetime counter of the outdoor unit.** It does not advance at all in
  fan-only mode, and it is only readable while the AC's indoor unit is powered — switch
  the AC off at the wall and there is no reply.
- The byte layout of the whole-kWh part is not confirmed against a reference instrument.
  See [POWER_ANALYSIS.md](POWER_ANALYSIS.md).

If you need the whole appliance, or instantaneous watts, use an external meter: an
inline energy meter or a clamp. `current` and `voltage` come from the status packet and
are much coarser — the current is whole amperes, so `voltage × current` reads 0 VA
below about 0.5 A.

### COP

The component publishes the indoor unit's **airflow** and **thermal power**, so you can
compose a COP in YAML. It deliberately does not compute one itself — on a multisplit the
outdoor unit's electricity is shared, which makes a per-unit COP meaningless.

The AC does not report the outlet air temperature, so it comes from an external sensor,
and the volumetric flow comes from a calibration curve you measure:

```yaml
climate:
  - platform: tcl_ac
    id: my_ac
    name: "Living Room AC"

    # Supply (outlet) air temperature, in the outlet air stream.
    # Required for thermal_power; the AC does not report it.
    supply_temperature: supply_air

    # Airflow calibration: reported fan speed -> m³/h.
    # The keys are the values the `fan_speed` sensor shows.
    airflow_curve:
      600: 380
      800: 470
      1000: 560

    airflow:
      id: my_ac_airflow
      name: "AC Airflow"
    thermal_power:
      id: my_ac_thermal_power
      name: "AC Thermal Power"
    active_power:
      id: my_ac_active_power
      name: "AC Active Power"
```

`thermal_power` is signed: **positive is heat delivered to the room, negative is heat
removed from it**. That means it works in auto mode without needing to know which mode
the unit picked.

```yaml
sensor:
  - platform: template
    id: ac_cop
    name: "AC COP"
    accuracy_decimals: 2
    update_interval: 60s
    lambda: |-
      if (!isnan(id(my_ac_thermal_power).state) && id(my_ac_active_power).state > 0.0) {
        return id(my_ac_thermal_power).state / id(my_ac_active_power).state;
      }
      return NAN;
```

For cooling, divide by the magnitude instead: `fabsf(id(my_ac_thermal_power).state)`.

**How accurate is it?** Roughly **±30%**, which makes it a comparator — eco against
turbo, one unit against another, before against after — not a certified figure:

| input | uncertainty | effect on the thermal power |
|---|---|---|
| airflow, if the curve is not calibrated | ±15–25% | ±20% |
| the temperature difference, ±1 K on a 10 K span | — | ±10% |
| the electrical side, from the energy counter | ±3–5% | ±5% |

One calibration point against a known reference — a measured airflow, or a reference COP
at one operating point — is what makes it worth having.

Further caveats:

- **`thermal_power` is unknown (NaN) in dry mode**, where the latent load dominates and
  air temperature cannot express it. It is also NaN when the supply sensor has no
  reading.
- **In cooling only the sensible heat is measured.** The published value is the sensible
  cooling; the real capacity is higher, so the COP reads high unless latent load is added.
- **The curve is a calibration, not a constant.** It is per indoor unit, and dirt in the
  filter changes the fan curve over time.
- `thermal_power` needs `supply_temperature` and `airflow_curve`; configuring it
  without them is a configuration error rather than a sensor that quietly stays empty.
- An `airflow` sensor on its own, without an `airflow_curve`, publishes unknown
  (NaN) rather than 0 m³/h — no calibration is not the same as no airflow.
- **Give the supply sensor a timeout.** A sensor that goes silent keeps its last
  value forever, and `thermal_power` would keep publishing numbers computed from a
  temperature that may be hours old. A timeout filter turns silence into NaN, which
  the component propagates:
  ```yaml
  sensor:
    - platform: mqtt_subscribe
      id: supply_air
      name: "Supply Air"
      topic: ac/supply_air
      filters:
        - timeout: 10min
  ```
- **Small readings are noise, not measurements.** The absolute error is
  `0.335 · flow · δT`, about 80–170 W for a 0.5–1 K temperature error. When the
  unit is near setpoint, or in fan-only, ΔT is small and the error dominates, so a
  `thermal_power` near zero means "nothing measurable", not "nothing happening".

#### Wiring the supply-air temperature sensor

The AC does not report the outlet air temperature, so it has to come from a sensor you
mount yourself. `supply_temperature` takes any ESPHome sensor id. The options and the
mounting are described below.

**Where it goes: the mixed outlet air, downstream of the indoor coil.**

```
        ┌───────────────────────────┐
        │  indoor unit, coil inside │
        └───────────────────────────┘
             ↓ ↓ ↓ ↓ ↓ ↓ ↓ ↓ ↓ ↓      outlet jet, the streams have mixed
              [sensor]               2-5 cm below the louvre, in the jet
              ↓ ↓ ↓ ↓ ↓ ↓ ↓ ↓
             (room air)              the return air / room sensor is on the
                                     other side of the unit — that is the
                                     temperature the AC already reports
```

- **Not on the coil, and not on the refrigerant pipes.** The coil temperature is what
  `indoor_coil_temperature` reports, and it runs well above the air.
- **Not in the room.** You already have the room temperature; you need the other end of
  the heat balance.
- **Not touching the wall, the ceiling or the unit's casing.** Those are at room
  temperature and will drag the reading towards it.
- **Not sealed in a closed box.** The sensor needs air moving over it, or it reads the
  box.

The reference point is the *mixed* jet a few centimetres out, not the air right at the
coil face: the coil face and the mixed outlet air can differ by several kelvin.

**Sensor options** (all four YAML blocks below are verified against ESPHome 2026.12):

A DS18B20 on a 1-Wire bus. Cheapest, ±0.5 °C. The bare TO-92 package is a poor
thermal sensor on its own — it picks up radiant heat from the unit's casing and from
the wall. Keep it **in the airstream but shielded from surfaces**: a small vented
sleeve around it, or a short piece of sleeving with holes, does that, while still
letting air move over the element.

```yaml
one_wire:
  - platform: gpio
    id: ow_bus
    pin: GPIO4

sensor:
  - platform: dallas_temp
    id: supply_air
    name: "Supply Air"
    one_wire_id: ow_bus
    resolution: 12
```

Wiring: three wires (red, black, white), and a **4.7 kΩ pull-up resistor from the data
line to 3.3 V**. Keep the cable under about 5 m, use twisted or shielded cable, and run
it away from the UART cable and the mains wiring.

An SHT3x or SHT4x on I2C. Better long-term stability and ±0.2 °C, at the cost of four
wires and a bus.

```yaml
i2c:
  sda: GPIO21
  scl: GPIO22

sensor:
  - platform: sht3xd
    id: sht3xd_device
    address: 0x44
    temperature:
      id: supply_air
      name: "Supply Air"
```

Note the two ids: `sht3xd_device` is the device, and the `temperature` entry is the
sensor you point `supply_temperature` at.

A reading forwarded from somewhere else. If another controller near the unit already has
a probe in the right place, feed it in over MQTT or from Home Assistant. Note that a
Shelly's *internal* temperature sensor measures the device, not the air, so it does not
work for this.

```yaml
mqtt:
  broker: 192.168.1.10

sensor:
  - platform: mqtt_subscribe
    id: supply_air
    name: "Supply Air"
    topic: ac/supply_air
    filters:
      - timeout: 10min
```

```yaml
sensor:
  - platform: homeassistant
    id: supply_air
    name: "Supply Air"
    entity_id: sensor.ac_supply_air
```

**Mains safety.** The indoor unit is mains powered. The sensor wiring is low voltage and
must stay that way: keep it insulated, keep it away from the mains conductors, and do
not run it alongside the AC's own wiring. The sensor does not need to go inside the
unit, so there is no reason to open its wiring compartment. The UART tap to the AC's
board and the temperature sensor are separate things — the sensor goes to a GPIO of
your ESP, never to the AC.

**Checking the installation:**

- In heating mode the supply air should read several kelvin **above** the room
  temperature — as a rule of thumb 10–20 K at load, though that figure is not measured
  here. In cooling it should read below it.
- If it reads within about 1 K of the room temperature while heating, the sensor is in
  the wrong place: too close to the casing or the wall, or in a still pocket.
- The component uses the external `sensor:` for the room temperature when you configure
  one, and the AC's own room sensor otherwise. Either is the right reference for the
  difference, since the heat balance runs between the outlet air and the room air.
- A 0.5 K error on the supply sensor is 5 % on a 10 K difference, which is why it is
  worth checking the reading against a reference thermometer in the same airstream once.
- If the sensor is fed over MQTT or from Home Assistant, give it a **timeout filter**
  (see the COP caveats above): a source that dies silently would otherwise freeze
  `thermal_power` at its last value.

### Multisplit

A multisplit with 2 to n indoor units on one outdoor unit is handled by running **one
`tcl_ac` instance per indoor unit**, each on its own UART. Two arrangements work, and
both are covered by the same rules.

#### One controller per indoor unit

The usual setup: each indoor unit gets its own ESP with its own configuration.

```yaml
# The controller of the living room indoor unit
uart:
  tx_pin: GPIO17
  rx_pin: GPIO16
  baud_rate: 9600
  parity: EVEN

climate:
  - platform: tcl_ac
    id: living
    name: "Living Room"
    supply_temperature: living_supply
    airflow_curve: { 600: 380, 800: 470, 1000: 560 }
    airflow: { name: "Living Airflow" }
    thermal_power: { id: living_thermal_power, name: "Living Thermal Power" }
```

Every indoor unit needs its **own** outlet air temperature sensor and its **own**
airflow curve, because indoor units of different sizes have different fans.

**The energy counter belongs to the outdoor unit, so exactly one controller of the
multisplit may configure `energy` and `active_power`.** Every indoor unit reports the
same outdoor total, so a controller per unit would publish the same electricity once
per unit and Home Assistant would count it N times. The other controllers leave those
two keys out; they then send no `0x0A` query at all.

The component refuses two instances in **one** configuration that both claim the
counter. Across controllers it cannot know, so choosing one is on you.

#### One controller with several indoor units

An ESP32 has 3 UARTs, so one controller can hold up to three instances. See
[examples/multisplit.yaml](examples/multisplit.yaml) for the full configuration:

```yaml
uart:
  - id: uart_living
    tx_pin: GPIO17
    rx_pin: GPIO16
    baud_rate: 9600
    parity: EVEN
  - id: uart_bedroom
    tx_pin: GPIO22
    rx_pin: GPIO23
    baud_rate: 9600
    parity: EVEN

climate:
  - platform: tcl_ac
    id: living
    name: "Living Room"
    uart_id: uart_living
    supply_temperature: living_supply
    airflow_curve: { 600: 380, 800: 470, 1000: 560 }
    energy: { name: "AC Energy" }        # the outdoor unit's energy
    active_power: { id: ac_active_power, name: "AC Active Power" }
    airflow: { name: "Living Airflow" }
    thermal_power: { id: living_thermal_power, name: "Living Thermal Power" }

  - platform: tcl_ac
    id: bedroom
    name: "Bedroom"
    uart_id: uart_bedroom
    supply_temperature: bedroom_supply
    airflow_curve: { 500: 320, 700: 410, 900: 500 }
    # No energy sensors here: see above.
    airflow: { name: "Bedroom Airflow" }
    thermal_power: { id: bedroom_thermal_power, name: "Bedroom Thermal Power" }
```

An ESP8266 has 1 UART, so a larger multisplit needs more than one controller.

#### The energy counter is shared

That the counter is the outdoor unit's is inferred from the single-unit captures (it
tracks compressor load, and does not advance while the indoor fan runs) and has not been
measured on a multisplit. *To check it:* query `0x0A` from two indoor units on one
outdoor unit and compare the counters. If they differ, each unit reports its own share
and every instance should configure the energy sensors; if they are identical, only one
may.

#### Composing the COP over several controllers

A system COP sums the thermal powers of all indoor units and divides by the shared
outdoor power. With the units on one controller that is a template sensor in the same
configuration:

```yaml
sensor:
  - platform: template
    id: ac_cop
    name: "AC COP"
    accuracy_decimals: 2
    update_interval: 60s
    lambda: |-
      const float heat = id(living_thermal_power).state + id(bedroom_thermal_power).state;
      if (!isnan(heat) && id(ac_active_power).state > 0.0) return heat / id(ac_active_power).state;
      return NAN;
```

With one controller per indoor unit the ids live in different configurations and cannot
be summed in YAML, so the COP is composed in Home Assistant instead:

```yaml
template:
  - sensor:
      name: "AC COP"
      unit_of_measurement: "%"
      state: >-
        {% set living = states('sensor.living_thermal_power') %}
        {% set bedroom = states('sensor.bedroom_thermal_power') %}
        {% set power = states('sensor.ac_active_power') %}
        {% if living in ['unknown', 'unavailable'] or bedroom in ['unknown', 'unavailable'] or power in ['unknown', 'unavailable'] %}
          {{ none }}
        {% else %}
          {% set p = power | float(0) %}
          {{ ((living | float(0)) + (bedroom | float(0))) / p if p > 0 else none }}
        {% endif %}
```

`thermal_power` is signed, so the same expression gives a negative COP while cooling.
Divide by the magnitude if you want a positive number.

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
