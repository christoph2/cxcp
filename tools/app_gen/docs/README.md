# pyxcp-appgen

cXCP/pyXCP code generator and build frontend for Arduino boards, native PCs,
Raspberry Pi Picos and ESP32 modules.

## Overview

`pyxcp-appgen` generates source code and A2L files from a JSON project model.
The default target remains Arduino: it compiles and uploads a sketch through
`arduino-cli`. The optional PC target emits a native CMake project using
XCP-on-Ethernet. Dedicated microcontroller targets
exist for the **Raspberry Pi Pico** (Pico SDK, SXI over USB-CDC) and the
**ESP32** (either PlatformIO/Arduino-framework or native ESP-IDF/Ethernet).

## Installation

```bash
pip install -e .
```

## Usage

```bash
pyxcp-appgen [-v|--verbose] [--port COM4] [--fqbn arduino:avr:uno] <model.json> [generate|build|a2l|upload|clean|migrate|save-defaults] [--force]
```

| Command    | Description                                      |
|------------|--------------------------------------------------|
| `generate` | Generate sources for the configured target       |
| `build`    | Build through `arduino-cli` or CMake             |
| `a2l`      | Generate A2L + pyXCP recorder configuration      |
| `upload`   | Flash/upload firmware onto the board             |
| `clean`    | Remove the target's build artifacts               |
| `migrate`  | Rewrite the JSON model in place using the V2 format |
| `save-defaults` | Complete the model and store it as an editable V2 template |

Flags:
- `--port`: Serial port of the board (e.g., `COM4`).
- `--fqbn`: Fully qualified board name for `arduino-cli` (e.g., `arduino:avr:uno`).
- `-v`, `--verbose`: Pass verbose mode to `arduino-cli` for builds and uploads
  and display its output. The flag may also follow the command.

Omitting a command runs the full chain: `generate` → `build` → `a2l`.

## Embedded targets: Raspberry Pi Pico and ESP32

| Target   | Backend                          | Transport          | Build via            | Upload / flash                                |
|----------|----------------------------------|--------------------|----------------------|-----------------------------------------------|
| `pico`   | Pico SDK (CMake + arm-none-eabi) | SXI over USB-CDC   | CMake/Ninja          | Copy the UF2 onto the BOOTSEL volume `RPI-RP2` |
| `esp32`  | PlatformIO (`framework: "platformio"`) | SXI or BTH  | `pio run -e xcp_app` | `pio run -t upload`, optionally `--port COMx`  |
| `esp32`  | ESP-IDF (`framework: "esp_idf"`) | ETH (UDP)          | `idf.py build`       | `idf.py flash [-p PORT]`                       |

Prerequisites — all embedded builds additionally require `CXCP_SRC_PATH`:

