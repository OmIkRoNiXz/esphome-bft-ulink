import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import binary_sensor
from esphome.const import (
    DEVICE_CLASS_CONNECTIVITY,
    DEVICE_CLASS_MOVING,
    DEVICE_CLASS_OCCUPANCY,
    DEVICE_CLASS_PROBLEM,
    ENTITY_CATEGORY_DIAGNOSTIC,
)

from .. import CONF_BFT_ULINK_ID, BftUlinkComponent

DEPENDENCIES = ["bft_ulink"]

CONF_ULINK_CONNECTED = "ulink_connected"
CONF_MOVING = "moving"
CONF_ERROR_ACTIVE = "error_active"
CONF_PHOTOCELL = "photocell"
CONF_AUTO_CLOSE_PENDING = "auto_close_pending"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BFT_ULINK_ID): cv.use_id(BftUlinkComponent),
        cv.Optional(CONF_ULINK_CONNECTED): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_CONNECTIVITY,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_MOVING): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_MOVING,
        ),
        cv.Optional(CONF_ERROR_ACTIVE): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_PROBLEM,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_PHOTOCELL): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_OCCUPANCY,
        ),
        cv.Optional(CONF_AUTO_CLOSE_PENDING): binary_sensor.binary_sensor_schema(
            icon="mdi:timer-sand",
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BFT_ULINK_ID])
    if CONF_ULINK_CONNECTED in config:
        sens = await binary_sensor.new_binary_sensor(config[CONF_ULINK_CONNECTED])
        cg.add(hub.set_ulink_connected_binary_sensor(sens))
    if CONF_MOVING in config:
        sens = await binary_sensor.new_binary_sensor(config[CONF_MOVING])
        cg.add(hub.set_moving_binary_sensor(sens))
    if CONF_ERROR_ACTIVE in config:
        sens = await binary_sensor.new_binary_sensor(config[CONF_ERROR_ACTIVE])
        cg.add(hub.set_error_active_binary_sensor(sens))
    if CONF_PHOTOCELL in config:
        sens = await binary_sensor.new_binary_sensor(config[CONF_PHOTOCELL])
        cg.add(hub.set_photocell_binary_sensor(sens))
    if CONF_AUTO_CLOSE_PENDING in config:
        sens = await binary_sensor.new_binary_sensor(config[CONF_AUTO_CLOSE_PENDING])
        cg.add(hub.set_auto_close_pending_binary_sensor(sens))
