"""Climate platform for TCL AC."""

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import climate, sensor, uart
from esphome.const import (
    CONF_ID,
    CONF_SENSOR,
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_ENERGY,
    DEVICE_CLASS_FREQUENCY,
    DEVICE_CLASS_POWER,
    DEVICE_CLASS_TEMPERATURE,
    DEVICE_CLASS_VOLUME_FLOW_RATE,
    DEVICE_CLASS_VOLTAGE,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_AMPERE,
    UNIT_CELSIUS,
    UNIT_CUBIC_METER_PER_HOUR,
    UNIT_HERTZ,
    UNIT_KILOWATT_HOURS,
    UNIT_REVOLUTIONS_PER_MINUTE,
    UNIT_VOLT,
    UNIT_WATT,
)
import esphome.final_validate as fv

CODEOWNERS = ["@Kannix2005"]
DEPENDENCIES = ["uart"]
AUTO_LOAD = ["sensor"]

# Import from parent component
from . import (
    tcl_ac_ns,
    TclAcClimate,
    DOMAIN,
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


def _total_increasing(unit):
    # A cumulative counter: it only ever goes up.
    return sensor.sensor_schema(
        unit_of_measurement=unit,
        device_class=DEVICE_CLASS_ENERGY,
        state_class=STATE_CLASS_TOTAL_INCREASING,
        accuracy_decimals=3,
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
    # From the 0x0A diagnostics reply, not the status packet. Both cover the
    # outdoor/compressor unit only; see README.md.
    "energy": _total_increasing(UNIT_KILOWATT_HOURS),
    "active_power": _measurement(UNIT_WATT, DEVICE_CLASS_POWER),
    # From the reported fan speed and the airflow calibration curve.
    "airflow": _measurement(UNIT_CUBIC_METER_PER_HOUR, DEVICE_CLASS_VOLUME_FLOW_RATE),
    # Sensible heat flow of the indoor unit. Deliberately without a device
    # class: Home Assistant's "power" means electrical power.
    "thermal_power": _measurement(UNIT_WATT),
}


# The AC does not report the outlet air temperature, so the sensible heat
# flow cannot be computed without an external sensor for it. And without an
# airflow curve there is no flow to multiply it by.
def _validate_thermal_power(config):
    if "thermal_power" in config:
        if "supply_temperature" not in config:
            raise cv.Invalid(
                "'thermal_power' needs a 'supply_temperature' sensor: the AC does not "
                "report the outlet air temperature, so it cannot be derived from the "
                "status packet"
            )
        if not config.get("airflow_curve"):
            raise cv.Invalid(
                "'thermal_power' needs an 'airflow_curve': the thermal power is the "
                "airflow times the temperature difference, and the AC does not report "
                "the airflow either"
            )
    return config


def _validate_shared_energy(config):
    """Only one instance may own the outdoor unit's energy counter.

    The counter is the outdoor unit's, and every indoor unit on a multisplit
    reports the same total, so two instances publishing it would count the same
    electricity twice. This catches the mistake within one configuration; across
    controllers it is on the user to pick one (see README.md, Multisplit).
    """
    if "energy" not in config and "active_power" not in config:
        return config
    owners = [
        entry
        for entry in fv.platform_entries(domain="climate", platform=DOMAIN)
        if "energy" in entry or "active_power" in entry
    ]
    if len(owners) > 1:
        raise cv.Invalid(
            "Only one tcl_ac instance may configure 'energy' and 'active_power': "
            "the counter belongs to the outdoor unit and every indoor unit on a "
            "multisplit reports the same total. See README.md, Multisplit.",
            path=["energy" if "energy" in config else "active_power"],
        )
    return config


FINAL_VALIDATE_SCHEMA = _validate_shared_energy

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
CONFIG_SCHEMA = cv.All(
    _BASE_SCHEMA.extend(
        {
            cv.GenerateID(): cv.declare_id(TclAcClimate),
            cv.Optional(CONF_BEEPER, default=True): cv.boolean,
            cv.Optional(CONF_DISPLAY, default=False): cv.boolean,
            cv.Optional(CONF_SENSOR): cv.use_id(sensor.Sensor),
            # The outlet air temperature. The AC does not report it, so it has
            # to come from an external sensor.
            cv.Optional("supply_temperature"): cv.use_id(sensor.Sensor),
            # Airflow calibration: reported fan speed -> volumetric flow, m³/h.
            cv.Optional("airflow_curve"): cv.Schema({cv.positive_int: cv.positive_float}),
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
    ).extend(cv.COMPONENT_SCHEMA).extend(uart.UART_DEVICE_SCHEMA),
    _validate_thermal_power,
)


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

    # The outlet air temperature sensor. The AC does not report it.
    if "supply_temperature" in config:
        sens = await cg.get_variable(config["supply_temperature"])
        cg.add(var.set_supply_temperature_sensor(sens))

    # The airflow calibration curve: reported fan speed -> m³/h.
    if "airflow_curve" in config:
        points = [
            (float(speed), float(flow))
            for speed, flow in config["airflow_curve"].items()
        ]
        cg.add(var.set_airflow_curve(points))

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
