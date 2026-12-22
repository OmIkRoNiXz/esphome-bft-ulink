import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import uart
from esphome.const import CONF_ID

DEPENDENCIES = ["uart"]
MULTI_CONF = False

CONF_BFT_ULINK_ID = "bft_ulink_id"
CONF_BOARD_ADDRESS = "board_address"
CONF_POLL_INTERVAL = "poll_interval"
CONF_DIAG_POLL_INTERVAL = "diag_poll_interval"
CONF_ALARM_POLL_INTERVAL = "alarm_poll_interval"
CONF_RESPONSE_TIMEOUT = "response_timeout"
CONF_FORCE_DUAL_MOTOR = "force_dual_motor"
CONF_DIRECTION_FROM_GATE_STATE = "direction_from_gate_state"

bft_ulink_ns = cg.esphome_ns.namespace("bft_ulink")
BftUlinkComponent = bft_ulink_ns.class_("BftUlinkComponent", cg.Component, uart.UARTDevice)

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(BftUlinkComponent),
            cv.Optional(CONF_BOARD_ADDRESS, default=0x00): cv.hex_uint8_t,
            cv.Optional(
                CONF_POLL_INTERVAL, default="500ms"
            ): cv.positive_time_period_milliseconds,
            cv.Optional(
                CONF_DIAG_POLL_INTERVAL, default="15s"
            ): cv.positive_time_period_milliseconds,
            cv.Optional(
                CONF_ALARM_POLL_INTERVAL, default="15s"
            ): cv.positive_time_period_milliseconds,
            cv.Optional(
                CONF_RESPONSE_TIMEOUT, default="200ms"
            ): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_FORCE_DUAL_MOTOR, default=False): cv.boolean,
            cv.Optional(CONF_DIRECTION_FROM_GATE_STATE, default=True): cv.boolean,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA)
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)

    cg.add(var.set_board_address(config[CONF_BOARD_ADDRESS]))
    cg.add(var.set_poll_interval(config[CONF_POLL_INTERVAL]))
    cg.add(var.set_diag_poll_interval(config[CONF_DIAG_POLL_INTERVAL]))
    cg.add(var.set_alarm_poll_interval(config[CONF_ALARM_POLL_INTERVAL]))
    cg.add(var.set_response_timeout(config[CONF_RESPONSE_TIMEOUT]))
    cg.add(var.set_force_dual_motor(config[CONF_FORCE_DUAL_MOTOR]))
    cg.add(var.set_direction_from_gate_state(config[CONF_DIRECTION_FROM_GATE_STATE]))
