import json
from pathlib import Path

import pytest

from pyxcp_appgen import utils, v2
from pyxcp_appgen.main import AppGenerator, TEMPLATES_DIR
from pyxcp_appgen.renderer import Renderer


def _stub_symbols(generator, monkeypatch):
    generator.elf_file.parent.mkdir(parents=True, exist_ok=True)
    generator.elf_file.write_bytes(b"binary")
    lookup = lambda path, names: {name: 0x1234 for name in names}
    monkeypatch.setattr(utils, "load_symbol_addresses_from_pe", lookup)
    monkeypatch.setattr(utils, "load_symbol_addresses_from_elf", lookup)


@pytest.mark.parametrize(
    ("block", "expected"),
    [
        ({}, ()),
        ({"slave": True}, ("SLAVE",)),
        ({"master": {"max_bs": 2, "min_st": 3}}, ("MASTER 0x2 0x3",)),
        ({"slave": True, "master": {"max_bs": 2}}, ("SLAVE", "MASTER 0x2 0x0")),
    ],
)
def test_block_mode_and_events_match_generated_config(tmp_path, monkeypatch, block, expected):
    document = {
        "name": "if_data",
        "target": "pc",
        "optional_commands": ["GET_ID", "DOWNLOAD_NEXT"],
        "protocol": {
            "max_cto": 32, "max_dto": 48,
            "block_mode": block,
            "seed_and_key_external_function": "SeedNKeyXcp.dll",
        },
        "groups": [
            {"name": "later_event", "event": 2, "interval_ms": 1000},
            {"name": "first", "event": 0, "interval_ms": 0},
        ],
    }
    model_path = tmp_path / "model.json"
    model_path.write_text(json.dumps(document), encoding="utf-8")
    generator = AppGenerator(str(model_path))
    generator.generate()
    _stub_symbols(generator, monkeypatch)
    generator.create_a2l_artifacts()

    output = generator.output_path
    text = (output / "if_data.a2l").read_text(encoding="utf-8")
    config = (output / "xcp_config.h").read_text(encoding="utf-8")
    source = (output / "application.cpp").read_text(encoding="utf-8")
    protocol = text.split("/begin PROTOCOL_LAYER", 1)[1].split("/end PROTOCOL_LAYER", 1)[0]
    assert ('COMMUNICATION_MODE_SUPPORTED BLOCK' in protocol) == bool(expected)
    for token in expected:
        assert token in protocol
    assert protocol.count("OPTIONAL_CMD DOWNLOAD_NEXT") == 1
    assert 'SEED_AND_KEY_EXTERNAL_FUNCTION "SeedNKeyXcp.dll"' in protocol
    assert "0x20 0x30 BYTE_ORDER_MSB_LAST" in protocol
    assert "#define XCP_MAX_CTO    32" in config
    assert "#define XCP_MAX_DTO    48" in config
    assert "#define XCP_DAQ_MAX_EVENT_CHANNEL    3" in config
    assert ("#define XCP_ENABLE_MASTER_BLOCKMODE    XCP_ON" in config) == bool(block.get("master", {}).get("max_bs"))
    assert ("#define XCP_ENABLE_SLAVE_BLOCKMODE    XCP_ON" in config) == block.get("slave", False)
    daq = text.split("/begin DAQ\n", 1)[1].split("/end DAQ", 1)[0]
    assert "DYNAMIC 0 3 0" in daq
    assert "IDENTIFICATION_FIELD_TYPE_ABSOLUTE" in daq
    assert "GRANULARITY_ODT_ENTRY_SIZE_DAQ_BYTE 0x2f" in daq
    assert 'EVENT "later_event" "later_ev"\n            2 DAQ 1 100 7 0' in daq
    assert 'EVENT "first" "first"\n            0 DAQ 1 0 6 0' in daq
    assert source.index('EVENT("first"') < source.index('EVENT("", 0') < source.index('EVENT("later_event"')
    assert "XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_10MS, 100" in source
    assert "/begin XCP_ON_UDP_IP" not in text
    assert "BYTE_ORDER MSB_LAST" in text


def test_block_mode_implicitly_enables_download_next(tmp_path, monkeypatch):
    document = {
        "name": "implicit", "target": "pc", "optional_commands": ["GET_ID"],
        "protocol": {"block_mode": {"master": {"max_bs": 4}}},
    }
    path = tmp_path / "model.json"
    path.write_text(json.dumps(document), encoding="utf-8")
    generator = AppGenerator(str(path))
    _stub_symbols(generator, monkeypatch)
    generator.create_a2l_artifacts()
    assert "#define XCP_ENABLE_DOWNLOAD_NEXT    XCP_ON" in generator.xcp_config_file.read_text(encoding="utf-8")
    assert "OPTIONAL_CMD DOWNLOAD_NEXT" in generator.a2l_file.read_text(encoding="utf-8")


def test_can_packet_sizes_and_transport_match_firmware(tmp_path):
    model = v2.normalize_v2({"name": "can", "transport": "CAN", "optional_commands": []})
    output = tmp_path / "can.a2l"
    Renderer(TEMPLATES_DIR, model, {"measurement": 0x1234}).render_a2l(output)
    text = output.read_text(encoding="utf-8")
    assert "0x8 0x8 BYTE_ORDER_MSB_LAST" in text
    assert "GRANULARITY_ODT_ENTRY_SIZE_DAQ_BYTE 0x7" in text
    assert "CAN_ID_MASTER 0x300" in text
    assert "CAN_ID_SLAVE 0x301" in text
    assert "XCP_ON_UDP_IP" not in text


