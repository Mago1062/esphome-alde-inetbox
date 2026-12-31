import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_RX_PIN, CONF_TX_PIN

CODEOWNERS = []
AUTO_LOAD = ["climate"]

alde_ns = cg.esphome_ns.namespace("alde_inetbox")
AldeInetbox = alde_ns.class_("AldeInetbox", cg.Component)

CONF_UART_NUM = "uart_num"
CONF_EMULATE_INETBOX = "emulate_inetbox"

CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(AldeInetbox),
            cv.Required(CONF_TX_PIN): cv.int_range(min=0, max=39),
            cv.Required(CONF_RX_PIN): cv.int_range(min=0, max=39),
            cv.Optional(CONF_UART_NUM, default=2): cv.int_range(min=1, max=2),
            # false = listen only (safe with the original iNet box connected)
            # true  = the ESP32 acts as the iNet box (disconnect the original one!)
            cv.Optional(CONF_EMULATE_INETBOX, default=False): cv.boolean,
        }
    ).extend(cv.COMPONENT_SCHEMA),
    cv.only_on_esp32,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_pins(config[CONF_TX_PIN], config[CONF_RX_PIN]))
    cg.add(var.set_uart_num(config[CONF_UART_NUM]))
    cg.add(var.set_emulate(config[CONF_EMULATE_INETBOX]))
