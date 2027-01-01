import json
import logging

import pytest

from pyxcp_appgen import utils, v2
from pyxcp_appgen.main import AppGenerator
from pyxcp_appgen.model import PROTOCOL_DEFAULT
from pyxcp_appgen.renderer import Renderer


def _templates():
    import os
    from pyxcp_appgen import main as main_module
    return main_module.TEMPLATES_DIR


def test_v2_minimal_defaults():
    model = v2.load_and_normalize({}, "demo")
    assert model["name"] == "demo"
    assert model["target"] == "arduino"
    assert model["transport"] == "SXI"
    assert model["measurements"][0]["name"] == "measurement"
    assert model["groups"][0]["measurements"] == ["measurement"]
    assert model["groups"][0]["interval_ms"] == 10
    assert model["segments"] == []
    assert model["a2l"]["asap2_version"] == [1, 71]
    assert model["a2l"]["project_no"] == "DEMO"
    assert model["protocol"] == {
        "version": PROTOCOL_DEFAULT.version,
        "max_cto": PROTOCOL_DEFAULT.max_cto,
        "max_dto": PROTOCOL_DEFAULT.max_dto,
        "timeouts": PROTOCOL_DEFAULT.timeouts.as_dict(),
        "block_mode": {"slave": False, "master": {"max_bs": 0, "min_st": 0}},
    }


@pytest.mark.parametrize("legacy", [False, True])
def test_ethernet_round_trips_through_migration(legacy):
    ethernet = {
        "port": 12345, "driver": "ethernet", "wifi_ssid": "test",
        "wifi_password": 'quote"slash\\', "mac_address": "aa:bb:cc:dd:ee:ff",
    }
    document = {"ethernet": ethernet}
    if legacy:
        document["project"] = {"name": "legacy"}
    model = v2.load_and_normalize(document)
    assert model["ethernet"] == {**ethernet, "driver": "ETHERNET", "mac_address": "AA:BB:CC:DD:EE:FF"}
    assert v2.migrate_document(v2.migrate_document(document))["ethernet"] == model["ethernet"]


@pytest.mark.parametrize("ethernet", [
    [], {"port": 0}, {"port": 65536}, {"port": True}, {"driver": "invalid"},
    {"wifi_ssid": "bad\nname"}, {"wifi_password": None}, {"mac_address": "invalid"},
])
def test_invalid_ethernet_configuration_is_rejected(ethernet):
    with pytest.raises((TypeError, ValueError), match="ethernet"):
        v2.normalize_v2({"ethernet": ethernet})


@pytest.mark.parametrize("legacy", [False, True])
def test_protocol_survives_normalization_and_migration(legacy):
    protocol = {"version": 0x103, "max_cto": 8, "timeouts": {"t1": 123}}
    document = {"protocol": protocol}
    if legacy:
        document["project"] = {"name": "legacy"}

    canonical = v2.load_and_normalize(document)
    assert canonical["protocol"]["version"] == 0x103
    assert canonical["protocol"]["max_cto"] == 8
    assert canonical["protocol"]["max_dto"] == PROTOCOL_DEFAULT.max_dto
    assert canonical["protocol"]["timeouts"] == {
        **PROTOCOL_DEFAULT.timeouts.as_dict(), "t1": 123,
    }
    assert v2.migrate_document(document)["protocol"] == canonical["protocol"]
    assert v2.migrate_document(v2.migrate_document(document))["protocol"] == canonical["protocol"]


@pytest.mark.parametrize("legacy", [False, True])
@pytest.mark.parametrize("protocol", [[], "invalid", {"timeouts": []}, {"timeouts": None}])
def test_invalid_protocol_objects_rejected(legacy, protocol):
    document = {"protocol": protocol}
    if legacy:
        document["project"] = {}
    with pytest.raises(TypeError, match="protocol"):
        v2.load_and_normalize(document)


