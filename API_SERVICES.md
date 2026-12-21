# TCL AC - Runtime Control

The climate entity covers mode, target temperature, fan mode, swing and the presets (none, eco, boost, sleep, comfort). Everything else is reached through methods on the component, called from ESPHome lambdas. Usually these are wrapped in template switches and selects, which show up as normal entities in Home Assistant. See `examples/advanced.yaml` for a complete configuration.

The louvers have a select platform of their own, because the climate abstraction has no fixed airflow direction. See [Louver selects](#louver-selects) below.

The ESPHome API services of earlier versions (`set_eco_mode`, `set_turbo_mode`, `set_quiet_mode`, `set_vertical_swing_direction`, `set_horizontal_swing_direction`) and the matching C++ methods have been removed. Use the presets and fan modes of the climate entity instead (see CHANGELOG.md).

## Methods

Each setter sends a SET packet to the AC. Getters return the state last reported by the AC (the beeper is the exception, see below).

| Method | Argument | Notes |
|--------|----------|-------|
| `set_vertical_airflow` / `get_vertical_airflow` | `AirflowVerticalDirection` | `LAST`, `MAX_UP`, `UP`, `CENTER`, `DOWN`, `MAX_DOWN` (0-5) |
| `set_horizontal_airflow` / `get_horizontal_airflow` | `AirflowHorizontalDirection` | `LAST`, `MAX_LEFT`, `LEFT`, `CENTER`, `RIGHT`, `MAX_RIGHT` (0-5) |
| `set_vertical_swing` / `get_vertical_swing` | `VerticalSwingDirection` | `OFF`, `UP_DOWN`, `UPSIDE`, `DOWNSIDE` (0-3) |
| `set_horizontal_swing` / `get_horizontal_swing` | `HorizontalSwingDirection` | `OFF`, `LEFT_RIGHT`, `LEFTSIDE`, `CENTER`, `RIGHTSIDE` (0-4) |
| `set_display_state` / `get_display_state` | `bool` | AC display on/off |
| `set_health_mode` / `get_health_mode` | `bool` | Health mode on/off |
| `set_beeper_state` / `get_beeper_state` | `bool` | Write-only: the AC does not report the beeper, the getter returns the last value sent |
| `send_raw_hex` | `std::string` | Debug only, see below |

Turbo, eco, sleep and comfort are not separate methods. Set them through `climate.control` with `preset:` (`BOOST`, `ECO`, `SLEEP`, `COMFORT`, `NONE`). Quiet is the fan mode `QUIET`.

All of these settings except the beeper are read back from the AC, so changes made with the IR remote are reflected in the getters.

## Example: switch that reflects the real state

```yaml
switch:
  - platform: template
    name: "AC Display"
    lambda: 'return id(my_tcl_ac)->get_display_state();'
    turn_on_action:
      - lambda: 'id(my_tcl_ac)->set_display_state(true);'
    turn_off_action:
      - lambda: 'id(my_tcl_ac)->set_display_state(false);'
```

Do not set `optimistic`; the `lambda` provides the state.

## Example: select that reflects the real state

The louvers have their own select platform, so a template select is not needed:

```yaml
select:
  - platform: tcl_ac
    climate_id: my_tcl_ac
    vertical_position:
      name: "AC Vertical Position"
    horizontal_position:
      name: "AC Horizontal Position"
```

Every key is optional. The state comes from the AC, so a change with the IR
remote shows up in the entity as well.

If you need a select for something else, a template select works too:

```yaml
select:
  - platform: template
    name: "AC Vertical Position"
    options: ["Last", "Max Up", "Up", "Center", "Down", "Max Down"]
    lambda: |-
      static const char *const OPTIONS[] = {"Last", "Max Up", "Up", "Center", "Down", "Max Down"};
      auto v = static_cast<uint8_t>(id(my_tcl_ac)->get_vertical_airflow());
      if (v >= 6) return {};
      return std::string(OPTIONS[v]);
    set_action:
      - lambda: |-
          static const char *const OPTIONS[] = {"Last", "Max Up", "Up", "Center", "Down", "Max Down"};
          for (uint8_t i = 0; i < 6; i++)
            if (x == OPTIONS[i])
              id(my_tcl_ac)->set_vertical_airflow(static_cast<esphome::tcl_ac::AirflowVerticalDirection>(i));
```

Use `set_action:`, not `on_value:`, `optimistic` or `initial_option`.

## Home Assistant automation examples

Presets and fan modes go through the standard climate services:

```yaml
automation:
  - alias: "AC eco preset when nobody is home"
    trigger:
      - platform: state
        entity_id: group.family
        to: "not_home"
        for: "00:15:00"
    action:
      - service: climate.set_preset_mode
        target:
          entity_id: climate.air_conditioner
        data:
          preset_mode: eco

  - alias: "AC quiet fan at night"
    trigger:
      - platform: time
        at: "22:00:00"
    action:
      - service: climate.set_fan_mode
        target:
          entity_id: climate.air_conditioner
        data:
          fan_mode: quiet
```

Display and louver positions are controlled through the entities from `examples/advanced.yaml` (`switch.ac_display`, `select.ac_vertical_position`, and so on).

## Louver selects

The ESPHome climate abstraction has no fixed airflow direction: `ClimateTraits`
knows modes, fan modes, presets and swing modes (off, vertical, horizontal,
both), and nothing else. `ClimateCall` has no setter for a direction either. The
swing mode only says whether the louver sweeps, not where it rests. A fixed
louver position therefore needs a select of its own, which is what the `tcl_ac`
select platform provides.

| Key | Options | Method behind it |
|-----|---------|-------------------|
| `vertical_position` | Last, Max Up, Up, Center, Down, Max Down | `set_vertical_airflow` |
| `horizontal_position` | Last, Max Left, Left, Center, Right, Max Right | `set_horizontal_airflow` |
| `vertical_swing` | Off, Up/Down, Upper Half, Lower Half | `set_vertical_swing` |
| `horizontal_swing` | Off, Left/Right, Left Side, Center, Right Side | `set_horizontal_swing` |

The option order is the order of the C++ enums, so the index of an option is the
enum value that goes to the AC.

## send_raw (debug only)

For protocol analysis, `send_raw_hex` sends an arbitrary packet given as a hex string. The last byte is replaced with the correct checksum. A wrong packet can confuse the AC, so use it only for analysis. To call it from Home Assistant, add an API action:

```yaml
api:
  actions:
    - action: send_raw
      variables:
        hex: string
      then:
        - lambda: 'id(my_tcl_ac)->send_raw_hex(hex);'
```

Call it as `esphome.<device_name>_send_raw` with `hex: "BB 00 01 ..."`. The sent packet is logged at INFO level as `RAW ...`.

## Debugging

```bash
esphome logs your-config.yaml
```

With `logs: tcl_ac: DEBUG` you see each SET (`SET ...`) and each received packet (`RX cmd=0x.. ...`), plus warnings such as `No answer to SET, retrying` and `Checksum mismatch`.
