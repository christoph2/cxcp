import json
import subprocess

import pytest

from pyxcp_appgen.main import AppGenerator
from pyxcp_appgen.pc import PcManager


def _pc_model():
    return {
        "target": "pc",
        "output_dir": "out/native",
        "pc": {
            "segments": [
                {
                    "name": "calibration",
                    "type": "FLASH",
                    "base_address": "0x80000000",
                    "size": "0x2000",
                    "page_size": "0x1000",
                    "sector_size": "0x100",
                    "pages": 2,
                },
                {
                    "name": "runtime values",
                    "type": "RAM",
                    "base_address": "0x20000000",
                    "size": "0x100",
                    "page_size": "0x100",
                    "sector_size": 1,
                    "pages": 1,
                    "address_extension": 3,
                },
            ]
        },
        "project": {
            "name": "native_demo",
            "header": {"version": "1.0", "project_no": "TEST"},
            "modules": [{
                "name": "native_demo",
                "measurements": [
                    {"id": "engine.speed", "type": "uint16", "ecu_address": "0x20000004"},
                    {"name": "temperature", "type": "float"},
                ],
                "groups": [{"name": "sample", "measurements": ["engine.speed", "temperature"]}],
            }],
        },
    }


def test_pc_target_renders_symbol_based_artifacts(tmp_path, monkeypatch):
    model_path = tmp_path / "model.json"
    model_path.write_text(json.dumps({**_pc_model(), "ethernet": {"port": 4567}}), encoding="utf-8")

    generator = AppGenerator(str(model_path))
    generator.generate(force=True)
    with pytest.raises(FileNotFoundError, match="build the project first"):
        generator.create_a2l_artifacts(force=True)
    generator.elf_file.parent.mkdir(parents=True)
    generator.elf_file.write_bytes(b"binary")
    lookup = lambda path, names: {"xcp_measurement_0": 0x1234, "xcp_measurement_1": 0x5678}
    monkeypatch.setattr("pyxcp_appgen.main.utils.load_symbol_addresses_from_pe", lookup)
    monkeypatch.setattr("pyxcp_appgen.main.utils.load_symbol_addresses_from_elf", lookup)
    generator.create_a2l_artifacts(force=True)

    output = tmp_path / "out" / "native"
    cmake = (output / "CMakeLists.txt").read_text(encoding="utf-8")
    application = (output / "application.cpp").read_text(encoding="utf-8")
    config = (output / "xcp_config.h").read_text(encoding="utf-8")
    a2l = (output / "native_demo.a2l").read_text(encoding="utf-8")
    recorder = json.loads((output / "xcp_rec_config.json").read_text(encoding="utf-8"))
    address_map = json.loads((output / "address_map.json").read_text(encoding="utf-8"))

    assert generator.target == "pc"
    assert generator.arduino_manager is None
    assert "CXCP_SRC_PATH must point to the cXCP repository root" in cmake
    assert "${CXCP_SRC_PATH}/src/xcp.c" in cmake
    assert "src/tl/eth/wineth.c" in cmake
    assert "src/tl/eth/linuxeth.c" in cmake
    assert "FlsEmu_" not in application
    assert "XcpHw_MemoryMapper" in application
    assert "ECUSim_ElfMemoryMapper" not in application
    assert "ECUSim_PeCoffMemoryMapper" not in application
    assert "volatile uint16_t xcp_measurement_0" in application
    assert "volatile float xcp_measurement_1" in application
    assert "/flsemu/" not in cmake.lower()
    assert "Application_Run" in application
    assert "XcpDaq_TriggerEvent(0U)" in application
    assert "#define TP_ETHER" in config
    assert "#define XCP_ON_ETHERNET_PORT    4567" in config
    assert "#define XCP_ENABLE_ADDRESS_MAPPER    XCP_ON" in config
    assert "ECU_ADDRESS 0x1234" in a2l
    assert address_map == {"engine.speed": 0x1234, "temperature": 0x5678}
    assert recorder["daq_lists"][0]["measurements"][0][1] == 0x1234
    assert recorder["daq_lists"][0]["measurements"][1][1] == 0x5678


def test_pc_manager_uses_only_cmake_commands(tmp_path, monkeypatch):
    calls = []

    def fake_run(command, **kwargs):
        calls.append(command)
        return subprocess.CompletedProcess(command, 0, "", "")

    monkeypatch.setattr("pyxcp_appgen.pc.subprocess.run", fake_run)
    manager = PcManager(tmp_path)
    manager.build()
    manager.build_path.mkdir()
    (manager.build_path / "CMakeCache.txt").write_text("", encoding="utf-8")
    manager.clean()

    assert calls == [
        ["cmake", "-S", str(tmp_path), "-B", str(tmp_path / "build")],
        ["cmake", "--build", str(tmp_path / "build")],
        ["cmake", "--build", str(tmp_path / "build"), "--target", "clean"],
    ]


