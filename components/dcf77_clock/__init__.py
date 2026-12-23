import esphome.codegen as cg
import esphome.config_validation as cv
from esphome import pins
from esphome.components import i2c, sensor, text_sensor
from esphome.const import (
    CONF_ID,
    CONF_TEMPERATURE,
    DEVICE_CLASS_TEMPERATURE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_CELSIUS,
)

DEPENDENCIES = ["i2c"]
AUTO_LOAD = ["sensor", "text_sensor", "dcf77_common"]

dcf77_clock_ns = cg.esphome_ns.namespace("dcf77_clock")
Dcf77Clock = dcf77_clock_ns.class_("Dcf77Clock", cg.Component, i2c.I2CDevice)

CONF_SQW_PIN = "sqw_pin"
CONF_SYNC_INTERVAL = "sync_interval"
CONF_DCF_PRIORITY = "dcf_priority_minutes"
CONF_DISPLAY_UTC_OFFSET = "display_utc_offset"
CONF_DISPLAY_LABEL = "display_label"
CONF_RTC_TIME = "rtc_time"
CONF_RTC_DRIFT = "rtc_drift"
CONF_TIME_SOURCE = "time_source"
CONF_TIME_AUTHORITY = "time_authority"
CONF_DCF_AGE = "dcf_age"
CONF_NTP_AGE = "ntp_age"
CONF_NTP_BLOCKED = "ntp_blocked"
CONF_DCF_OFFSET = "dcf_offset"
CONF_DCF_OFFSET_AVG = "dcf_offset_avg"
CONF_DCF_DELAY = "dcf_delay"
CONF_SQW_LATENCY = "sqw_latency"
CONF_SQW_SKIPPED = "sqw_skipped"
CONF_RTC_WRITE_PHASE = "rtc_write_phase"

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(Dcf77Clock),
            # SQW открыто-дреновый, схема включает подтяжку по умолчанию
            cv.Optional(CONF_SQW_PIN): pins.gpio_input_pullup_pin_schema,
            cv.Optional(CONF_SYNC_INTERVAL, default=60): cv.int_range(min=1, max=3600),
            cv.Optional(CONF_DCF_PRIORITY, default=0): cv.int_range(min=0, max=1440),
            cv.Optional(CONF_DISPLAY_UTC_OFFSET, default=3): cv.int_range(
                min=-12, max=14
            ),
            cv.Optional(CONF_DISPLAY_LABEL, default="MSK"): cv.string,
            cv.Optional(CONF_RTC_TIME): text_sensor.text_sensor_schema(
                icon="mdi:clock-outline",
            ),
            cv.Optional(CONF_RTC_DRIFT): sensor.sensor_schema(
                unit_of_measurement="s",
                accuracy_decimals=3,
                state_class=STATE_CLASS_MEASUREMENT,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
                icon="mdi:compare-horizontal",
            ),
            cv.Optional(CONF_TIME_SOURCE): text_sensor.text_sensor_schema(
                icon="mdi:source-branch",
            ),
            cv.Optional(CONF_TIME_AUTHORITY): text_sensor.text_sensor_schema(
                icon="mdi:clock-check-outline",
            ),
            cv.Optional(CONF_DCF_AGE): sensor.sensor_schema(
                unit_of_measurement="min",
                accuracy_decimals=0,
                state_class=STATE_CLASS_MEASUREMENT,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
                icon="mdi:antenna",
            ),
            cv.Optional(CONF_NTP_AGE): sensor.sensor_schema(
                unit_of_measurement="min",
                accuracy_decimals=0,
                state_class=STATE_CLASS_MEASUREMENT,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
                icon="mdi:web",
            ),
            cv.Optional(CONF_NTP_BLOCKED): sensor.sensor_schema(
                unit_of_measurement="times",
                accuracy_decimals=0,
                state_class=STATE_CLASS_TOTAL_INCREASING,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
                icon="mdi:cancel",
            ),
            cv.Optional(CONF_DCF_OFFSET): sensor.sensor_schema(
                unit_of_measurement="s",
                accuracy_decimals=3,
                state_class=STATE_CLASS_MEASUREMENT,
                icon="mdi:delta",
            ),
            cv.Optional(CONF_DCF_OFFSET_AVG): sensor.sensor_schema(
                unit_of_measurement="s",
                accuracy_decimals=3,
                state_class=STATE_CLASS_MEASUREMENT,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
                icon="mdi:sigma",
            ),
            cv.Optional(CONF_DCF_DELAY): sensor.sensor_schema(
                unit_of_measurement="ms",
                accuracy_decimals=1,
                state_class=STATE_CLASS_MEASUREMENT,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
                icon="mdi:timer-outline",
            ),
            cv.Optional(CONF_SQW_LATENCY): sensor.sensor_schema(
                unit_of_measurement="ms",
                accuracy_decimals=1,
                state_class=STATE_CLASS_MEASUREMENT,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
                icon="mdi:timer-sand",
            ),
            cv.Optional(CONF_SQW_SKIPPED): sensor.sensor_schema(
                unit_of_measurement="edges",
                accuracy_decimals=0,
                state_class=STATE_CLASS_TOTAL_INCREASING,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
                icon="mdi:filter-remove-outline",
            ),
            cv.Optional(CONF_RTC_WRITE_PHASE): sensor.sensor_schema(
                unit_of_measurement="ms",
                accuracy_decimals=1,
                state_class=STATE_CLASS_MEASUREMENT,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
                icon="mdi:crosshairs",
            ),
            cv.Optional(CONF_TEMPERATURE): sensor.sensor_schema(
                unit_of_measurement=UNIT_CELSIUS,
                accuracy_decimals=2,
                device_class=DEVICE_CLASS_TEMPERATURE,
                state_class=STATE_CLASS_MEASUREMENT,
            ),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(i2c.i2c_device_schema(0x68))
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await i2c.register_i2c_device(var, config)
    if CONF_SQW_PIN in config:
        pin = await cg.gpio_pin_expression(config[CONF_SQW_PIN])
        cg.add(var.set_sqw_pin(pin))
    cg.add(var.set_sync_interval(config[CONF_SYNC_INTERVAL]))
    cg.add(var.set_dcf_priority(config[CONF_DCF_PRIORITY]))
    cg.add(var.set_display_offset(config[CONF_DISPLAY_UTC_OFFSET]))
    cg.add(var.set_display_label(config[CONF_DISPLAY_LABEL]))
    if CONF_RTC_TIME in config:
        s = await text_sensor.new_text_sensor(config[CONF_RTC_TIME])
        cg.add(var.set_rtc_time_sensor(s))
    if CONF_RTC_DRIFT in config:
        s = await sensor.new_sensor(config[CONF_RTC_DRIFT])
        cg.add(var.set_rtc_drift_sensor(s))
    if CONF_TIME_SOURCE in config:
        s = await text_sensor.new_text_sensor(config[CONF_TIME_SOURCE])
        cg.add(var.set_time_source_sensor(s))
    if CONF_TIME_AUTHORITY in config:
        s = await text_sensor.new_text_sensor(config[CONF_TIME_AUTHORITY])
        cg.add(var.set_time_authority_sensor(s))
    if CONF_DCF_AGE in config:
        s = await sensor.new_sensor(config[CONF_DCF_AGE])
        cg.add(var.set_dcf_age_sensor(s))
    if CONF_NTP_AGE in config:
        s = await sensor.new_sensor(config[CONF_NTP_AGE])
        cg.add(var.set_ntp_age_sensor(s))
    if CONF_NTP_BLOCKED in config:
        s = await sensor.new_sensor(config[CONF_NTP_BLOCKED])
        cg.add(var.set_ntp_blocked_sensor(s))
    if CONF_DCF_OFFSET in config:
        s = await sensor.new_sensor(config[CONF_DCF_OFFSET])
        cg.add(var.set_dcf_offset_sensor(s))
    if CONF_DCF_OFFSET_AVG in config:
        s = await sensor.new_sensor(config[CONF_DCF_OFFSET_AVG])
        cg.add(var.set_dcf_offset_avg_sensor(s))
    if CONF_DCF_DELAY in config:
        s = await sensor.new_sensor(config[CONF_DCF_DELAY])
        cg.add(var.set_dcf_delay_sensor(s))
    if CONF_SQW_LATENCY in config:
        s = await sensor.new_sensor(config[CONF_SQW_LATENCY])
        cg.add(var.set_sqw_latency_sensor(s))
    if CONF_SQW_SKIPPED in config:
        s = await sensor.new_sensor(config[CONF_SQW_SKIPPED])
        cg.add(var.set_sqw_skipped_sensor(s))
    if CONF_RTC_WRITE_PHASE in config:
        s = await sensor.new_sensor(config[CONF_RTC_WRITE_PHASE])
        cg.add(var.set_rtc_write_phase_sensor(s))
    if CONF_TEMPERATURE in config:
        s = await sensor.new_sensor(config[CONF_TEMPERATURE])
        cg.add(var.set_temperature_sensor(s))
