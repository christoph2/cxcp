"""Tests for the Raspberry Pi Pico and ESP32 generator targets."""

import json
import os
import shutil
import subprocess
from pathlib import Path

import pytest

from pyxcp_appgen import utils, v2
from pyxcp_appgen import embedded
from pyxcp_appgen.embedded import (
    Esp32IdfManager,
    Esp32PlatformIoManager,
    PicoManager,
    find_boot_volume,
)
from pyxcp_appgen.main import AppGenerator

# tests/ -> app_gen/ -> tools/ -> repository root
REPO_ROOT = Path(__file__).resolve().parents[3]
HAS_CXCP_SOURCES = (REPO_ROOT / "inc" / "xcp.h").is_file()

requires_repo_assets = pytest.mark.skipif(
    not HAS_CXCP_SOURCES, reason="cXCP repository assets unavailable",
)


def _model(
    tmp_path: Path,
    document: dict,
    name: str = "model",
    prepare_files: bool = True,
) -> AppGenerator:
    config = tmp_path / f"{name}.json"
    config.parent.mkdir(parents=True, exist_ok=True)
    config.write_text(json.dumps(document), encoding="utf-8")
    return AppGenerator(
        str(config), select_board=False, prepare_files=prepare_files,
    )


# ---------------------------------------------------------------------------
# Schema normalization
# ---------------------------------------------------------------------------


def test_pico_defaults_to_sxi_with_default_board():
    model = v2.load_and_normalize({"name": "p", "target": "pico"}, "p")
    assert model["transport"] == "SXI"
    assert model["framework"] is None
    assert model["board"] == "pico"


@pytest.mark.parametrize(
    ("transport", "message"),
    [("CAN", "does not support transport"), ("ETH", "SXI over USB-CDC only")],
)
def test_pico_rejects_other_transports(transport, message):
    with pytest.raises(ValueError, match=message):
        v2.load_and_normalize(
            {"name": "p", "target": "pico", "transport": transport}, "p",
        )


def test_esp32_platformio_is_the_default_backend():
    model = v2.load_and_normalize({"name": "e", "target": "esp32"}, "e")
    assert model["framework"] == "platformio"
    assert model["transport"] == "SXI"
    assert model["board"] == "esp32doit-devkit-v1"

    bluetooth = v2.load_and_normalize(
        {"name": "e", "target": "esp32", "transport": "bth"}, "e",
    )
    assert bluetooth["transport"] == "BTH"


def test_esp32_esp_idf_implies_ethernet():
    model = v2.load_and_normalize(
        {"name": "e", "target": "esp32", "framework": "esp_idf"}, "e",
    )
    assert model["framework"] == "esp_idf"
    assert model["transport"] == "ETH"
    assert model["board"] is None

    with pytest.raises(ValueError, match="platformio"):
        v2.load_and_normalize(
            {
                "name": "e",
                "target": "esp32",
                "framework": "esp_idf",
                "transport": "SXI",
            },
            "e",
        )


@pytest.mark.parametrize("legacy", [False, True])
def test_idf_target_normalization_and_migration(legacy):
    document = {
        "target": "esp32", "framework": "esp_idf", "idf_target": " ESP32S3 ",
    }
    if legacy:
        document["project"] = {"name": "legacy", "module": {}}
    model = v2.load_and_normalize(document)
    assert model["idf_target"] == "esp32s3"
    migrated = v2.migrate_document(document)
    assert migrated["idf_target"] == "esp32s3"
    assert v2.migrate_document(migrated) == migrated


@pytest.mark.parametrize("value", ["", " ", "esp32-s3", 42, True])
def test_invalid_idf_target_rejected(value):
    with pytest.raises(ValueError, match="idf_target"):
        v2.load_and_normalize(
            {"target": "esp32", "framework": "esp_idf", "idf_target": value}
        )


@pytest.mark.parametrize("document", [
    {"target": "pc"},
    {"target": "esp32", "framework": "platformio"},
])
def test_idf_target_rejected_for_other_backends(document):
    with pytest.raises(ValueError, match="idf_target"):
        v2.load_and_normalize({**document, "idf_target": "esp32"})


def test_esp32_platformio_transport_guidance():
    with pytest.raises(ValueError, match="ESP-IDF backend"):
        v2.load_and_normalize(
            {"name": "e", "target": "esp32", "transport": "ETH"}, "e",
        )
    with pytest.raises(ValueError, match="generic 'arduino' target"):
        v2.load_and_normalize(
            {"name": "e", "target": "esp32", "transport": "CAN"}, "e",
        )