def test_v2_aliases_are_normalized():
    document = {
        "name": "alias_demo",
        "target": "pc",
        "transport": "ETH",
        "output_dir": "out/alias",
        "measurements": [
            {"id": "speed", "type": "float", "phys_unit": "km/h", "ecu_address": "0x20000000"},
        ],
        "characteristics": [{"id": "limit", "type": "uint16", "phys_unit": "N"}],
        "groups": [{
            "name": "sample",
            "event": 3,
            "interval": 20,  # legacy spelling accepted next to interval_ms
            "enable_timestamps": True,
            "measurements": ["speed"],
        }],
    }
    model = v2.normalize_v2(document, "fallback")

    measurement = model["measurements"][0]
    assert measurement["name"] == "speed"
    assert measurement["unit"] == "km/h"
    assert measurement["address"] == "0x20000000"
    assert model["characteristics"][0]["name"] == "limit"
    group = model["groups"][0]
    assert group["event"] == 3
    assert group["interval_ms"] == 20
    assert group["timestamps"] is True
    assert model["transport"] == "ETH"
    assert model["output_dir"] == "out/alias"


def test_v2_group_event_allocation_and_duplicates():
    document = {
        "name": "events_demo",
        "measurements": [{"name": "m", "type": "uint32"}],
        "groups": [
            {"name": "g5", "event": 5, "measurements": ["m"]},
            {"name": "g_auto", "measurements": []},
        ],
    }
    model = v2.normalize_v2(document, "demo")
    assert [group["event"] for group in model["groups"]] == [5, 0]

    document["groups"].append({"name": "g5_dup", "event": 5, "measurements": []})
    with pytest.raises(ValueError, match="Duplicate event number: 5"):
        v2.normalize_v2(document, "demo")


def test_v2_rejects_unknown_types_and_mixed_forms():
    with pytest.raises(ValueError, match="unsupported type"):
        v2.normalize_v2(
            {"name": "x", "measurements": [{"name": "m", "type": "ubit32"}]}, "x"
        )

    mixed = {"project": {"name": "p"}, "measurements": []}
    with pytest.raises(ValueError, match="Mixed configuration"):
        v2.load_and_normalize(mixed, "x")


def test_v2_output_dir_must_be_relative():
    from pathlib import Path
    absolute = str(Path("/abs/out").absolute())  # platform-correct absolute path
    with pytest.raises(ValueError, match="relative"):
        v2.normalize_v2({"name": "x", "output_dir": absolute}, "x")


def test_pe_symbols_require_pc_target():
    with pytest.raises(ValueError, match="requires target 'pc'"):
        v2.normalize_v2(
            {"name": "x", "target": "arduino", "pe_symbols": {"file": "a.exe"}}, "x"
        )


def _v1_ecusim_like():
    """Compact stand-in for examples/app-gen/ECUSim/ecusim.json (V1 shape)."""
    return {
        "target": "pc",
        "output_dir": "generated/engine_pc",
        "pc": {
            "transport": "ETH",
            "segments": [
                {
                    "name": "calibration", "type": "FLASH", "base_address": "0x80000000",
                    "size": "0x4000", "page_size": "0x2000", "sector_size": "0x100",
                    "pages": 2,
                },
                {
                    "name": "measurements", "type": "RAM", "base_address": "0x20000000",
                    "size": "0x1000", "page_size": "0x1000", "pages": 1,
                },
            ],
        },
        "project": {
            "name": "hello_xcp",
            "module": {
                "characteristics": [{"id": "params.limit", "type": "uint16", "min": 0, "max": 9}],
                "measurements": [
                    {"id": "voltage1", "type": "float", "compu_method": "conv.temperature"},
                ],
                "events": [{"name": "mainloop", "number": 0, "interval": 15}],
                "groups": [{"name": "mainloop", "comment": "DAQ", "measurements": ["voltage1"]}],
                "memory_segments": [
                    {
                        "name": "epk", "addr": "0x80000000", "type": "FLASH", "intern": True,
                        "size": 20,
                        "if_data": {"XCP": {"segments": [{
                            "index": 0,
                            "pages": [
                                {"page": 0},
                                {"page": 1, "xcp_write_access": "NOT_ALLOWED"},
                            ],
                            "checksum": {"type": "XCP_CRC_16_CITT", "max_block_size": "0xFFFF"},
                        }]}},
                    },
                    {
                        "name": "Parameters", "addr": "0x80010000", "type": "FLASH",
                        "size": 12,
                        "if_data": {"XCP": {"segments": [{
                            "index": 1,
                            "pages": [{"page": 0}, {"page": 1, "xcp_write_access": "NOT_ALLOWED"}],
                            "checksum": {"type": "XCP_CRC_16_CITT", "max_block_size": "0xFFFF"},
                        }]}},
                    },
                ],
            },
        },
    }


