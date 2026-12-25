"""SH01 filament dryer: I2C slave for the SmartSovol HC32 firmware.

One `smartsovol:` block creates every entity. Their names are the REST paths
that clients (the Moonraker plugin) use, so renaming one breaks those clients.
"""

from pathlib import Path

import esphome.codegen as cg
from esphome import pins
from esphome.components import (
    binary_sensor,
    esp32,
    number,
    select,
    sensor,
    switch,
    text_sensor,
)
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_NAME,
    DEVICE_CLASS_CONNECTIVITY,
    DEVICE_CLASS_DURATION,
    DEVICE_CLASS_HEAT,
    DEVICE_CLASS_HUMIDITY,
    DEVICE_CLASS_RUNNING,
    DEVICE_CLASS_TEMPERATURE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    UNIT_CELSIUS,
    UNIT_MINUTE,
    UNIT_PERCENT,
)
import esphome.final_validate as fv

AUTO_LOAD = [
    "binary_sensor",
    "number",
    "select",
    "sensor",
    "switch",
    "text_sensor",
]

# sh01_remote.h is shared with the HC32 firmware and stays at the repo root.
# A git external_components source clones the whole repo, so this works there too.
PROTOCOL_DIR = Path(__file__).resolve().parents[3] / "protocol"

CONF_SDA = "sda"
CONF_SCL = "scl"

ns = cg.esphome_ns.namespace("smartsovol")
SmartSovol = ns.class_("SmartSovol", cg.Component)
DryingSwitch = ns.class_("DryingSwitch", switch.Switch)
LiveNumber = ns.class_("LiveNumber", number.Number)
ProfileNumber = ns.class_("ProfileNumber", number.Number)
ProfileSelect = ns.class_("ProfileSelect", select.Select)
op = cg.global_ns.enum("sh01r_op_t")

# The start profiles the dryer supports (docs/REMOTE_HC32.md).
DURATIONS = [f"{h} h" for h in (1, 2, 3, 4, 5, 6, 8, 10, 12, 18, 24, 32, 48, 72, 96)]