def test_framework_requires_esp32_target():
    with pytest.raises(ValueError, match="requires target 'esp32'"):
        v2.load_and_normalize(
            {"name": "x", "target": "pc", "framework": "platformio"}, "x",
        )


def test_board_only_for_pico_and_platformio_esp32():
    with pytest.raises(ValueError, match="arduino target"):
        v2.load_and_normalize({"name": "x", "board": "uno"}, "x")
    with pytest.raises(ValueError, match="requires target 'pico' or 'esp32'"):
        v2.load_and_normalize({"name": "x", "target": "pc", "board": "any"}, "x")
    with pytest.raises(ValueError, match="sdkconfig"):
        v2.load_and_normalize(
            {
                "name": "x",
                "target": "esp32",
                "framework": "esp_idf",
                "board": "esp32",
            },
            "x",
        )


def test_canonical_export_and_migration_keep_new_keys_stable():
    document = {
        "name": "round",
        "target": "esp32",
        "framework": "esp_idf",
        "transport": "eth",
    }
    once = v2.migrate_document(document, "round")
    twice = v2.migrate_document(once, "round")
    assert once == twice
    assert once["framework"] == "esp_idf"
    assert "board" not in once  # absent means default-derived, stays hidden

    bare = v2.migrate_document({"name": "plain"}, "plain")
    assert "framework" not in bare
    assert "board" not in bare


def test_board_cli_override_flows_into_model(tmp_path):
    config = tmp_path / "cli.json"
    config.write_text(
        json.dumps({"name": "cli", "target": "esp32"}), encoding="utf-8",
    )
    generator = AppGenerator(
        str(config),
        select_board=False,
        prepare_files=False,
        board="esp32-s3-devkitc-1",
    )
    try:
        assert generator.model["board"] == "esp32-s3-devkitc-1"
    finally:
        generator.state.save()

    # The same override must be rejected for targets that use --fqbn instead.
    arduino_config = tmp_path / "ard.json"
    arduino_config.write_text("{}", encoding="utf-8")
    with pytest.raises(ValueError, match="arduino target"):
        AppGenerator(
            str(arduino_config),
            select_board=False,
            prepare_files=False,
            board="uno",
        )


# ---------------------------------------------------------------------------
# Artifact locations and managers
# ---------------------------------------------------------------------------


def test_expected_elf_paths_per_target(tmp_path):
    root = tmp_path / "locs"
    root.mkdir()

    pico = _model(root, {"name": "prj", "target": "pico"}, prepare_files=False)
    assert pico.elf_file == pico.output_path / "build" / "prj.elf"
    assert isinstance(pico._embedded_manager(), PicoManager)

    pio = _model(
        root / "pio",
        {"name": "prj", "target": "esp32", "transport": "SXI"},
        name="pio_model",
        prepare_files=False,
    )
    assert pio.elf_file.parent.name == "xcp_app"
    assert pio.elf_file.parent.parent.name == "build"
    assert pio.elf_file.parent.parent.parent.name == ".pio"
    assert pio.elf_file.name == "firmware.elf"
    assert isinstance(pio._embedded_manager(), Esp32PlatformIoManager)

    idf = _model(
        root / "idf",
        {"name": "prj", "target": "esp32", "framework": "esp_idf"},
        name="idf_model",
        prepare_files=False,
    )
    assert idf.elf_file == idf.output_path / "build" / "prj.elf"
    assert isinstance(idf._embedded_manager(), Esp32IdfManager)


def test_legacy_targets_keep_their_artifact_naming(tmp_path):
    # The default arduino output folder is literally 'sketch', so the main
    # file follows the folder name (folder/sketch.ino by convention).
    arduino = _model(tmp_path, {}, name="legacy_a", prepare_files=False)
    assert arduino.sketch_pth.name == "sketch"
    assert arduino.sketch_ino.name == "sketch.ino"
    assert arduino.elf_file.name == "sketch.ino.elf"

    pc_dir = tmp_path / "pcdir"
    pc_dir.mkdir()
    pc = _model(
        pc_dir,
        {"name": "legacy_p", "target": "pc"},
        name="legacy_pc",
        prepare_files=False,
    )
    assert pc.elf_file.name in ("legacy_p", "legacy_p.exe")