def test_v1_pc_conversion_prefers_pc_segments_and_grafts_metadata(caplog):
    canonical = v2.load_and_normalize(_v1_ecusim_like(), "hello_xcp")

    assert canonical["target"] == "pc"
    assert canonical["transport"] == "ETH"
    calibration, ram = canonical["segments"]
    assert calibration["name"] == "calibration"
    assert calibration["checksum"] == {"type": "XCP_CRC_16_CITT", "max_block_size": "0xFFFF"}
    assert calibration["protected_pages"] == [1]
    assert ram["type"] == "RAM"
    # The unmatched legacy segment is dropped with a warning.
    assert "Parameters" in caplog.text
    assert caplog.records and any(record.levelno >= logging.WARNING for record in caplog.records)

    assert canonical["characteristics"][0]["name"] == "params.limit"
    assert canonical["measurements"][0]["name"] == "voltage1"
    assert canonical["measurements"][0]["compu_method"] == "conv.temperature"

    group = canonical["groups"][0]
    assert group["name"] == "mainloop"
    assert group["event"] == 0
    assert group["interval_ms"] == 15  # merged from the V1 events[] entry
    assert group["measurements"] == ["voltage1"]
    assert len(canonical["groups"]) == 1


def test_v1_arduino_memory_segments_convert_to_unified_segments():
    document = {
        "arduino": {"transport": "can"},
        "project": {
            "name": "legacy",
            "module": {
                "memory_segments": [
                    {
                        "name": "epk", "addr": "0x80000000", "type": "FLASH", "size": 20,
                        "if_data": {"XCP": {"segments": [{
                            "pages": [
                                {"page": 0},
                                {"page": 1, "xcp_write_access": "NOT_ALLOWED"},
                            ],
                            "checksum": {"type": "XCP_CRC_16_CITT", "max_block_size": "0xFFFF"},
                        }]}},
                    },
                ],
            },
        },
    }
    canonical = v2.load_and_normalize(document, "legacy")

    assert canonical["transport"] == "CAN"
    segment = canonical["segments"][0]
    assert segment["base_address"] == 0x80000000
    assert segment["size"] == 20
    assert segment["page_size"] == 10
    assert segment["pages"] == 2
    assert segment["protected_pages"] == [1]
    assert segment["checksum"]["type"] == "XCP_CRC_16_CITT"


def test_migrate_roundtrip_is_stable():
    once = v2.migrate_document(_v1_ecusim_like(), "hello_xcp")
    twice = v2.migrate_document(json.loads(json.dumps(once)), "hello_xcp")
    assert once["groups"] == twice["groups"]
    assert once["segments"] == twice["segments"]
    assert once["measurements"] == twice["measurements"]


def test_generator_honors_output_dir_for_arduino(tmp_path):
    config = tmp_path / "model.json"
    config.write_text(json.dumps({"name": "moved", "output_dir": "custom_out"}), encoding="utf-8")

    # A stale main file from the previous fixed "sketch.ino" naming must be removed.
    (tmp_path / "custom_out").mkdir()
    (tmp_path / "custom_out" / "sketch.ino").write_text("// old\n", encoding="utf-8")

    generator = AppGenerator(str(config), select_board=False, prepare_files=False)
    try:
        assert generator.target == "arduino"
        assert generator.sketch_pth == tmp_path / "custom_out"
        # arduino-cli requires main file name == sketch folder name
        assert generator.sketch_ino.name == "custom_out.ino"
        assert generator.elf_file.name == "custom_out.ino.elf"
        assert not (tmp_path / "custom_out" / "sketch.ino").exists()
        generator.save_defaults()
    finally:
        generator.state.save()

    assert (tmp_path / "custom_out" / ".project-state.json").exists()
    saved = json.loads(config.read_text(encoding="utf-8"))
    assert saved["name"] == "moved"
    assert saved["groups"][0]["measurements"] == ["measurement"]