# key: (name, min, max, step, unit)
PROFILE_NUMBERS = {
    "start_temperature": ("Start temperature", 40, 70, 5, UNIT_CELSIUS),
    "start_fan": ("Start fan", 10, 100, 10, UNIT_PERCENT),
}
# key: (name, min, max, step, unit, op)
LIVE_NUMBERS = {
    "target_temperature": ("Target temperature", 40, 70, 5, UNIT_CELSIUS, "SH01R_OP_SET_TEMP"),
    "fan_speed": ("Fan speed", 10, 100, 10, UNIT_PERCENT, "SH01R_OP_SET_FAN"),
    "remaining_time": ("Remaining time", 1, 5760, 1, UNIT_MINUTE, "SH01R_OP_SET_REMAINING"),
}
# key: (name, schema options)
SENSORS = {
    "chamber_temperature": (
        "Chamber temperature",
        dict(unit_of_measurement=UNIT_CELSIUS, accuracy_decimals=1,
             device_class=DEVICE_CLASS_TEMPERATURE, state_class=STATE_CLASS_MEASUREMENT),
    ),
    "humidity": (
        "Humidity",
        dict(unit_of_measurement=UNIT_PERCENT, accuracy_decimals=1,
             device_class=DEVICE_CLASS_HUMIDITY, state_class=STATE_CLASS_MEASUREMENT),
    ),
    "total_time": (
        "Total time",
        dict(unit_of_measurement=UNIT_MINUTE, accuracy_decimals=0,
             device_class=DEVICE_CLASS_DURATION),
    ),
    "error_code": (
        "Error code",
        dict(accuracy_decimals=0, entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    ),
    "plate_ntc": (
        "Plate NTC",
        dict(accuracy_decimals=1, state_class=STATE_CLASS_MEASUREMENT,
             entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    ),
}
BINARY_SENSORS = {
    "dryer_online": ("Dryer online", DEVICE_CLASS_CONNECTIVITY),
    "heater": ("Heater", DEVICE_CLASS_HEAT),
    "fan_running": ("Fan running", DEVICE_CLASS_RUNNING),
}
TEXT_SENSORS = {
    "state": ("State", {}),
    "last_command": ("Last command", {}),
    "dryer_firmware": ("Dryer firmware", dict(entity_category=ENTITY_CATEGORY_DIAGNOSTIC)),
}


def _entity(key, name, schema):
    return {cv.Optional(key, default={CONF_NAME: name}): schema}


def _schema():
    schema = {
        cv.GenerateID(): cv.declare_id(SmartSovol),
        cv.Required(CONF_SDA): pins.internal_gpio_output_pin_number,
        cv.Required(CONF_SCL): pins.internal_gpio_output_pin_number,
        # DISABLED: restoring a switch state at boot would send START or STOP.
        **_entity(
            "drying",
            "Drying",
            switch.switch_schema(DryingSwitch, default_restore_mode="DISABLED", icon="mdi:tumble-dryer"),
        ),
        **_entity("start_duration", "Start duration", select.select_schema(ProfileSelect)),
    }
    for key, (name, *_, unit) in PROFILE_NUMBERS.items():
        schema |= _entity(key, name, number.number_schema(ProfileNumber, unit_of_measurement=unit))
    for key, (name, _, _, _, unit, _) in LIVE_NUMBERS.items():
        schema |= _entity(key, name, number.number_schema(LiveNumber, unit_of_measurement=unit))
    for key, (name, options) in SENSORS.items():
        schema |= _entity(key, name, sensor.sensor_schema(**options))
    for key, (name, device_class) in BINARY_SENSORS.items():
        schema |= _entity(key, name, binary_sensor.binary_sensor_schema(device_class=device_class))
    for key, (name, options) in TEXT_SENSORS.items():
        schema |= _entity(key, name, text_sensor.text_sensor_schema(**options))
    return cv.Schema(schema).extend(cv.COMPONENT_SCHEMA)


CONFIG_SCHEMA = cv.All(_schema(), cv.only_on_esp32, cv.only_with_framework("esp-idf"))


def _final_validate(config):
    if "i2c" in fv.full_config.get():
        raise cv.Invalid(
            "smartsovol uses I2C controller 0 as a slave and can't share it with 'i2c:'"
        )
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    esp32.include_builtin_idf_component("esp_driver_i2c")
    # Native ESP-IDF builds ignore -I build flags.
    esp32.add_src_cmake(
        f'target_include_directories(${{COMPONENT_LIB}} PRIVATE "{PROTOCOL_DIR.as_posix()}")'
    )

    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_pins(config[CONF_SDA], config[CONF_SCL]))

    drying = await switch.new_switch(config["drying"])
    await cg.register_parented(drying, var)
    cg.add(var.set_drying_switch(drying))

    duration = await select.new_select(config["start_duration"], options=DURATIONS)
    cg.add(var.set_start_duration_select(duration))

    for key, (_, low, high, step, _) in PROFILE_NUMBERS.items():
        entity = await number.new_number(config[key], min_value=low, max_value=high, step=step)
        cg.add(getattr(var, f"set_{key}_number")(entity))

    for key, (_, low, high, step, _, op_name) in LIVE_NUMBERS.items():
        entity = await number.new_number(config[key], min_value=low, max_value=high, step=step)
        await cg.register_parented(entity, var)
        cg.add(entity.set_op(getattr(op, op_name)))
        cg.add(getattr(var, f"set_{key}_number")(entity))

    for key in SENSORS:
        entity = await sensor.new_sensor(config[key])
        cg.add(getattr(var, f"set_{key}_sensor")(entity))
    for key in BINARY_SENSORS:
        entity = await binary_sensor.new_binary_sensor(config[key])
        cg.add(getattr(var, f"set_{key}_binary_sensor")(entity))
    for key in TEXT_SENSORS:
        entity = await text_sensor.new_text_sensor(config[key])
        cg.add(getattr(var, f"set_{key}_text_sensor")(entity))