@requires_repo_assets
def test_generate_creates_complete_pico_project(tmp_path, monkeypatch):
    monkeypatch.setenv("CXCP_SRC_PATH", str(REPO_ROOT))
    generator = _model(
        tmp_path,
        {
            "name": "pico_prj",
            "target": "pico",
            "groups": [{"name": "tick", "interval_ms": 5}],
            "measurements": [{"name": "counter", "type": "uint32"}],
        },
    )
    generator.generate()
    out = generator.output_path

    expected = {
        "CMakeLists.txt",
        "main.c",
        # "flsemu_backend.c",
        "tusb_config.h",
        "usb_descriptors.c",
        "xcp_config.h",
    }
    produced = {path.name for path in out.iterdir() if path.is_file()}
    assert expected <= produced

    cmake = (out / "CMakeLists.txt").read_text(encoding="utf-8")
    assert "pico_sdk_import.cmake" in cmake
    assert "tinyusb_device" in cmake
    assert "${CXCP_SRC_PATH}/src/hw/pico/hw.c" in cmake
    assert cmake.index("${CXCP_SRC_PATH}/inc") < cmake.index("${CMAKE_CURRENT_SOURCE_DIR}")
    assert not (out / "xcp.h").exists()

    main_c = (out / "main.c").read_text(encoding="utf-8")
    assert "#include <xcp.h>" in main_c
    assert "XcpDaq_TriggerEvent(0U)" in main_c
    assert "Xcp_HookFunction_AddressMapper" in main_c
    assert "volatile uint32_t xcp_measurement_0" in main_c
    assert "FlsEmu_" not in main_c

    config_header = (out / "xcp_config.h").read_text(encoding="utf-8")
    assert "#define TP_SXI" in config_header
    assert "XCP_ENABLE_ADDRESS_MAPPER    XCP_ON" in config_header
    assert "Raspberry Pi Pico" in config_header


@requires_repo_assets
def test_generate_creates_esp32_platformio_projects(tmp_path, monkeypatch):
    monkeypatch.setenv("CXCP_SRC_PATH", str(REPO_ROOT))
    old_header = tmp_path / "sxi" / "generated" / "sxi_prj" / "xcp.h"
    old_header.parent.mkdir(parents=True)
    old_header.write_text("old amalgam", encoding="utf-8")
    sxi = _model(
        tmp_path / "sxi",
        {"name": "sxi_prj", "target": "esp32"},
        name="sxi_model",
    )
    sxi.generate()
    ini = (sxi.output_path / "platformio.ini").read_text(encoding="utf-8")
    assert "src_dir = src" in ini
    assert "board = esp32doit-devkit-v1" in ini
    assert "pre:xcp_usb.py" in ini
    assert "pre:xcp_sources.py" in ini
    assert (sxi.output_path / "xcp_usb.py").is_file()
    assert old_header.read_text(encoding="utf-8") == "old amalgam"
    # assert (sxi.output_path / "flsemu_common.c").is_file()
    # assert (sxi.output_path / "flsemu_xcp.c").is_file()
    assert (sxi.output_path / "src" / "main.cpp").is_file()

    bth = _model(
        tmp_path / "bth",
        {"name": "ble_prj", "target": "esp32", "transport": "BTH"},
        name="bth_model",
    )
    bth.generate()
    ini_bth = (bth.output_path / "platformio.ini").read_text(encoding="utf-8")
    assert "xcp_usb.py" not in ini_bth
    assert "pre:xcp_sources.py" in ini_bth
    assert not (bth.output_path / "xcp.h").exists()
    assert "#include <BluetoothSerial.h>" in (bth.output_path / "src" / "main.cpp").read_text()


@pytest.mark.parametrize(
    ("transport", "included", "excluded"),
    [
        ("SXI", "tl/sxi/xcp_tl.c", "tl/bt/ardbt.cpp"),
        ("BTH", "tl/bt/ardbt.cpp", "tl/sxi/xcp_tl.c"),
    ],
)
def test_platformio_builds_selected_repository_sources(
    tmp_path, monkeypatch, transport, included, excluded,
):
    class Environment:
        def PioPlatform(self):
            return self

        def get_package_dir(self, name):
            assert name == "framework-arduinoespressif32"
            return str(tmp_path / "framework")

        def Prepend(self, **kwargs):
            self.paths = kwargs["CPPPATH"]

        def BuildSources(self, build_dir, source_dir, src_filter):
            self.source_dir = source_dir
            self.src_filter = src_filter

    generator = _model(
        tmp_path, {"name": "sources", "target": "esp32", "transport": transport},
        prepare_files=False,
    )
    generator.renderer.render_esp32_platformio_project(generator.output_path)
    script = (generator.output_path / "xcp_sources.py").read_text(encoding="utf-8")
    env = Environment()
    monkeypatch.setenv("CXCP_SRC_PATH", str(REPO_ROOT))
    exec(script, {"Import": lambda name: None, "env": env})
    assert env.paths[:2] == [str(REPO_ROOT / "inc"), "$PROJECT_DIR"]
    assert env.source_dir == str(REPO_ROOT / "src")
    assert f"+<{included}>" in env.src_filter
    assert f"+<{excluded}>" not in env.src_filter
    assert "+<xcp_state_machine.c>" in env.src_filter
    monkeypatch.delenv("CXCP_SRC_PATH")
    with pytest.raises(RuntimeError, match="CXCP_SRC_PATH must point"):
        exec(script, {"Import": lambda name: None, "env": env})
    monkeypatch.setenv("CXCP_SRC_PATH", str(tmp_path))
    with pytest.raises(RuntimeError, match="does not contain inc/xcp.h"):
        exec(script, {"Import": lambda name: None, "env": env})


