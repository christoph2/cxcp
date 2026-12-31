import json
import subprocess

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


def test_pc_target_renders_cmake_flash_and_stable_artifacts(tmp_path):
    model_path = tmp_path / "model.json"
    model_path.write_text(json.dumps(_pc_model()), encoding="utf-8")

    generator = AppGenerator(str(model_path))
    generator.generate(force=True)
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
    assert "FlsEmu_MemoryMapper" in application
    assert "XcpHw_MemoryMapper" in application
    assert "ECUSim_ElfMemoryMapper" not in application
    assert "ECUSim_PeCoffMemoryMapper" not in application
    assert 'static_cast<Xcp_PointerSizeType>(0x20000004)' in application
    assert "FLSEMU_FLASH" in application
    assert "FLSEMU_RAM" in application
    assert "Application_Run" in application
    assert "XcpDaq_TriggerEvent(0U)" in application
    assert "#define TP_ETHER" in config
    assert "#define XCP_ENABLE_ADDRESS_MAPPER    XCP_ON" in config
    assert "ECU_ADDRESS 0x20000004" in a2l
    assert "ECU_ADDRESS_EXTENSION 3" in a2l
    assert address_map == {"engine.speed": 0x20000004, "temperature": 0x20000000}
    assert recorder["daq_lists"][0]["measurements"][0][1] == 0x20000004
    assert recorder["daq_lists"][0]["measurements"][1][1] == 0x20000000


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


def test_pc_a2l_can_overlay_flash_addresses_from_pe_rvas(tmp_path, monkeypatch):
    model = _pc_model()
    model["pc"]["pe_symbols"] = {
        "file": "native.exe",
        "rva_base": "0x20000000",
        "aliases": {"engine.speed": "speed_symbol", "temperature": "temperature_symbol"},
    }
    model_path = tmp_path / "model.json"
    model_path.write_text(json.dumps(model), encoding="utf-8")
    (tmp_path / "native.exe").write_bytes(b"MZ")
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
    assert "ECU_ADDRESS 0x20000008" in a2l
    assert address_map == {"engine.speed": 0x20000004, "temperature": 0x20000008}
