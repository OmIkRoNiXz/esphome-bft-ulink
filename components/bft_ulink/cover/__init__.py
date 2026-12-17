import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import cover
from esphome.const import CONF_ID

from .. import CONF_BFT_ULINK_ID, BftUlinkComponent, bft_ulink_ns

DEPENDENCIES = ["bft_ulink"]

CONF_INVERT_POSITION = "invert_position"
CONF_INVERT_DIRECTION = "invert_direction"
CONF_POSITION_MAX = "position_max"
CONF_OPEN_DIR_BIT = "open_dir_bit"

BftUlinkCover = bft_ulink_ns.class_("BftUlinkCover", cover.Cover, cg.Component)

CONFIG_SCHEMA = (
    cover.cover_schema(BftUlinkCover)
    .extend(
        {
            cv.GenerateID(CONF_BFT_ULINK_ID): cv.use_id(BftUlinkComponent),
            cv.Optional(CONF_INVERT_POSITION, default=False): cv.boolean,
            cv.Optional(CONF_INVERT_DIRECTION, default=False): cv.boolean,
            cv.Optional(CONF_POSITION_MAX, default=100): cv.int_range(min=1, max=254),
            cv.Optional(CONF_OPEN_DIR_BIT, default=0): cv.int_range(min=0, max=1),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await cover.register_cover(var, config)

    parent = await cg.get_variable(config[CONF_BFT_ULINK_ID])
    cg.add(var.set_parent(parent))
    cg.add(var.set_invert_position(config[CONF_INVERT_POSITION]))
    cg.add(var.set_invert_direction(config[CONF_INVERT_DIRECTION]))
    cg.add(var.set_position_max(config[CONF_POSITION_MAX]))
    cg.add(var.set_open_dir_bit(config[CONF_OPEN_DIR_BIT]))
