import esphome.codegen as cg
import esphome.config_validation as cv
from esphome import automation
from esphome.components import climate, remote_base
from esphome.const import CONF_ID, CONF_TRIGGER_ID

from . import mhi_zgs_ns

CODEOWNERS = ["@Alex579273"]
AUTO_LOAD = ["climate", "remote_base"]

MHIZGSClimate = mhi_zgs_ns.class_(
    "MHIZGSClimate",
    climate.Climate,
    cg.Component,
    remote_base.RemoteReceiverListener,
)
RemoteStateTrigger = mhi_zgs_ns.class_(
    "RemoteStateTrigger", automation.Trigger.template()
)

CONF_TRANSMITTER_ID = "transmitter_id"
CONF_RECEIVER_ID = "receiver_id"
CONF_ON_REMOTE_STATE = "on_remote_state"

CONFIG_SCHEMA = (
    climate.climate_schema(MHIZGSClimate)
    .extend(
        {
            cv.Required(CONF_TRANSMITTER_ID): cv.use_id(
                remote_base.RemoteTransmitterBase
            ),
            cv.Optional(CONF_RECEIVER_ID): cv.use_id(remote_base.RemoteReceiverBase),
            cv.Optional(CONF_ON_REMOTE_STATE): automation.validate_automation(
                {
                    cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(RemoteStateTrigger),
                }
            ),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await climate.register_climate(var, config)

    tx_parent = await cg.get_variable(config[CONF_TRANSMITTER_ID])
    cg.add(var.set_transmitter(tx_parent))

    if CONF_RECEIVER_ID in config:
        rx_parent = await cg.get_variable(config[CONF_RECEIVER_ID])
        # set_receiver хранит указатель только для dump_config; регистрация listener
        # выполняется на этапе кодогенерации, чтобы не было двойной регистрации.
        cg.add(var.set_receiver(rx_parent))
        if hasattr(remote_base, "add_listener"):
            # ESPHome >= 2026.x: слоты listener считаются кодогенерацией.
            remote_base.add_listener(rx_parent, var)
        else:
            # Более старые версии ESPHome.
            cg.add(rx_parent.register_listener(var))

    for conf in config.get(CONF_ON_REMOTE_STATE, []):
        trigger = cg.new_Pvariable(conf[CONF_TRIGGER_ID], var)
        await automation.build_automation(trigger, [], conf)