@pytest.mark.parametrize(
    ("mcu", "flags", "expected"),
    [
        ("esp32", [], []),
        ("esp32s2", [], [("ARDUINO_USB_CDC_ON_BOOT", 1)]),
        ("esp32s3", [], [("ARDUINO_USB_CDC_ON_BOOT", 1), ("ARDUINO_USB_MODE", 1)]),
        ("esp32c3", "-DARDUINO_USB_MODE=1", [("ARDUINO_USB_CDC_ON_BOOT", 1)]),
        ("esp32s3", ["-DARDUINO_USB_CDC_ON_BOOT=1"], []),
        ("esp32s3", ["-DARDUINO_USB_CDC_ON_BOOT=0", "-DARDUINO_USB_MODE=0"], []),
    ],
)
def test_platformio_usb_configuration_respects_mcu_and_board(tmp_path, mcu, flags, expected):
    class Environment:
        def __init__(self):
            self.defines = []

        def BoardConfig(self):
            return {"build.mcu": mcu, "build.extra_flags": flags}

        def Append(self, CPPDEFINES):
            self.defines.extend(CPPDEFINES)

    generator = _model(
        tmp_path, {"name": "usb", "target": "esp32"}, prepare_files=False,
    )
    generator.renderer.render_esp32_platformio_project(generator.output_path)
    script = (generator.output_path / "xcp_usb.py").read_text(encoding="utf-8")
    environment = Environment()
    exec(script, {"Import": lambda name: None, "env": environment})
    assert environment.defines == expected


@requires_repo_assets
def test_generate_creates_esp32_idf_project(tmp_path, monkeypatch):
    monkeypatch.setenv("CXCP_SRC_PATH", str(REPO_ROOT))
    generator = _model(
        tmp_path,
        {"name": "udp_prj", "target": "esp32", "framework": "esp_idf"},
    )
    generator.generate()
    out = generator.output_path

    assert (out / "CMakeLists.txt").is_file()
    assert (out / "sdkconfig").is_file()
    assert (out / "main" / "CMakeLists.txt").is_file()
    kconfig = (out / "main" / "Kconfig.projbuild").read_text(encoding="utf-8")
    for task in ("TASK", "TL_TASK", "TERM_TASK"):
        assert f"config EXAMPLE_XCP_{task}_STACK_SIZE" in kconfig
        assert f"config EXAMPLE_XCP_{task}_PRIORITY" in kconfig
    assert (out / "main" / "application.c").is_file()
    # assert (out / "main" / "flsemu_backend.c").is_file()
    assert (out / "main" / "idf_component.yml").is_file()

    component_cmake = (out / "main" / "CMakeLists.txt").read_text(encoding="utf-8")
    assert '"application.c"' in component_cmake
    assert "${CXCP_SRC_PATH}/src/tl/eth/esp32.c" in component_cmake
    assert component_cmake.index("${CXCP_SRC_PATH}/inc") < component_cmake.index('".."')

    app_source = (out / "main" / "application.c").read_text(encoding="utf-8")
    assert "#include <xcp.h>" in app_source
    assert "void app_main(void)" in app_source
    assert "example_connect()" in app_source
    assert "protocol_examples_common.h" in app_source


