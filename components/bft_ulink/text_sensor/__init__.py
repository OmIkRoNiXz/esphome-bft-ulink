import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import text_sensor
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from .. import CONF_BFT_ULINK_ID, BftUlinkComponent

DEPENDENCIES = ["bft_ulink"]

CONF_BOARD_FIRMWARE = "board_firmware"
CONF_GATE_STATE_TEXT = "gate_state_text"
CONF_ALARM_HISTORY = "alarm_history"
CONF_LAST_ALARM_TEXT = "last_alarm_text"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BFT_ULINK_ID): cv.use_id(BftUlinkComponent),
        cv.Optional(CONF_BOARD_FIRMWARE): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_GATE_STATE_TEXT): text_sensor.text_sensor_schema(),
        cv.Optional(CONF_ALARM_HISTORY): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_LAST_ALARM_TEXT): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BFT_ULINK_ID])
    if CONF_BOARD_FIRMWARE in config:
        sens = await text_sensor.new_text_sensor(config[CONF_BOARD_FIRMWARE])
        cg.add(hub.set_board_firmware_text_sensor(sens))
    if CONF_GATE_STATE_TEXT in config:
        sens = await text_sensor.new_text_sensor(config[CONF_GATE_STATE_TEXT])
        cg.add(hub.set_gate_state_text_sensor(sens))
    if CONF_ALARM_HISTORY in config:
        sens = await text_sensor.new_text_sensor(config[CONF_ALARM_HISTORY])
        cg.add(hub.set_alarm_history_text_sensor(sens))
    if CONF_LAST_ALARM_TEXT in config:
        sens = await text_sensor.new_text_sensor(config[CONF_LAST_ALARM_TEXT])
        cg.add(hub.set_last_alarm_text_sensor(sens))
