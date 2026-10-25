"""ESPHome external component that turns an RP2040/RP2350 board into a HyperHDR AWA USB LED driver.

The protocol and its quirks are ported from awawa-dev/HyperSerialPico (MIT, (c) awawa-dev).
"""

import logging

import esphome.codegen as cg
from esphome.components.light.effects import register_addressable_effect
from esphome.components.light.types import AddressableLightEffect
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_NAME, PLATFORM_RP2
from esphome.core import ID
from esphome.cpp_generator import MockObj
import esphome.final_validate as fv
from esphome.types import ConfigType

CODEOWNERS = ["@pico-hyperhome"]

DOMAIN = "hyperhdr_awa"

_LOGGER = logging.getLogger(__name__)

CONF_IDLE_TIMEOUT = "idle_timeout"
CONF_MAX_BYTES_PER_LOOP = "max_bytes_per_loop"
CONF_SEND_STATISTICS = "send_statistics"
CONF_RGBW_CALIBRATION = "rgbw_calibration"
CONF_GAIN = "gain"
CONF_RED = "red"
CONF_GREEN = "green"
CONF_BLUE = "blue"

hyperhdr_awa_ns = cg.esphome_ns.namespace("hyperhdr_awa")
HyperHdrAwa = hyperhdr_awa_ns.class_("HyperHdrAwa", cg.Component)
HyperHdrAwaLightEffect = hyperhdr_awa_ns.class_(
    "HyperHdrAwaLightEffect", AddressableLightEffect
)

CALIBRATION_SCHEMA = cv.Schema(
    {
        cv.Optional(CONF_GAIN, default=255): cv.int_range(min=0, max=255),
        cv.Optional(CONF_RED, default=160): cv.int_range(min=0, max=255),
        cv.Optional(CONF_GREEN, default=160): cv.int_range(min=0, max=255),
        cv.Optional(CONF_BLUE, default=160): cv.int_range(min=0, max=255),
    }
)

CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(HyperHdrAwa),
            cv.Optional(
                CONF_IDLE_TIMEOUT, default="3s"
            ): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_SEND_STATISTICS, default=True): cv.boolean,
            cv.Optional(
                CONF_MAX_BYTES_PER_LOOP, default=2048
            ): cv.int_range(min=32, max=16384),
            cv.Optional(CONF_RGBW_CALIBRATION): CALIBRATION_SCHEMA,
        }
    ).extend(cv.COMPONENT_SCHEMA),
    cv.only_on([PLATFORM_RP2]),
)


async def to_code(config: ConfigType) -> None:
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    cg.add(var.set_idle_timeout(config[CONF_IDLE_TIMEOUT].total_milliseconds))
    cg.add(var.set_send_statistics(config[CONF_SEND_STATISTICS]))
    cg.add(var.set_max_bytes_per_loop(config[CONF_MAX_BYTES_PER_LOOP]))

    if calibration := config.get(CONF_RGBW_CALIBRATION):
        cg.add(
            var.set_initial_calibration(
                calibration[CONF_GAIN],
                calibration[CONF_RED],
                calibration[CONF_GREEN],
                calibration[CONF_BLUE],
            )
        )


@register_addressable_effect(
    "hyperhdr_awa",
    HyperHdrAwaLightEffect,
    "HyperHDR AWA",
    {},
)
async def hyperhdr_awa_effect_to_code(config: ConfigType, effect_id: ID) -> MockObj:
    return cg.new_Pvariable(effect_id, config[CONF_NAME])


def _final_validate_logger(config: ConfigType) -> ConfigType:
    """Warn when ESPHome logging competes with HyperHDR for the USB CDC port.

    Arduino-Pico's SerialUSB::write() busy-waits for up to one second while the host is not draining the
    port, and it holds the USB mutex meanwhile - available()/read() then return 0, so frame reception stops
    and HyperHDR starts dropping frames (it shows up as "LED0: FPS = 1.00" with thousands of drops).
    """

    logger_config = fv.full_config.get().get("logger")
    if logger_config is None:
        return config

    if logger_config.get("baud_rate", 115200) == 0:
        return config
    if "USB_CDC" not in str(logger_config.get("hardware_uart", "USB_CDC")):
        return config

    _LOGGER.warning(
        "hyperhdr_awa shares the USB CDC port with the ESPHome logger. Log writes can block the main loop "
        "for up to a second while USB is busy, which stalls frame reception and makes HyperHDR drop frames. "
        "Set 'logger: baud_rate: 0' to give HyperHDR exclusive use of the port."
    )
    return config


FINAL_VALIDATE_SCHEMA = _final_validate_logger