@pytest.mark.parametrize(
    ("target", "framework", "source", "entry", "compiler"),
    [
        ("pico", None, "main.c", "int main(void)", "gcc"),
        ("esp32", "platformio", "src/main.cpp", "void setup()", "g++"),
        ("esp32", "esp_idf", "main/application.c", "void app_main(void)", "gcc"),
    ],
)
def test_mcu_measurements_survive_linker_gc(
    tmp_path, target, framework, source, entry, compiler,
):
    tool = shutil.which(f"xtensa-esp32s3-elf-{compiler}")
    if tool is None and os.name != "nt":
        tool = shutil.which(compiler)
    if tool is None:
        pytest.skip("GNU ELF compiler unavailable")

    document = {
        "name": "retention",
        "target": target,
        "measurements": [
            {"name": "voltage1", "type": "float"},
            {"name": "voltage2", "type": "uint32"},
        ],
    }
    if framework:
        document["framework"] = framework
    generator = _model(tmp_path, document, prepare_files=False)
    if target == "pico":
        generator.renderer.render_pico_project(generator.output_path)
    elif framework == "platformio":
        generator.renderer.render_esp32_platformio_project(generator.output_path)
    else:
        generator.renderer.render_esp32_idf_project(generator.output_path)

    text = (generator.output_path / source).read_text(encoding="utf-8")
    assert "XcpApp_RetainMeasurements();" in text.split(entry, 1)[1]
    fragment = text[text.index('#ifdef __cplusplus'):text.index(entry)]
    harness = tmp_path / ("retention.cpp" if compiler == "g++" else "retention.c")
    harness.write_text(
        "#include <stdint.h>\n"
        "typedef struct { uintptr_t address; unsigned ext; } Xcp_MtaType;\n"
        "typedef enum { XCP_MEMORY_NOT_MAPPED, XCP_MEMORY_MAPPED } "
        "Xcp_MemoryMappingResultType;\n"
        + fragment
        + "\nint main(void) { XcpApp_RetainMeasurements(); return 0; }\n",
        encoding="utf-8",
    )
    elf = tmp_path / "retention.elf"
    subprocess.run(
        [
            tool, "-Os", "-flto", "-ffunction-sections", "-fdata-sections",
            "-nostdlib", "-Wl,--gc-sections", "-Wl,-e,main",
            str(harness), "-o", str(elf),
        ],
        check=True, capture_output=True, text=True,
    )
    symbols = [
        generator.renderer.measurement_symbol(measurement)
        for measurement in generator.model["measurements"]
    ]
    addresses = utils.load_symbol_addresses_from_elf(elf, symbols)
    assert set(addresses) == set(symbols)
    assert all(address > 0 for address in addresses.values())


@requires_repo_assets
def test_idf_network_settings_override_only_relevant_sdkconfig_entries(tmp_path, monkeypatch, caplog):
    monkeypatch.setenv("CXCP_SRC_PATH", str(REPO_ROOT))
    document = {
        "name": "network", "target": "esp32", "framework": "esp_idf",
        "ethernet": {"port": 4567, "wifi_ssid": "network", "wifi_password": 'a"b\\c'},
    }
    generator = _model(tmp_path, document)
    out = generator.output_path
    header = (out / "xcp_config.h").read_text(encoding="utf-8")
    assert "#define XCP_ON_ETHERNET_PORT    4567" in header
    assert '#define XCP_ON_ETHERNET_WIFI_PASSWORD    "a\\"b\\\\c"' in header
    sdk = out / "sdkconfig"
    text = sdk.read_text(encoding="utf-8")
    assert "CONFIG_EXAMPLE_CONNECT_WIFI=y" in text
    assert "# CONFIG_EXAMPLE_CONNECT_ETHERNET is not set" in text
    assert 'CONFIG_EXAMPLE_WIFI_SSID="network"' in text
    assert 'CONFIG_EXAMPLE_WIFI_PASSWORD="a\\"b\\\\c"' in text
    assert "a\"b" not in repr(generator.state.state)
    sdk.write_text(text + "CONFIG_USER_SETTING=123\n", encoding="utf-8")

    document["ethernet"] = {"port": 9876, "driver": "ETHERNET"}
    generator.project_config_file.write_text(json.dumps(document), encoding="utf-8")
    AppGenerator(str(generator.project_config_file), select_board=False)
    header = (out / "xcp_config.h").read_text(encoding="utf-8")
    text = sdk.read_text(encoding="utf-8")
    assert "#define XCP_ON_ETHERNET_PORT    9876" in header
    assert "#define XCP_ON_ETHERNET_DRIVER    XCP_ON_ETHERNET_DRIVER_ETHERNET" in header
    assert "# CONFIG_EXAMPLE_CONNECT_WIFI is not set" in text
    assert "CONFIG_EXAMPLE_CONNECT_ETHERNET=y" in text
    assert "CONFIG_EXAMPLE_WIFI_SSID=" not in text
    assert "CONFIG_EXAMPLE_WIFI_PASSWORD=" not in text
    assert "CONFIG_USER_SETTING=123" in text
    assert "Wi-Fi SSID and password are empty" not in caplog.text


