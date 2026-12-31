import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import climate

from . import AldeInetbox, alde_ns

DEPENDENCIES = ["alde_inetbox"]

CONF_ALDE_INETBOX_ID = "alde_inetbox_id"

AldeClimate = alde_ns.class_("AldeClimate", climate.Climate, cg.PollingComponent)

CONFIG_SCHEMA = (
    climate.climate_schema(AldeClimate)
    .extend(
        {
            cv.GenerateID(CONF_ALDE_INETBOX_ID): cv.use_id(AldeInetbox),
        }
    )
    .extend(cv.polling_component_schema("2s"))
)


async def to_code(config):
    var = await climate.new_climate(config)
    await cg.register_component(var, config)
    parent = await cg.get_variable(config[CONF_ALDE_INETBOX_ID])
    cg.add(var.set_parent(parent))
