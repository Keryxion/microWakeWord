import json
import zlib
from pathlib import Path

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import voice_kit
from esphome.const import CONF_ID
from esphome.core import HexInt

DEPENDENCIES = ["voice_kit"]
ns = cg.esphome_ns.namespace("xmos_wake")
BootModel = ns.class_("BootModel", cg.PollingComponent)
CONFIG_SCHEMA = cv.Schema({
    cv.GenerateID(): cv.declare_id(BootModel),
    cv.Required("voice_kit_id"): cv.use_id(voice_kit.VoiceKit),
    cv.GenerateID("binary_id"): cv.declare_id(cg.uint8),
}).extend(cv.polling_component_schema("10ms"))


async def to_code(config):
    root = Path(__file__).parent
    manifest = json.loads((root / "hey_arya.json").read_text())
    data = (root / manifest["model"]).read_bytes()
    binary = cg.progmem_array(config["binary_id"], [HexInt(x) for x in data])
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    kit = await cg.get_variable(config["voice_kit_id"])
    cg.add(var.configure(kit, binary, len(data), zlib.crc32(data),
                         round(manifest["micro"]["probability_cutoff"] * 65536),
                         manifest["micro"]["sliding_window_size"], manifest["label"]))