def test_wifi_warning_only_when_both_credentials_empty(tmp_path, caplog):
    _model(tmp_path / "empty", {"target": "arduino", "transport": "ETH"}, prepare_files=False)._ensure_xcp_config()
    assert "Wi-Fi SSID and password are empty" in caplog.text
    caplog.clear()
    _model(
        tmp_path / "open", {"target": "arduino", "transport": "ETH", "ethernet": {"wifi_ssid": "open"}},
        prepare_files=False,
    )._ensure_xcp_config()
    assert "Wi-Fi SSID and password are empty" not in caplog.text


def test_changed_wifi_password_regenerates_header_without_saving_secret_in_state(tmp_path):
    document = {
        "target": "arduino", "transport": "ETH",
        "ethernet": {"wifi_ssid": "test", "wifi_password": "first-value"},
    }
    generator = _model(tmp_path, document, prepare_files=False)
    generator._ensure_xcp_config()
    generator.state.save()
    document["ethernet"]["wifi_password"] = "second-value"
    generator.project_config_file.write_text(json.dumps(document), encoding="utf-8")
    updated = AppGenerator(str(generator.project_config_file), select_board=False, prepare_files=False)
    updated._ensure_xcp_config()
    assert '"second-value"' in updated.xcp_config_file.read_text(encoding="utf-8")
    assert "second-value" not in repr(updated.state.state)


@pytest.mark.skipif(shutil.which("cmake") is None, reason="CMake is unavailable")
@pytest.mark.parametrize("target", ["pico", "esp_idf"])
@pytest.mark.parametrize("root_state", ["valid", "missing", "empty", "invalid"])
def test_generated_cmake_resolves_repository_environment(tmp_path, target, root_state):
    document = {"name": "paths", "target": "pico" if target == "pico" else "esp32"}
    if target == "esp_idf":
        document["framework"] = "esp_idf"
    generator = _model(tmp_path, document, prepare_files=False)
    if target == "pico":
        generator.renderer.render_pico_project(generator.output_path)
    else:
        generator.renderer.render_esp32_idf_project(generator.output_path)

    root = tmp_path / "cXCP checkout with spaces"
    (root / "inc").mkdir(parents=True)
    (root / "inc" / "xcp.h").write_text("", encoding="utf-8")
    sdk = tmp_path / "SDK with spaces"
    (sdk / "tools" / "cmake").mkdir(parents=True)
    (sdk / "tools" / "cmake" / "project.cmake").write_text(
        'file(WRITE "${CMAKE_CURRENT_LIST_DIR}/source_path.txt" "${CXCP_SRC_PATH}")\n'
        "macro(project)\nendmacro()\n", encoding="utf-8",
    )
    (sdk / "external").mkdir()
    (sdk / "external" / "pico_sdk_import.cmake").write_text(
        'file(WRITE "${CMAKE_CURRENT_LIST_DIR}/source_path.txt" "${CXCP_SRC_PATH}")\n'
        'message(FATAL_ERROR "Pico path checked")\n', encoding="utf-8",
    )
    env = os.environ.copy()
    env["IDF_PATH"] = str(sdk)
    env["PICO_SDK_PATH"] = str(sdk)
    if root_state == "missing":
        env.pop("CXCP_SRC_PATH", None)
    else:
        env["CXCP_SRC_PATH"] = {
            "valid": str(root), "empty": "", "invalid": str(tmp_path / "nonexistent root"),
        }[root_state]
    result = subprocess.run(
        ["cmake", "-P", str(generator.output_path / "CMakeLists.txt")],
        capture_output=True, text=True, env=env,
    )
    if root_state in ("missing", "empty"):
        assert result.returncode != 0
        assert "CXCP_SRC_PATH must point to the cXCP repository root" in result.stderr
    elif root_state == "invalid":
        assert result.returncode != 0
        assert "nonexistent root" in " ".join(result.stderr.split())
        assert "does not contain inc/xcp.h" in result.stderr
    elif target == "pico":
        assert result.returncode != 0
        assert "Pico path checked" in result.stderr
        assert (sdk / "external" / "source_path.txt").read_text() == root.as_posix()
    else:
        assert result.returncode == 0, result.stderr
        assert (sdk / "tools" / "cmake" / "source_path.txt").read_text() == root.as_posix()


@pytest.mark.skipif(shutil.which("cmake") is None, reason="CMake is unavailable")
@pytest.mark.parametrize("idf_path", [None, ""])
def test_generated_idf_cmake_rejects_missing_sdk(tmp_path, idf_path):
    generator = _model(
        tmp_path, {"name": "paths", "target": "esp32", "framework": "esp_idf"},
        prepare_files=False,
    )
    generator.renderer.render_esp32_idf_project(generator.output_path)
    env = os.environ.copy()
    if idf_path is None:
        env.pop("IDF_PATH", None)
    else:
        env["IDF_PATH"] = idf_path
    result = subprocess.run(
        ["cmake", "-P", str(generator.output_path / "CMakeLists.txt")],
        capture_output=True, text=True, env=env,
    )
    assert result.returncode != 0
    assert "IDF_PATH must point to an ESP-IDF checkout" in result.stderr


