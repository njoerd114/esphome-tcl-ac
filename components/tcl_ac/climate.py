"""Climate platform for TCL AC."""

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import climate, sensor, uart
from esphome.const import (
    CONF_ID,
    CONF_SENSOR,
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_FREQUENCY,
    DEVICE_CLASS_TEMPERATURE,
    DEVICE_CLASS_VOLTAGE,
    STATE_CLASS_MEASUREMENT,
    UNIT_AMPERE,
    UNIT_CELSIUS,
    UNIT_HERTZ,
    UNIT_REVOLUTIONS_PER_MINUTE,
    UNIT_VOLT,
)

CODEOWNERS = ["@Kannix2005"]
DEPENDENCIES = ["uart"]
AUTO_LOAD = ["sensor"]

# Import from parent component
from . import (
    tcl_ac_ns,
    TclAcClimate,
    CONF_BEEPER,
    CONF_DISPLAY,
    CONF_VERTICAL_DIRECTION,
    CONF_HORIZONTAL_DIRECTION,
    CONF_AUTO_LOUVER,
)


def _measurement(unit, device_class=None, decimals=0):
    kwargs = {"device_class": device_class} if device_class else {}
    return sensor.sensor_schema(
        unit_of_measurement=unit,
        accuracy_decimals=decimals,
        state_class=STATE_CLASS_MEASUREMENT,
        **kwargs,
    )


# Optional sensors decoded from the status packet (see PROTOCOL.md)
MEASUREMENTS = {
    "indoor_temperature": _measurement(UNIT_CELSIUS, DEVICE_CLASS_TEMPERATURE),
    "indoor_coil_temperature": _measurement(UNIT_CELSIUS, DEVICE_CLASS_TEMPERATURE, 1),
    "outdoor_temperature": _measurement(UNIT_CELSIUS, DEVICE_CLASS_TEMPERATURE),
    "outdoor_coil_temperature": _measurement(UNIT_CELSIUS, DEVICE_CLASS_TEMPERATURE),
    "discharge_temperature": _measurement(UNIT_CELSIUS, DEVICE_CLASS_TEMPERATURE),
    "compressor_frequency": _measurement(UNIT_HERTZ, DEVICE_CLASS_FREQUENCY),
    "fan_speed": _measurement(UNIT_REVOLUTIONS_PER_MINUTE),
    "current": _measurement(UNIT_AMPERE, DEVICE_CLASS_CURRENT),
    "voltage": _measurement(UNIT_VOLT, DEVICE_CLASS_VOLTAGE),
}

# The values match the C++ enums AirflowVerticalDirection and
# AirflowHorizontalDirection. 255 is the "swing" sentinel, which sets the swing
# range instead of a fixed position.
VERTICAL_DIRECTION_MAP = {
    "max_up": 1,
    "up": 2,
    "center": 3,
    "down": 4,
    "max_down": 5,
    "swing": 255,
}
HORIZONTAL_DIRECTION_MAP = {
    "max_left": 1,
    "left": 2,
    "center": 3,
    "right": 4,
    "max_right": 5,
    "swing": 255,
}

# Fixed louver positions, used by the auto louver rule (no swing)
LOUVER_POSITIONS = ["max_up", "up", "center", "down", "max_down"]

AUTO_LOUVER_SCHEMA = cv.Schema(
    {
        cv.Optional("heat_position", default="max_down"): cv.one_of(*LOUVER_POSITIONS, lower=True),
        cv.Optional("cool_position", default="max_up"): cv.one_of(*LOUVER_POSITIONS, lower=True),
    }
)

# Climate platform schema (ESPHome 2026+ renamed CLIMATE_SCHEMA to _CLIMATE_SCHEMA)
_BASE_SCHEMA = getattr(climate, "CLIMATE_SCHEMA", None) or getattr(climate, "_CLIMATE_SCHEMA")
CONFIG_SCHEMA = _BASE_SCHEMA.extend(
    {
        cv.GenerateID(): cv.declare_id(TclAcClimate),
        cv.Optional(CONF_BEEPER, default=True): cv.boolean,
        cv.Optional(CONF_DISPLAY, default=False): cv.boolean,
        cv.Optional(CONF_SENSOR): cv.use_id(sensor.Sensor),
        **{cv.Optional(key): schema for key, schema in MEASUREMENTS.items()},
        cv.Optional(CONF_VERTICAL_DIRECTION, default="max_down"): cv.one_of(
            "max_up", "up", "center", "down", "max_down", "swing", lower=True
        ),
        cv.Optional(CONF_HORIZONTAL_DIRECTION, default="max_right"): cv.one_of(
            "max_left", "left", "center", "right", "max_right", "swing", lower=True
        ),
        # Points the vertical louver max down when heating and max up when cooling
        cv.Optional(CONF_AUTO_LOUVER): cv.Any(cv.boolean, AUTO_LOUVER_SCHEMA),
    }
).extend(cv.COMPONENT_SCHEMA).extend(uart.UART_DEVICE_SCHEMA)


async def to_code(config):
    """Generate C++ code for the climate platform."""
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await climate.register_climate(var, config)
    await uart.register_uart_device(var, config)

    # Set configuration options
    cg.add(var.set_beeper_enabled(config[CONF_BEEPER]))
    cg.add(var.set_display_enabled(config[CONF_DISPLAY]))

    # External temperature sensor (e.g. DHT22)
    if CONF_SENSOR in config:
        sens = await cg.get_variable(config[CONF_SENSOR])
        cg.add(var.set_sensor(sens))

    for key in MEASUREMENTS:
        if key in config:
            sens = await sensor.new_sensor(config[key])
            cg.add(getattr(var, f"set_{key}_sensor")(sens))

    # Vertical direction mapping
    cg.add(var.set_vertical_direction(VERTICAL_DIRECTION_MAP[config[CONF_VERTICAL_DIRECTION]]))

    # Horizontal direction mapping
    cg.add(var.set_horizontal_direction(HORIZONTAL_DIRECTION_MAP[config[CONF_HORIZONTAL_DIRECTION]]))

    # Auto louver rule: max down when heating, max up when cooling
    if CONF_AUTO_LOUVER in config:
        auto_louver = config[CONF_AUTO_LOUVER]
        if isinstance(auto_louver, bool):
            cg.add(var.set_auto_louver(auto_louver))
        else:
            cg.add(var.set_auto_louver(True))
            cg.add(var.set_auto_louver_heat(VERTICAL_DIRECTION_MAP[auto_louver["heat_position"]]))
            cg.add(var.set_auto_louver_cool(VERTICAL_DIRECTION_MAP[auto_louver["cool_position"]]))