- **Pico**: install the [Pico SDK](https://www.raspberrypi.com/documentation/pico-sdk/getting_started.html),
  export `PICO_SDK_PATH`, and have an arm-none-eabi toolchain plus Ninja on
  PATH (Ninja is selected automatically when present).
- **ESP32/PlatformIO**: `pip install platformio`; boards are configured with
  the espressif32 platform automatically.
- **ESP32/ESP-IDF**: open an exported ESP-IDF terminal so `IDF_PATH` and
  `idf.py` exist; the generated project reuses the repository's
  `examples/ESP32` baseline `sdkconfig` (chip target esp32-s3 — adapt with
  `idf.py menuconfig`/`set-target` for other modules). Build and flash commands
  run with Python UTF-8 mode enabled without changing the parent environment.

What `generate` produces per backend:

- **pico**: a standalone CMake project (`CMakeLists.txt`, `main.c`, TinyUSB
  descriptors copied from the cXCP example) referencing cXCP sources through
  `CXCP_SRC_PATH` at configure time. Flash by holding BOOTSEL while plugging
  in the board; `upload` copies `build/*.uf2` to the appearing `RPI-RP2`
  volume — no extra tools needed.
- **esp32/platformio**: a PlatformIO project with generated application code
  under `src/`. It compiles cXCP sources from
  `CXCP_SRC_PATH` using the generated `xcp_config.h`. For SXI, the generated
  pre-build script enables USB CDC on ESP32-S2/S3/C3 boards based on their
  PlatformIO MCU setting unless the board already configures CDC; the classic
  ESP32 uses UART.
- **esp32/esp_idf**: a standard IDF component layout (`main/application.c`,
  component CMakeLists) linking real cXCP sources via `${CXCP_SRC_PATH}`;
  networking bootstrapping mirrors `examples/ESP32`. The generated Kconfig
  supplies task stack-size and priority settings for the ESP32 hardware adapter.

PC and embedded projects generate actual measurement variables and resolve their
addresses from the built binary. They do not provide Flash Emulator storage or
PAG hooks. Hand edits inside generated trees are overwritten on regeneration.

Limitations: CAN has no vendored driver setup for either esp32 backend
(vendor libraries required — use the generic `arduino` target there); XCP-on-
Ethernet exists only for ESP-IDF; the Pico provides SXI exclusively. Ready-made
model examples live next to this document in `examples/pico_sxi.json`,
`examples/esp32_platformio.json` and `examples/esp32_esp_idf.json`.

## Configuration format (V2)

The generator reads a flat JSON project model. All data-model keys live at the
top level; the historical nested `project.module.*` form (V1) is still accepted
and converted automatically — run `migrate` to rewrite a file into the V2 shape.
Schema details and the migration rules are documented in
`schema-v2-proposal.md`; the parameter inventory of the legacy format lives in
`config_parameter_overview.md`.

```json
{
  "name": "hello_xcp",
  "target": "pc",
  "transport": "ETH",
  "output_dir": "generated/engine_pc",
  "ethernet": { "port": 5555 },
  "optional_commands": ["GET_VERSION", "GET_ID", "ALLOC_DAQ"],
  "protocol": {
    "block_mode": { "slave": true, "master": { "max_bs": 2, "min_st": 0 } },
    "seed_and_key_external_function": "SeedNKeyXcp.dll"
  },
  "measurements": [
    { "name": "engine_speed", "type": "float", "unit": "km/h", "min": 0, "max": 250 }
  ],
  "characteristics": [
    { "name": "params.limit", "type": "uint16", "value": "0", "min": 0, "max": 2000 }
  ],
  "groups": [
    { "name": "mainloop", "event": 0, "interval_ms": 15,
      "measurements": ["engine_speed"] }
  ]
}
```

A bare `{}` also works: it produces the default arduino/SXI target with one
demo measurement and one `default_event` group.

Key facts:

- `target` is one of `"arduino"` (default), `"pc"`, `"pico"` or `"esp32"`.
- `transport` selects the cXCP transport layer. Every transport (`SXI`,
  `CAN`, `ETH`, `BTH`) is available on the generic `arduino` target; the
  other targets are constrained by their platform support:
  - `pc`: `ETH` only (enforced default).
  - `pico`: `SXI` only (USB-CDC via TinyUSB); default `SXI`.
  - `esp32`: depends on the backend chosen with `framework`
    (`"platformio"`, the default — supports `SXI`/`BTH`; `"esp_idf"` —
    supports `ETH`). Defaults follow the selected framework.
- `framework` applies to `target: "esp32"` only: `"platformio"` (Arduino
  framework through PlatformIO Core) or `"esp_idf"` (native ESP-IDF project).
- `idf_target` optionally selects the ESP-IDF chip, for example `"esp32s3"`
  or `"esp32"` (case-insensitive). It is only valid for ESP-IDF. Build and
  upload run `idf.py set-target` when the selection changes or the saved
  configuration no longer matches, and record successful selection in
  `.project-state.json`. ESP-IDF clears the build directory and regenerates
  `sdkconfig` (saving the old file as `sdkconfig.old`), so other menuconfig
  settings must be reapplied; the generator reapplies its network settings.
  Without `idf_target`, a warning is emitted: ESP-IDF may use an existing
  configuration or select a default that does not match the hardware.
- `ethernet` configures `"port"` (1–65535, default 5555), `"driver"`
  (`"WIFI"` by default, or `"ETHERNET"`), `"wifi_ssid"` and
  `"wifi_password"` (both default to empty strings). The port is also used
  by PC builds and can be overridden at runtime with `-p`. Wi-Fi settings
  apply to Arduino and ESP32 Ethernet targets; a warning is emitted if both
  credentials are empty. `"mac_address"` optionally stores six
  colon-separated hexadecimal octets in the model, but is not yet applied.
  ESP-IDF projects synchronize the selected interface and Wi-Fi credentials
  into `sdkconfig` on generation; other `sdkconfig` options are preserved.
  Ethernet hardware and PHY configuration remain the responsibility of
  ESP-IDF's `menuconfig`. The JSON model and generated files contain Wi-Fi
  credentials in plain text and should not be committed.
  For wired ESP-IDF, use the generator's `build` or `upload` command so
  Ethernet component dependencies are resolved after Kconfig is updated.
- `board` names the concrete module: for `pico` it becomes `PICO_BOARD`
  (default `"pico"`); for `esp32` with PlatformIO it is the board id passed
  to `platformio.ini` (default `"esp32doit-devkit-v1"`; native-USB boards
  like `"esp32-s3-devkitc-1"` profit from the generated CDC-on-boot flags).
  It may also be overridden per run with `--board`. The key is rejected for
  `arduino`/`pc` targets and for the `esp_idf` backend (sdkconfig rules).
- `protocol` configures the A2L XCP protocol version, packet sizes, and
  `timeouts` (`t1` through `t7`, in milliseconds). `max_cto` and `max_dto`
  also configure cXCP (`max_cto`: 8–255 bytes, `max_dto`: 8–65531 bytes);
  the SXI byte-length header limits DTOs to 255 bytes and classic CAN uses
  8 bytes regardless. Actual transport and target memory limits also apply.
  `block_mode.slave` enables slave block mode, while a positive
  `block_mode.master.max_bs` enables master block mode and `DOWNLOAD_NEXT`;
  `master.min_st` defaults to zero. Both master parameters are bytes.
  `seed_and_key_external_function` optionally names the master's external
  Seed & Key library in the A2L; it does not implement or enable slave security.
  The A2L includes CAN identifiers for CAN targets. Ethernet endpoint, PAG,
  PGM and STIM descriptions are omitted where the model does not provide
  sufficient information to describe them reliably.
- `output_dir` is relative to the model file and applies to all targets.
  Defaults: `sketch/` (arduino) and `generated/<name>/` (pc, pico, esp32). On
  the Arduino
  target the generated sketch main file always carries the output folder's name
  (`sketch/sketch.ino` by default, e.g. `generated/arduino/arduino.ino` for a
  custom `output_dir`), because `arduino-cli` requires folder and main file to
  match; `build` regenerates missing or stale sources first and removes an
  obsolete `sketch.ino` left over from earlier versions.
- `groups[]` are the DAQ event channels: each group defines its event number
  (`event`, auto-assigned when omitted), trigger cadence (`interval_ms`), and
  member measurements. Event numbers must be 0–254; unused numbers reserve
  empty event slots. Intervals must fit the XCP 8-bit cycle in 1, 10, 100 or
  1000 ms units, or be zero for a non-cyclic event. Module `IF_DATA`, A2L
  `REF_MEASUREMENT`/`DAQ_EVENT` annotations and the recorder configuration
  are derived from these memberships. Generated event channels are DAQ-only;
  the recorder's `stim` setting does not enable STIM in the slave. Arduino
  application code must trigger events at the configured cadence.
- Explicit `segments[]` describe memory in the A2L `MOD_PAR`; they do not
  allocate memory or provide calibration paging in generated applications. A
  segment's `size` must equal `page_size * pages`; RAM segments must have one
  page. `type` is one of `FLASH`, `EEPROM`, or `RAM`; optional `write_size` and
  `blocks` both default to 1. Numeric fields accept JSON numbers or `0x`-prefixed
  strings. `protected_pages` lists pages whose XCP write access is `NOT_ALLOWED`
  in the A2L; `checksum` is emitted into the A2L `MOD_PAR` block.

### Measurement symbols

Run `build` before `a2l`: measurement addresses come from the executable's
ELF symbols, or PE/COFF and PDB symbols on Windows (`objutils.pecoff.PeParser`).
PC and MCU projects generate symbols named `xcp_measurement_<index>`; Arduino
uses the measurement name. The A2L, recorder configuration, and PC/MCU
`address_map.json` use the same addresses. Missing binaries or symbols are
errors; configured measurement addresses do not override the binary. Generated
PC and MCU mappers require address extension zero and 32-bit addresses.
Windows uses PE RVAs, which the runtime mapper converts to addresses at the
actual image base, including with ASLR. The generated MSVC project emits a PDB.
The macOS hardware mapper does not currently support these addresses.

Windows PC projects may specify an alternative PE and symbol aliases:

```json
{
  "pe_symbols": {
    "file": "generated/engine_pc/build/Debug/engine.exe",
    "aliases": { "engine.speed": "speed_symbol" },
    "required": true
  }
}
```

`file` is relative to the model unless absolute and must be the executable
being used. Lookup uses a measurement's `pe_symbol`, then its alias, then its
generated symbol. Legacy `rva_base` must be zero and `required` must be true;
virtual-address fallback is no longer supported.

The generated PC project contains `CMakeLists.txt`, `main.cpp`,
`application.cpp`, `xcp_config.h`, A2L, recorder configuration, and address
map. Build it with:

```bash
export CXCP_SRC_PATH=/path/to/cxcp  # PowerShell: $env:CXCP_SRC_PATH = 'C:\path\to\cxcp'
pyxcp-appgen model.json
# or: cmake -S generated/engine_pc -B generated/engine_pc/build
#     cmake --build generated/engine_pc/build
```

### Legacy V1 models

The historical nested form (`project.module.*`, including the `project.modules`
list, `id` in place of `name`, `ref_measurements`, `event_num`, and the
`arduino.transport` / `pc.transport` / `pc.segments` / `pc.pe_symbols` blocks)
is still loaded and converted automatically. `migrate` rewrites such a file
into the flat V2 shape; `save-defaults` always stores the completed model as
V2. Dropped legacy-only fields (for example `typedefs`,
`compu_methods`, `read_write`) never influenced any generated artifact — see
`config_parameter_overview.md` for the full inventory.

### Required cXCP header

Set the environment variable `CXCP_SRC_PATH` to the root of the cXCP repository. The Arduino target copies and tracks `tools/xcp.h` in `sketch/`; PC, Pico and both ESP32 backends compile the repository sources directly. Pico also copies TinyUSB descriptors, and ESP-IDF copies a baseline `sdkconfig`.

### cXCP configuration defaults

`pyxcp_appgen` keeps a single source of truth for cXCP options in `xcp_config_defaults.json` at the repository root (names, types, default values, enums, group). On generation, this JSON is rendered into `sketch/xcp_config.h`; edit the JSON instead of the header and re-run the generator.

### Optional XCP services

The top-level `optional_commands` field selects the optional XCP services in
the generated `xcp_config.h`. Names are case-insensitive and normalized to
uppercase. When the field is omitted, the generator initializes it from the
enabled optional-command defaults in `xcp_config_defaults.json`; `save-defaults`
persists that list in the model.

When the field is present, it is authoritative: every listed service gets its
`XCP_ENABLE_<SERVICE>` switch set to `XCP_ON`, and every supported but omitted
service gets `XCP_OFF`, regardless of its previous default. The generator also
enables the corresponding CAL, PAG, DAQ, or PGM command group when a service
from that group is selected. Unknown names, duplicates, and non-list values
are rejected.

Available names, grouped here for readability:

| Group | Service names |
|---|---|
| Standard | `BUILD_CHECKSUM`, `GET_COMM_MODE_INFO`, `GET_ID`, `GET_SEED`, `GET_VERSION`, `SET_MTA`, `SET_REQUEST`, `SHORT_UPLOAD`, `UNLOCK`, `UPLOAD`, `USER_CMD` |
| Calibration | `DOWNLOAD_MAX`, `DOWNLOAD_NEXT`, `MODIFY_BITS`, `SHORT_DOWNLOAD` |
| Paging | `COPY_CAL_PAGE`, `GET_PAGE_INFO`, `GET_PAG_PROCESSOR_INFO`, `GET_SEGMENT_INFO`, `GET_SEGMENT_MODE`, `SET_SEGMENT_MODE` |
| DAQ | `ALLOC_DAQ`, `ALLOC_ODT`, `ALLOC_ODT_ENTRY`, `FREE_DAQ`, `GET_DAQ_CLOCK`, `GET_DAQ_EVENT_INFO`, `GET_DAQ_LIST_INFO`, `GET_DAQ_LIST_MODE`, `GET_DAQ_PROCESSOR_INFO`, `GET_DAQ_RESOLUTION_INFO`, `READ_DAQ`, `SET_DAQ_LIST_MODE`, `WRITE_DAQ_MULTIPLE` |
| Programming | `GET_PGM_PROCESSOR_INFO`, `GET_SECTOR_INFO`, `PROGRAM_FORMAT`, `PROGRAM_MAX`, `PROGRAM_NEXT`, `PROGRAM_PREPARE`, `PROGRAM_VERIFY` |

For example:

```json
{
  "optional_commands": [
    "get_version",
    "get_id",
    "download_max",
    "alloc_daq",
    "alloc_odt",
    "alloc_odt_entry"
  ]
}
```

The generator rejects combinations that CXCP cannot support: `GET_SEED` and
`UNLOCK` must be selected together; master block mode requires `DOWNLOAD_NEXT`;
DAQ allocation commands require dynamic DAQ lists, with `ALLOC_ODT` requiring
`ALLOC_DAQ` and `ALLOC_ODT_ENTRY` requiring `ALLOC_ODT`; and
`WRITE_DAQ_MULTIPLE` requires `XCP_MAX_CTO` of at least 10. DAQ commands are
also invalid when DAQ lists are disabled and no predefined lists are enabled.
Other compile-time constraints from `inc/xcp.h` continue to apply.

## Project structure

```
tools/app_gen/
├── src/pyxcp_appgen/   # Python package
│   └── templates/      # Mako templates
├── tests/              # pytest tests
├── docs/               # Documentation
├── examples/           # Example projects and scripts
└── pyproject.toml
```