@pytest.mark.parametrize("action", ["build", "upload"])
def test_idf_commands_use_utf8_without_modifying_parent_environment(
    tmp_path, monkeypatch, action,
):
    calls = []

    def fake_run(command, **kwargs):
        calls.append((command, kwargs))
        return subprocess.CompletedProcess(command, 0, "", "")

    monkeypatch.setenv("PYTHONUTF8", "0")
    monkeypatch.setenv("IDF_PATH", "idf-checkout")
    monkeypatch.setattr(embedded, "find_program", lambda *names: "idf.py")
    monkeypatch.setattr(embedded.subprocess, "run", fake_run)
    manager = Esp32IdfManager(tmp_path)
    if action == "build":
        manager.build()
    else:
        manager.upload("COM4")
    command, kwargs = calls[0]
    assert command == (["idf.py", "build"] if action == "build" else ["idf.py", "-p", "COM4", "flash"])
    assert kwargs["env"]["PYTHONUTF8"] == "1"
    assert kwargs["env"]["IDF_PATH"] == "idf-checkout"
    assert os.environ["PYTHONUTF8"] == "0"


@pytest.mark.parametrize("action", ["build", "upload"])
def test_wired_idf_commands_resolve_config_dependent_components(tmp_path, monkeypatch, action):
    calls = []
    monkeypatch.setattr(embedded, "find_program", lambda *names: "idf.py")
    monkeypatch.setattr(embedded, "run_command", lambda command, *args, **kwargs: calls.append(command))
    manager = Esp32IdfManager(tmp_path, wired=True)
    if action == "build":
        manager.build()
    else:
        manager.upload()
    assert calls == [
        ["idf.py", "reconfigure"],
        ["idf.py", "reconfigure"],
        ["idf.py", "build" if action == "build" else "flash"],
    ]


@requires_repo_assets
def test_idf_target_is_persisted_and_reapplied_before_build_and_upload(tmp_path, monkeypatch):
    monkeypatch.setenv("CXCP_SRC_PATH", str(REPO_ROOT))
    monkeypatch.setattr(embedded, "find_program", lambda *names: "idf.py")
    calls = []

    def fake_run(command, cwd, **kwargs):
        calls.append(command)
        if "set-target" in command:
            (cwd / "sdkconfig").write_text(
                f'CONFIG_IDF_TARGET="{command[-1]}"\n', encoding="utf-8"
            )
        elif command[-1] in ("build", "flash", "reconfigure"):
            sdkconfig = (cwd / "sdkconfig").read_text(encoding="utf-8")
            assert "CONFIG_EXAMPLE_CONNECT_ETHERNET=y" in sdkconfig

    monkeypatch.setattr(embedded, "run_command", fake_run)
    document = {
        "name": "chip", "target": "esp32", "framework": "esp_idf",
        "idf_target": "ESP32S3", "ethernet": {"driver": "ETHERNET"},
    }
    generator = _model(tmp_path, document)
    generator.build()
    assert calls[:2] == [
        ["idf.py", "--project-dir", str(generator.output_path), "set-target", "esp32s3"],
        ["idf.py", "reconfigure"],
    ]
    assert json.loads(generator.state.state_file.read_text())["idf_target"] == "esp32s3"
    generator.upload()
    assert sum("set-target" in command for command in calls) == 1

    document["idf_target"] = "esp32c3"
    generator.project_config_file.write_text(json.dumps(document), encoding="utf-8")
    # Simulate another CLI invocation without allowing an older object's destructor
    # to overwrite the new state.
    generator.state.save()
    del generator
    generator = AppGenerator(str(tmp_path / "model.json"), select_board=False)
    generator.upload()
    assert [command[-1] for command in calls if "set-target" in command] == [
        "esp32s3", "esp32c3",
    ]
    sdkconfig = generator.output_path / "sdkconfig"
    sdkconfig.write_text('CONFIG_IDF_TARGET="esp32"\n', encoding="utf-8")
    generator.build()
    assert [command[-1] for command in calls if "set-target" in command] == [
        "esp32s3", "esp32c3", "esp32c3",
    ]


