"""SH01 filament dryer: I2C slave for the SmartSovol HC32 firmware.

One `smartsovol:` block creates every entity. Their names are the REST paths
that clients (the Moonraker plugin) use, so renaming one breaks those clients.
"""

from pathlib import Path
import struct
import zlib

import esphome.codegen as cg
from esphome import external_files, pins
from esphome.components import (
    binary_sensor,
    button,
    esp32,
    number,
    select,
    sensor,
    switch,
    text,
    text_sensor,
    update,
)
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_DISABLED_BY_DEFAULT,
    CONF_NAME,
    DEVICE_CLASS_CONNECTIVITY,
    DEVICE_CLASS_DURATION,
    DEVICE_CLASS_HEAT,
    DEVICE_CLASS_HUMIDITY,
    DEVICE_CLASS_RUNNING,
    DEVICE_CLASS_TEMPERATURE,
    ENTITY_CATEGORY_CONFIG,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    UNIT_CELSIUS,
    UNIT_MINUTE,
    UNIT_PERCENT,
)
from esphome.core import CORE
import esphome.final_validate as fv

AUTO_LOAD = [
    "binary_sensor",
    "button",
    "number",
    "select",
    "sensor",
    "switch",
    "text",
    "text_sensor",
    "update",
]

# sh01_remote.h is shared with the HC32 firmware and stays at the repo root.
# A git external_components source clones the whole repo, so this works there too.
PROTOCOL_DIR = Path(__file__).resolve().parents[3] / "protocol"

DOMAIN = "smartsovol"
CONF_SDA = "sda"
CONF_SCL = "scl"
CONF_DRYER_FIRMWARE_FILE = "dryer_firmware_file"
CONF_IMAGE_ID = "dryer_image_id"

# protocol/sh01_boot.h
APP_MAX = 0x5600
INFO_OFFSET = 0xC0
INFO_MAGIC = 0x57465353  # "SSFW"

ns = cg.esphome_ns.namespace("smartsovol")
SmartSovol = ns.class_("SmartSovol", cg.Component)
DryingSwitch = ns.class_("DryingSwitch", switch.Switch)
LiveNumber = ns.class_("LiveNumber", number.Number)
ProfileNumber = ns.class_("ProfileNumber", number.Number)
ProfileSelect = ns.class_("ProfileSelect", select.Select)
CancelUpdateButton = ns.class_("CancelUpdateButton", button.Button)
DryerFirmwareUpdate = ns.class_("DryerFirmwareUpdate", update.UpdateEntity)
UpdateCodeText = ns.class_("UpdateCodeText", text.Text)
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



def load_dryer_image(path):
    """The HC32 app binary as (bytes, CRC-32, major, minor); cv.Invalid if unusable."""
    try:
        data = Path(path).read_bytes()
    except OSError as err:
        raise cv.Invalid(
            f"Can't read the dryer firmware {path}: {err.strerror}. "
            "Build it first: make -C firmware/hc32 app"
        ) from err
    if not INFO_OFFSET + 8 <= len(data) <= APP_MAX:
        raise cv.Invalid(
            f"Dryer firmware {path} is {len(data)} bytes; it must be {INFO_OFFSET + 8}..{APP_MAX}"
        )
    magic, major, minor = struct.unpack_from("<IBB", data, INFO_OFFSET)
    if magic != INFO_MAGIC:
        raise cv.Invalid(
            f"Dryer firmware {path} has no SmartSovol app info (\"SSFW\") at 0x{INFO_OFFSET:X}. "
            "Use the application binary (sovol_sh01_app.bin), not the full or stock image"
        )
    return data, zlib.crc32(data), major, minor


def _dryer_firmware_file(value):
    value = cv.string(value)
    if value.startswith("http://"):
        # Nothing authenticates the download: the image check only catches
        # the wrong file.
        raise cv.Invalid("dryer_firmware_file must be an https:// URL or a path")
    if value.startswith("https://"):
        # A release asset, for configs without a checkout. Cached; offline
        # builds reuse the last download.
        path = external_files.compute_local_file_path(DOMAIN, cv.url(value))
        external_files.download_content(value, path)
    else:
        path = CORE.relative_config_path(value).resolve()
    load_dryer_image(path)
    return str(path)


def _entity(key, name, schema, **defaults):
    return {cv.Optional(key, default={CONF_NAME: name, **defaults}): schema}


def _schema():
    schema = {
        cv.GenerateID(): cv.declare_id(SmartSovol),
        cv.Required(CONF_SDA): pins.internal_gpio_output_pin_number,
        cv.Required(CONF_SCL): pins.internal_gpio_output_pin_number,
        # The HC32 app binary to offer the dryer: a path relative to this YAML
        # file, or an https:// URL such as a release's sovol_sh01_app.bin.
        cv.Optional(CONF_DRYER_FIRMWARE_FILE): _dryer_firmware_file,
        cv.GenerateID(CONF_IMAGE_ID): cv.declare_id(cg.uint8),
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
    # The update entities below exist only with dryer_firmware_file.
    schema |= _entity(
        "dryer_firmware_update",
        "Dryer firmware",
        update.update_schema(DryerFirmwareUpdate, device_class="firmware"),
    )
    # Used only during an update, so kept off the device's Controls list. The
    # status is also in the update's notes and progress, so it starts disabled.
    schema |= _entity(
        "dryer_update",
        "Dryer update",
        text_sensor.text_sensor_schema(icon="mdi:update", entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
        **{CONF_DISABLED_BY_DEFAULT: True},
    )
    schema |= _entity(
        "cancel_dryer_update",
        "Cancel dryer update",
        button.button_schema(CancelUpdateButton, icon="mdi:update", entity_category=ENTITY_CATEGORY_CONFIG),
    )
    schema |= _entity(
        "dryer_update_code",
        "Dryer update code",
        text.text_schema(UpdateCodeText, icon="mdi:numeric", mode="TEXT", entity_category=ENTITY_CATEGORY_CONFIG),
    )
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

    if CONF_DRYER_FIRMWARE_FILE in config:
        await _update_to_code(var, config)


async def _update_to_code(var, config):
    data, crc, major, minor = load_dryer_image(config[CONF_DRYER_FIRMWARE_FILE])
    image = cg.progmem_array(config[CONF_IMAGE_ID], list(data))
    cg.add(var.set_dryer_image(image, len(data), crc, major, minor))

    firmware = await update.new_update(config["dryer_firmware_update"])
    await cg.register_parented(firmware, var)
    cg.add(var.set_dryer_firmware_update(firmware))
    status = await text_sensor.new_text_sensor(config["dryer_update"])
    cg.add(var.set_dryer_update_text_sensor(status))
    cancel = await button.new_button(config["cancel_dryer_update"])
    await cg.register_parented(cancel, var)
    # Empty is allowed: the entity clears itself after each code.
    code = await text.new_text(
        config["dryer_update_code"], min_length=0, max_length=4, pattern="[0-9]{4}"
    )
    await cg.register_parented(code, var)
