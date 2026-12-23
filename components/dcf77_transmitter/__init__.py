import math

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import binary_sensor, output, text_sensor
from esphome.const import CONF_ID, DEVICE_CLASS_CONNECTIVITY

AUTO_LOAD = ["binary_sensor", "text_sensor", "output", "dcf77_common"]

dcf77_tx_ns = cg.esphome_ns.namespace("dcf77_transmitter")
Dcf77Transmitter = dcf77_tx_ns.class_("Dcf77Transmitter", cg.Component)

CONF_CARRIER = "carrier"
CONF_TX_ACTIVE = "tx_active"
CONF_TX_TIME = "tx_time"
CONF_MARK_AMPLITUDE = "mark_amplitude"
CONF_DISPLAY_UTC_OFFSET = "display_utc_offset"
CONF_DISPLAY_LABEL = "display_label"

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(Dcf77Transmitter),
            cv.Required(CONF_CARRIER): cv.use_id(output.FloatOutput),
            cv.Optional(CONF_MARK_AMPLITUDE, default=15.0): cv.float_range(
                min=0.0, max=100.0
            ),
            cv.Optional(CONF_DISPLAY_UTC_OFFSET, default=3): cv.int_range(
                min=-12, max=14
            ),
            cv.Optional(CONF_DISPLAY_LABEL, default="MSK"): cv.string,
            cv.Optional(CONF_TX_ACTIVE): binary_sensor.binary_sensor_schema(
                device_class=DEVICE_CLASS_CONNECTIVITY,
            ),
            cv.Optional(CONF_TX_TIME): text_sensor.text_sensor_schema(
                icon="mdi:radio-tower",
            ),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    carrier = await cg.get_variable(config[CONF_CARRIER])
    cg.add(var.set_carrier(carrier))
    cg.add(
        var.set_mark_level(
            math.asin(config[CONF_MARK_AMPLITUDE] / 100.0) / math.pi
        )
    )
    cg.add(var.set_display_offset(config[CONF_DISPLAY_UTC_OFFSET]))
    cg.add(var.set_display_label(config[CONF_DISPLAY_LABEL]))
    if CONF_TX_ACTIVE in config:
        s = await binary_sensor.new_binary_sensor(config[CONF_TX_ACTIVE])
        cg.add(var.set_tx_active_sensor(s))
    if CONF_TX_TIME in config:
        s = await text_sensor.new_text_sensor(config[CONF_TX_TIME])
        cg.add(var.set_tx_time_sensor(s))