@requires_repo_assets
@pytest.mark.parametrize("action", ["build", "upload"])
def test_idf_missing_target_warns_and_invalidates_previous_selection(tmp_path, monkeypatch, caplog, action):
    monkeypatch.setenv("CXCP_SRC_PATH", str(REPO_ROOT))
    calls = []
    monkeypatch.setattr(embedded, "find_program", lambda *names: "idf.py")
    monkeypatch.setattr(embedded, "run_command", lambda command, *args, **kwargs: calls.append(command))
    generator = _model(tmp_path, {"target": "esp32", "framework": "esp_idf"})
    generator.state.state["idf_target"] = "esp32s3"
    getattr(generator, action)()
    assert "No idf_target configured" in caplog.text
    assert "incompatible with the actual hardware" in caplog.text
    assert not any("set-target" in command for command in calls)
    assert "idf_target" not in json.loads(generator.state.state_file.read_text())


@requires_repo_assets
def test_idf_target_reapplies_wifi_settings_after_sdkconfig_reset(tmp_path, monkeypatch):
    monkeypatch.setenv("CXCP_SRC_PATH", str(REPO_ROOT))
    generator = _model(tmp_path, {
        "target": "esp32", "framework": "esp_idf", "idf_target": "esp32s3",
        "ethernet": {"wifi_ssid": "network", "wifi_password": "secret"},
    })

    def reset_sdkconfig(manager, target):
        (manager.project_path / "sdkconfig").write_text(
            f'CONFIG_IDF_TARGET="{target}"\n', encoding="utf-8"
        )

    monkeypatch.setattr(Esp32IdfManager, "set_target", reset_sdkconfig)
    monkeypatch.setattr(Esp32IdfManager, "build", lambda manager: None)
    generator.build()
    sdkconfig = (generator.output_path / "sdkconfig").read_text(encoding="utf-8")
    assert "CONFIG_EXAMPLE_CONNECT_WIFI=y" in sdkconfig
    assert 'CONFIG_EXAMPLE_WIFI_SSID="network"' in sdkconfig
    assert 'CONFIG_EXAMPLE_WIFI_PASSWORD="secret"' in sdkconfig


@requires_repo_assets
def test_failed_idf_target_selection_clears_previous_state(tmp_path, monkeypatch):
    monkeypatch.setenv("CXCP_SRC_PATH", str(REPO_ROOT))
    generator = _model(tmp_path, {
        "target": "esp32", "framework": "esp_idf", "idf_target": "esp32c3",
    })
    generator.state.state["idf_target"] = "esp32s3"
    generator.state.save()

    def fail(*args):
        raise RuntimeError("idf failed")

    monkeypatch.setattr(Esp32IdfManager, "set_target", fail)
    with pytest.raises(RuntimeError, match="idf failed"):
        generator.build()
    assert "idf_target" not in json.loads(generator.state.state_file.read_text())


@requires_repo_assets
def test_a2l_requires_built_elf_and_uses_its_symbols(tmp_path, monkeypatch):
    monkeypatch.setenv("CXCP_SRC_PATH", str(REPO_ROOT))
    generator = _model(
        tmp_path,
        {
            "name": "early_a2l",
            "target": "pico",
            "optional_commands": ["GET_VERSION"],
            "measurements": [{"name": "alpha", "type": "float"}],
            "groups": [
                {
                    "name": "tick",
                    "event": 0,
                    "interval_ms": 7,
                    "measurements": ["alpha"],
                },
            ],
        },
    )
    with pytest.raises(FileNotFoundError, match="build the project first"):
        generator.create_a2l_artifacts(force=True)

    generator.elf_file.parent.mkdir(parents=True)
    generator.elf_file.write_bytes(b"ELF placeholder")
    monkeypatch.setattr(
        "pyxcp_appgen.main.utils.load_symbol_addresses_from_elf",
        lambda path, names: {"xcp_measurement_0": 0x20003100},
    )
    generator.create_a2l_artifacts(force=True)

    a2l_text = generator.a2l_file.read_text(encoding="utf-8")
    assert "/begin MEASUREMENT alpha" in a2l_text
    assert "ECU_ADDRESS 0x20003100" in a2l_text
    assert "ADDR_EPK" not in a2l_text

    recorder = json.loads(generator.xcp_rec_config_file.read_text(encoding="utf-8"))
    entry = recorder["daq_lists"][0]["measurements"][0]
    assert entry[0] == "alpha"
    assert entry[1] == 0x20003100

    address_map = json.loads(
        (generator.output_path / "address_map.json").read_text(encoding="utf-8"),
    )
    assert address_map["alpha"] == 0x20003100


def test_find_boot_volume_returns_optional_path():
    result = find_boot_volume()
    assert result is None or isinstance(result, Path)
