import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import sensor
from esphome.const import (
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_PERCENT,
)

from .. import CONF_BFT_ULINK_ID, BftUlinkComponent

DEPENDENCIES = ["bft_ulink"]

CONF_GATE_STATE = "gate_state"
CONF_ERROR_CODE = "error_code"
CONF_MOTOR_A_PHASE = "motor_a_phase"
CONF_MOTOR_A_DIR = "motor_a_direction"
CONF_MOTOR_A_POS = "motor_a_position"
CONF_MOTOR_B_PHASE = "motor_b_phase"
CONF_MOTOR_B_DIR = "motor_b_direction"
CONF_MOTOR_B_POS = "motor_b_position"
CONF_LAST_ALARM_INDEX = "last_alarm_index"
CONF_LAST_ALARM_CODE = "last_alarm_code"
CONF_LAST_ALARM_MANOEUVRES = "last_alarm_manoeuvres"
CONF_BOARD_ID = "board_id"
CONF_DIAG_1 = "diag_1"
CONF_DIAG_2 = "diag_2"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_BFT_ULINK_ID): cv.use_id(BftUlinkComponent),
        cv.Optional(CONF_GATE_STATE): sensor.sensor_schema(
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_ERROR_CODE): sensor.sensor_schema(
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_MOTOR_A_PHASE): sensor.sensor_schema(
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_MOTOR_A_DIR): sensor.sensor_schema(
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_MOTOR_A_POS): sensor.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=0,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_MOTOR_B_PHASE): sensor.sensor_schema(
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_MOTOR_B_DIR): sensor.sensor_schema(
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_MOTOR_B_POS): sensor.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=0,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_LAST_ALARM_INDEX): sensor.sensor_schema(
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_LAST_ALARM_CODE): sensor.sensor_schema(
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_LAST_ALARM_MANOEUVRES): sensor.sensor_schema(
            accuracy_decimals=0,
            state_class=STATE_CLASS_TOTAL_INCREASING,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_BOARD_ID): sensor.sensor_schema(
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_DIAG_1): sensor.sensor_schema(
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_DIAG_2): sensor.sensor_schema(
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
    }
)

SENSOR_MAP = {
    CONF_GATE_STATE: "set_gate_state_sensor",
    CONF_ERROR_CODE: "set_error_code_sensor",
    CONF_MOTOR_A_PHASE: "set_motor_a_phase_sensor",
    CONF_MOTOR_A_DIR: "set_motor_a_dir_sensor",
    CONF_MOTOR_A_POS: "set_motor_a_pos_sensor",
    CONF_MOTOR_B_PHASE: "set_motor_b_phase_sensor",
    CONF_MOTOR_B_DIR: "set_motor_b_dir_sensor",
    CONF_MOTOR_B_POS: "set_motor_b_pos_sensor",
    CONF_LAST_ALARM_INDEX: "set_last_alarm_index_sensor",
    CONF_LAST_ALARM_CODE: "set_last_alarm_code_sensor",
    CONF_LAST_ALARM_MANOEUVRES: "set_last_alarm_manoeuvres_sensor",
    CONF_BOARD_ID: "set_board_id_sensor",
    CONF_DIAG_1: "set_diag_1_sensor",
    CONF_DIAG_2: "set_diag_2_sensor",
}


async def to_code(config):
    hub = await cg.get_variable(config[CONF_BFT_ULINK_ID])
    for key, setter in SENSOR_MAP.items():
        if key in config:
            sens = await sensor.new_sensor(config[key])
            cg.add(getattr(hub, setter)(sens))
