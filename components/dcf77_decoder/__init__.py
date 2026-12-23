import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import binary_sensor, sensor, text_sensor
from esphome.const import (
    CONF_ID,
    CONF_PIN,
    CONF_INVERTED,
    DEVICE_CLASS_CONNECTIVITY,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_TOTAL_INCREASING,
)

AUTO_LOAD = ["binary_sensor", "sensor", "text_sensor"]

dcf77_decoder_ns = cg.esphome_ns.namespace("dcf77_decoder")
Dcf77Decoder = dcf77_decoder_ns.class_("Dcf77Decoder", cg.Component)

CONF_FRAME_VALID = "frame_valid"
CONF_VALID_FRAMES = "valid_frames"
CONF_INVALID_FRAMES = "invalid_frames"
CONF_TIME_TEXT = "time_text"

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(Dcf77Decoder),
            cv.Required(CONF_PIN): cv.int_range(min=0, max=39),
            cv.Optional(CONF_INVERTED, default=False): cv.boolean,
            cv.Optional(CONF_FRAME_VALID): binary_sensor.binary_sensor_schema(
                device_class=DEVICE_CLASS_CONNECTIVITY,
            ),
            cv.Optional(CONF_VALID_FRAMES): sensor.sensor_schema(
                unit_of_measurement="frames",
                accuracy_decimals=0,
                state_class=STATE_CLASS_TOTAL_INCREASING,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            ),
            cv.Optional(CONF_INVALID_FRAMES): sensor.sensor_schema(
                unit_of_measurement="frames",
                accuracy_decimals=0,
                state_class=STATE_CLASS_TOTAL_INCREASING,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            ),
            cv.Optional(CONF_TIME_TEXT): text_sensor.text_sensor_schema(
                icon="mdi:clock-check-outline",
            ),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_pin(config[CONF_PIN]))
    cg.add(var.set_inverted(config[CONF_INVERTED]))
    if CONF_FRAME_VALID in config:
        s = await binary_sensor.new_binary_sensor(config[CONF_FRAME_VALID])
        cg.add(var.set_frame_valid_sensor(s))
    if CONF_VALID_FRAMES in config:
        s = await sensor.new_sensor(config[CONF_VALID_FRAMES])
        cg.add(var.set_valid_frames_sensor(s))
    if CONF_INVALID_FRAMES in config:
        s = await sensor.new_sensor(config[CONF_INVALID_FRAMES])
        cg.add(var.set_invalid_frames_sensor(s))
    if CONF_TIME_TEXT in config:
        s = await text_sensor.new_text_sensor(config[CONF_TIME_TEXT])
        cg.add(var.set_time_text_sensor(s))