def test_arduino_manager_derives_main_source_from_folder_name(tmp_path):
    from pyxcp_appgen.arduino import ArduinoManager

    manager = ArduinoManager(tmp_path / "my_sketch")
    assert manager.main_source == tmp_path / "my_sketch" / "my_sketch.ino"

    default_manager = ArduinoManager(tmp_path / "sketch")
    assert default_manager.main_source.name == "sketch.ino"


def test_a2l_derives_daq_events_and_group_membership(tmp_path):
    document = {
        "name": "derive",
        "target": "pc",
        "optional_commands": ["GET_VERSION"],
        "measurements": [
            {"name": "alpha", "type": "float"},
            {"name": "beta", "type": "uint32"},
        ],
        "groups": [{"name": "tick", "interval_ms": 7, "measurements": ["alpha"]}],
    }
    model = v2.normalize_v2(document, "derive")
    renderer = Renderer(_templates(), model, {"alpha": 0x1234, "beta": 0x5678})
    a2l_path = tmp_path / "derive.a2l"
    renderer.render_a2l(a2l_path)
    text = a2l_path.read_text(encoding="utf-8")

    # D1: group membership reaches the A2L as REF_MEASUREMENT
    assert "/begin GROUP tick" in text
    assert "/begin REF_MEASUREMENT alpha" in text
    assert "/end REF_MEASUREMENT" in text
    # D2: no ALLOC_DAQ -> fixed event annotation derived from the group
    assert "/begin DAQ_EVENT FIXED_EVENT_LIST" in text
    assert "EVENT 0" in text
    # Measurements outside any group carry no DAQ_EVENT block
    beta_block = text.split("/begin MEASUREMENT beta")[1].split("/end MEASUREMENT")[0]
    assert "DAQ_EVENT" not in beta_block
    assert "/begin MOD_PAR" not in text
    # Endianness default flows into MOD_COMMON
    assert "BYTE_ORDER MSB_LAST" in text

    variable_model = v2.normalize_v2(
        {**document, "optional_commands": ["ALLOC_DAQ", "GET_VERSION"]}, "derive"
    )
    variable_renderer = Renderer(_templates(), variable_model, {"alpha": 0x1234, "beta": 0x5678})
    variable_path = tmp_path / "derive_variable.a2l"
    variable_renderer.render_a2l(variable_path)
    assert "/begin DAQ_EVENT VARIABLE" in variable_path.read_text(encoding="utf-8")


def test_recorder_config_uses_canonical_group_keys(tmp_path):
    document = {
        "name": "rec",
        "target": "pc",
        "measurements": [{"name": "alpha", "type": "float"}],
        "groups": [{
            "name": "tick", "event": 2, "interval_ms": 7,
            "measurements": ["alpha"], "timestamps": True, "prescaler": 4,
        }],
    }
    model = v2.normalize_v2(document, "rec")
    symbol_addresses = {"alpha": 0x20000000}

    renderer = Renderer(_templates(), model, symbol_addresses)
    recorder_path = tmp_path / "xcp_rec_config.json"
    renderer.render_xcp_rec_config(recorder_path)
    body = json.loads(recorder_path.read_text(encoding="utf-8"))

    daq_list = body["daq_lists"][0]
    assert daq_list["name"] == "tick"
    assert daq_list["event_num"] == 2
    assert daq_list["enable_timestamps"] is True
    assert daq_list["prescaler"] == 4
    entry = daq_list["measurements"][0]
    assert entry[0] == "alpha"
    assert entry[1] == 0x20000000
    assert entry[2] == 0  # extension from the RAM segment default
    assert entry[3] == "F32"
