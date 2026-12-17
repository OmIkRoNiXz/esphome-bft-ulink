import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import button
from esphome.const import CONF_ID

from .. import CONF_BFT_ULINK_ID, BftUlinkComponent, bft_ulink_ns

DEPENDENCIES = ["bft_ulink"]

CONF_ACTION = "action"

BftUlinkButton = bft_ulink_ns.class_("BftUlinkButton", button.Button, cg.Component)
ButtonAction = bft_ulink_ns.enum("ButtonAction", is_class=True)

ACTIONS = {
    "stop": ButtonAction.STOP,
    "start": ButtonAction.START,
    "pedestrian": ButtonAction.PEDESTRIAN,
    "open": ButtonAction.OPEN,
    "close": ButtonAction.CLOSE,
    "radio_2ch": ButtonAction.RADIO_2CH,
    "refresh_info": ButtonAction.REFRESH_INFO,
    "refresh_alarms": ButtonAction.REFRESH_ALARMS,
}

CONFIG_SCHEMA = (
    button.button_schema(BftUlinkButton)
    .extend(
        {
            cv.GenerateID(CONF_BFT_ULINK_ID): cv.use_id(BftUlinkComponent),
            cv.Required(CONF_ACTION): cv.enum(ACTIONS, lower=True),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await button.register_button(var, config)

    parent = await cg.get_variable(config[CONF_BFT_ULINK_ID])
    cg.add(var.set_parent(parent))
    cg.add(var.set_action(config[CONF_ACTION]))
