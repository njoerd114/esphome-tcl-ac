"""Select platform for the TCL AC louvers.

The ESPHome climate abstraction has no notion of a fixed airflow direction: its
swing modes only say whether the louver sweeps. The louver position therefore
gets its own select entities, one per axis.
"""

import esphome.codegen as cg
from esphome.components import select
import esphome.config_validation as cv
from esphome.const import ENTITY_CATEGORY_CONFIG
import esphome.final_validate as fv
from esphome.types import ConfigType

from . import DOMAIN, TclAcClimate

CODEOWNERS = ["@Kannix2005"]

CONF_CLIMATE_ID = "climate_id"
CONF_VERTICAL_POSITION = "vertical_position"
CONF_HORIZONTAL_POSITION = "horizontal_position"
CONF_VERTICAL_SWING = "vertical_swing"
CONF_HORIZONTAL_SWING = "horizontal_swing"

SELECT_KEYS = (
    CONF_VERTICAL_POSITION,
    CONF_HORIZONTAL_POSITION,
    CONF_VERTICAL_SWING,
    CONF_HORIZONTAL_SWING,
)

# The option order matches the C++ enums (AirflowVerticalDirection,
# AirflowHorizontalDirection, VerticalSwingDirection, HorizontalSwingDirection),
# so the index of an option is the enum value that is sent to the AC.
VERTICAL_POSITION_OPTIONS = ["Last", "Max Up", "Up", "Center", "Down", "Max Down"]
HORIZONTAL_POSITION_OPTIONS = ["Last", "Max Left", "Left", "Center", "Right", "Max Right"]
VERTICAL_SWING_OPTIONS = ["Off", "Up/Down", "Upper Half", "Lower Half"]
HORIZONTAL_SWING_OPTIONS = ["Off", "Left/Right", "Left Side", "Center", "Right Side"]

CONFIG_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_CLIMATE_ID): cv.use_id(TclAcClimate),
        cv.Optional(CONF_VERTICAL_POSITION): select.select_schema(
            select.ApplySelect,
            icon="mdi:arrow-up-down",
            entity_category=ENTITY_CATEGORY_CONFIG,
        ),
        cv.Optional(CONF_HORIZONTAL_POSITION): select.select_schema(
            select.ApplySelect,
            icon="mdi:arrow-left-right",
            entity_category=ENTITY_CATEGORY_CONFIG,
        ),
        cv.Optional(CONF_VERTICAL_SWING): select.select_schema(
            select.ApplySelect,
            icon="mdi:swap-vertical",
            entity_category=ENTITY_CATEGORY_CONFIG,
        ),
        cv.Optional(CONF_HORIZONTAL_SWING): select.select_schema(
            select.ApplySelect,
            icon="mdi:swap-horizontal",
            entity_category=ENTITY_CATEGORY_CONFIG,
        ),
    }
)


def _validate_unique_selects(config: ConfigType) -> ConfigType:
    """One entity per setting and climate.

    The hub keeps a single pointer per setting, so a second entity of the same
    kind would take over the updates of the first one.
    """
    entries = fv.platform_entries(
        domain="select",
        platform=DOMAIN,
        match={CONF_CLIMATE_ID: config[CONF_CLIMATE_ID]},
    )
    for key in SELECT_KEYS:
        if sum(1 for entry in entries if key in entry) > 1:
            raise cv.Invalid(
                f"Only one '{key}' select is allowed per climate, "
                "put the other settings in the same entry",
                path=[key],
            )
    return config


FINAL_VALIDATE_SCHEMA = _validate_unique_selects


async def to_code(config: ConfigType) -> None:
    hub = await cg.get_variable(config[CONF_CLIMATE_ID])
    selects = select.sub_selects(config, parent=hub)
    await selects(
        CONF_VERTICAL_POSITION,
        hub.set_vertical_position_select,
        options=VERTICAL_POSITION_OPTIONS,
        apply="set_vertical_airflow(static_cast<tcl_ac::AirflowVerticalDirection>(index))",
    )
    await selects(
        CONF_HORIZONTAL_POSITION,
        hub.set_horizontal_position_select,
        options=HORIZONTAL_POSITION_OPTIONS,
        apply="set_horizontal_airflow(static_cast<tcl_ac::AirflowHorizontalDirection>(index))",
    )
    await selects(
        CONF_VERTICAL_SWING,
        hub.set_vertical_swing_select,
        options=VERTICAL_SWING_OPTIONS,
        apply="set_vertical_swing(static_cast<tcl_ac::VerticalSwingDirection>(index))",
    )
    await selects(
        CONF_HORIZONTAL_SWING,
        hub.set_horizontal_swing_select,
        options=HORIZONTAL_SWING_OPTIONS,
        apply="set_horizontal_swing(static_cast<tcl_ac::HorizontalSwingDirection>(index))",
    )