def test_pc_a2l_uses_pe_rvas_and_aliases(tmp_path, monkeypatch):
    model = _pc_model()
    model["pc"]["pe_symbols"] = {
        "file": "native.exe",
        "aliases": {"engine.speed": "speed_symbol", "temperature": "temperature_symbol"},
    }
    model_path = tmp_path / "model.json"
    model_path.write_text(json.dumps(model), encoding="utf-8")
    (tmp_path / "native.exe").write_bytes(b"MZ")
    monkeypatch.setattr("pyxcp_appgen.main.sys.platform", "win32")
    monkeypatch.setattr(
        "pyxcp_appgen.main.utils.load_symbol_addresses_from_pe",
        lambda path, names: {"speed_symbol": 4, "temperature_symbol": 8},
    )

    generator = AppGenerator(str(model_path))
    generator.generate(force=True)
    generator.create_a2l_artifacts(force=True)

    output = tmp_path / "out" / "native"
    a2l = (output / "native_demo.a2l").read_text(encoding="utf-8")
    address_map = json.loads((output / "address_map.json").read_text(encoding="utf-8"))
    assert "ECU_ADDRESS 0x8" in a2l
    assert address_map == {"engine.speed": 4, "temperature": 8}


def test_missing_symbols_and_nonzero_extensions_fail(tmp_path, monkeypatch):
    path = tmp_path / "model.json"
    model = {"name": "native", "target": "pc", "measurements": [{"name": "alpha", "type": "float"}]}
    path.write_text(json.dumps(model), encoding="utf-8")
    generator = AppGenerator(str(path))
    generator.elf_file.parent.mkdir(parents=True)
    generator.elf_file.write_bytes(b"binary")
    monkeypatch.setattr("pyxcp_appgen.main.utils.load_symbol_addresses_from_pe", lambda path, names: {})
    monkeypatch.setattr("pyxcp_appgen.main.utils.load_symbol_addresses_from_elf", lambda path, names: {})
    with pytest.raises(ValueError, match="missing measurement symbols.*xcp_measurement_0"):
        generator.create_a2l_artifacts()

    generator.model["measurements"][0]["extension"] = 1
    with pytest.raises(ValueError, match="address extension 0"):
        generator.create_a2l_artifacts()


def test_legacy_pe_offsets_are_rejected(tmp_path, monkeypatch):
    model = _pc_model()
    model["pc"]["pe_symbols"] = {"file": "native.exe", "rva_base": "0x20000000"}
    model_path = tmp_path / "model.json"
    model_path.write_text(json.dumps(model), encoding="utf-8")
    monkeypatch.setattr("pyxcp_appgen.main.sys.platform", "win32")
    generator = AppGenerator(str(model_path))
    with pytest.raises(ValueError, match="rva_base=0"):
        generator.create_a2l_artifacts()


def test_changed_symbol_lookup_refreshes_all_artifacts(tmp_path, monkeypatch):
    path = tmp_path / "model.json"
    path.write_text(json.dumps({"name": "native", "target": "pc"}), encoding="utf-8")
    generator = AppGenerator(str(path))
    generator.elf_file.parent.mkdir(parents=True)
    generator.elf_file.write_bytes(b"binary")
    values = {"xcp_measurement_0": 0x1234}
    lookup = lambda path, names: values.copy()
    monkeypatch.setattr("pyxcp_appgen.main.utils.load_symbol_addresses_from_pe", lookup)
    monkeypatch.setattr("pyxcp_appgen.main.utils.load_symbol_addresses_from_elf", lookup)
    generator.create_a2l_artifacts()
    values["xcp_measurement_0"] = 0x5678
    generator.create_a2l_artifacts()
    assert "ECU_ADDRESS 0x5678" in generator.a2l_file.read_text(encoding="utf-8")
    recorder = json.loads(generator.xcp_rec_config_file.read_text(encoding="utf-8"))
    assert recorder["daq_lists"][0]["measurements"][0][1] == 0x5678
    assert json.loads((generator.output_path / "address_map.json").read_text())["measurement"] == 0x5678


def test_generated_target_rejects_pag_without_hooks(tmp_path):
    path = tmp_path / "model.json"
    path.write_text(json.dumps({"name": "native", "target": "pc", "optional_commands": ["GET_PAGE_INFO"]}))
    with pytest.raises(ValueError, match="do not provide PAG hooks"):
        AppGenerator(str(path))