@pytest.mark.parametrize(
    "protocol",
    [
        {"block_mode": []},
        {"block_mode": {"slave": 1}},
        {"block_mode": {"master": {"max_bs": 256}}},
        {"block_mode": {"master": {"min_st": -1}}},
        {"seed_and_key_external_function": ""},
        {"seed_and_key_external_function": 4},
        {"max_dto": 65532},
    ],
)
def test_invalid_protocol_is_rejected(protocol):
    with pytest.raises((TypeError, ValueError), match="protocol"):
        utils.normalize_protocol(protocol)


@pytest.mark.parametrize("event,interval", [(255, 10), (-1, 10), (True, 10), (0, 256), (0, 255001)])
def test_invalid_event_encoding_is_rejected(event, interval):
    with pytest.raises(ValueError):
        v2.normalize_v2({"groups": [{"name": "bad", "event": event, "interval_ms": interval}]})


def test_protocol_normalization_does_not_mutate_input():
    original = {"block_mode": {"master": {"max_bs": 4}}}
    assert utils.normalize_protocol(original)["block_mode"]["master"] == {"max_bs": 4, "min_st": 0}
    assert original == {"block_mode": {"master": {"max_bs": 4}}}


def test_large_ethernet_dto_and_sxi_length_limit(tmp_path):
    protocol = {"max_cto": 255, "max_dto": 1500}
    model = v2.normalize_v2({"name": "large_dto", "target": "pc", "protocol": protocol})
    output = tmp_path / "large_dto.a2l"
    Renderer(TEMPLATES_DIR, model, {"measurement": 0x1234}).render_a2l(output)
    text = output.read_text(encoding="utf-8")
    assert "0xff 0x5dc BYTE_ORDER_MSB_LAST" in text
    assert "GRANULARITY_ODT_ENTRY_SIZE_DAQ_BYTE 0xdb" in text
    with pytest.raises(ValueError, match="SXI byte-length header"):
        utils.protocol_packet_sizes(model["protocol"], "SXI")


def test_automatic_event_number_reserves_later_explicit_numbers():
    model = v2.normalize_v2({
        "groups": [{"name": "automatic"}, {"name": "explicit", "event": 0}],
    })
    assert [group["event"] for group in model["groups"]] == [1, 0]


@pytest.mark.parametrize(
    ("target", "framework", "output_file"),
    [
        ("pico", None, "main.c"),
        ("esp32", "platformio", Path("src") / "main.cpp"),
        ("esp32", "esp_idf", Path("main") / "application.c"),
    ],
)
def test_embedded_event_tables_use_channel_numbers(tmp_path, target, framework, output_file):
    document = {
        "name": "embedded", "target": target,
        "groups": [{"name": "later", "event": 2, "interval_ms": 1000}],
    }
    if framework:
        document["framework"] = framework
    model = v2.normalize_v2(document)
    renderer = Renderer(TEMPLATES_DIR, model, {})
    if target == "pico":
        renderer.render_pico_project(tmp_path)
    elif framework == "platformio":
        renderer.render_esp32_platformio_project(tmp_path)
    else:
        renderer.render_esp32_idf_project(tmp_path)
    text = (tmp_path / output_file).read_text(encoding="utf-8")
    assert text.count('XCP_DAQ_DEFINE_EVENT("", 0') == 2
    assert 'XCP_DAQ_DEFINE_EVENT("later"' in text
    assert "XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_10MS, 100" in text


def test_a2l_refreshes_when_model_changes_without_new_elf(tmp_path, monkeypatch):
    path = tmp_path / "model.json"
    model = {"name": "embedded", "target": "arduino", "protocol": {}}
    path.write_text(json.dumps(model), encoding="utf-8")
    monkeypatch.setattr(utils, "load_symbol_addresses_from_elf", lambda path, names: {name: 0x1234 for name in names})
    generator = AppGenerator(str(path), select_board=False, prepare_files=False)
    generator.elf_file.parent.mkdir(parents=True)
    generator.elf_file.write_bytes(b"ELF placeholder")
    generator.create_a2l_artifacts()
    generator.state.save()
    assert "SEED_AND_KEY_EXTERNAL_FUNCTION" not in generator.a2l_file.read_text(encoding="utf-8")

    model["protocol"]["seed_and_key_external_function"] = "new.dll"
    path.write_text(json.dumps(model), encoding="utf-8")
    updated = AppGenerator(str(path), select_board=False, prepare_files=False)
    updated.create_a2l_artifacts()
    assert 'SEED_AND_KEY_EXTERNAL_FUNCTION "new.dll"' in updated.a2l_file.read_text(encoding="utf-8")


def test_existing_config_is_refreshed_after_generator_update(tmp_path):
    path = tmp_path / "model.json"
    path.write_text(json.dumps({"name": "legacy", "target": "pc"}), encoding="utf-8")
    generator = AppGenerator(str(path))
    generator.xcp_config_file.write_text("old config", encoding="utf-8")
    generator.state.state.pop("last_xcp_config_inputs")
    generator.state.save()

    updated = AppGenerator(str(path))
    assert "#define XCP_MAX_CTO    64" in updated.xcp_config_file.read_text(encoding="utf-8")
