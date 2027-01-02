import os
from pathlib import Path

Import("env")

root_value = os.environ.get("CXCP_SRC_PATH")
if not root_value:
    raise RuntimeError("CXCP_SRC_PATH must point to the cXCP repository root.")
root = Path(root_value)
if not (root / "inc" / "xcp.h").is_file():
    raise RuntimeError(f"CXCP_SRC_PATH='{root}' does not contain inc/xcp.h.")

sources = [
    "xcp.c",
    "xcp_checksum.c",
    "xcp_daq.c",
    "xcp_state_machine.c",
    "xcp_resume.c",
    "xcp_timecorr.c",
    "xcp_util.c",
    "hw/arduino/hw.cpp",
% if transport == "SXI":
    "tl/sxi/xcp_tl.c",
    "tl/sxi/arduino_serial.cpp",
    "tl/xcp_tl_timeout.c",
% else:
    "tl/bt/ardbt.cpp",
% endif
]
for source in sources:
    if not (root / "src" / source).is_file():
        raise RuntimeError(f"Missing cXCP source: {root / 'src' / source}")

include_paths = [str(root / "inc"), "$PROJECT_DIR"]
% if transport == "BTH":
framework = Path(env.PioPlatform().get_package_dir("framework-arduinoespressif32"))
include_paths.append(str(framework / "libraries" / "BluetoothSerial" / "src"))
% endif
env.Prepend(CPPPATH=include_paths)
env.BuildSources(
    "$BUILD_DIR/cxcp",
    str(root / "src"),
    src_filter=["-<*>"] + [f"+<{source}>" for source in sources],
)
