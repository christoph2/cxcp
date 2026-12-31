# pyxcp-appgen

Arduino and native-PC cXCP/pyXCP code generator and build frontend.

## Overview

`pyxcp-appgen` generates source code and A2L files from a JSON project model.
The default target remains Arduino: it compiles and uploads a sketch through
`arduino-cli`. The optional PC target emits a native CMake project backed by
the cXCP Flash Emulator and XCP-on-Ethernet.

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
| `upload`   | Upload an Arduino sketch (Arduino only)          |
| `clean`    | Remove the target's build artifacts               |
| `migrate`  | Rewrite the JSON model in place using the V2 format |
| `save-defaults` | Complete the model and store it as an editable V2 template |

Flags:
- `--port`: Serial port of the board (e.g., `COM4`).
- `--fqbn`: Fully qualified board name for `arduino-cli` (e.g., `arduino:avr:uno`).
- `-v`, `--verbose`: Pass verbose mode to `arduino-cli` for builds and uploads
  and display its output. The flag may also follow the command.

Omitting a command runs the full chain: `generate` → `build` → `a2l`.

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
  "optional_commands": ["GET_VERSION", "GET_ID", "ALLOC_DAQ"],
  "measurements": [
    { "name": "engine_speed", "type": "float", "unit": "km/h", "min": 0, "max": 250 }
  ],
  "characteristics": [
    { "name": "params.limit", "type": "uint16", "value": "0", "min": 0, "max": 2000 }
  ],
  "groups": [
    { "name": "mainloop", "event": 0, "interval_ms": 15,
      "measurements": ["engine_speed"] }
  ],
  "segments": [
    { "name": "calibration", "type": "FLASH", "base_address": "0x80000000",
      "size": "0x4000", "page_size": "0x2000", "sector_size": "0x100",
      "checksum": { "type": "XCP_CRC_16_CITT", "max_block_size": "0xFFFF" },
      "protected_pages": [1] },
    { "name": "measurements", "type": "RAM", "base_address": "0x20000000",
      "size": "0x1000" }
  ]
}
```

A bare `{}` also works: it produces the default arduino/SXI target with one
demo measurement, one `default_event` group, and the default segment layout.

Key facts:

- `target` is `"arduino"` (default) or `"pc"`.
- `transport` selects the cXCP transport layer: `SXI` (default for arduino),
  `CAN`, `ETH`, or `BTH`. The PC target supports only `ETH`.
- `protocol` contains `version`, `max_cto`, `max_dto` and `timeouts` (`t1`
  through `t7`, in milliseconds). Missing values receive defaults; the block is
  retained during migration. These values are not yet used by A2L generation
  or the generated cXCP configuration.
- `output_dir` is relative to the model file and applies to **both** targets.
  Defaults: `sketch/` (arduino) and `generated/<name>/` (pc). On the Arduino
  target the generated sketch main file always carries the output folder's name
  (`sketch/sketch.ino` by default, e.g. `generated/arduino/arduino.ino` for a
  custom `output_dir`), because `arduino-cli` requires folder and main file to
  match; `build` regenerates missing or stale sources first and removes an
  obsolete `sketch.ino` left over from earlier versions.
- `groups[]` are the DAQ event channels: each group defines its event number
  (`event`, auto-assigned when omitted), trigger cadence (`interval_ms`), and
  member measurements. A2L `REF_MEASUREMENT`/`DAQ_EVENT` annotations and the
  recorder configuration are derived from these memberships.
- `segments[]` describe the memory layout once; they drive both the generated
  Flash Emulator C code (pc target) and the A2L `MOD_PAR` description. A
  segment's `size` must equal `page_size * pages`; RAM segments must have one
  page. `type` is one of `FLASH`, `EEPROM`, or `RAM`; optional `write_size` and
  `blocks` both default to 1. Numeric fields accept JSON numbers or `0x`-prefixed
  strings. `protected_pages` lists pages whose XCP write access is `NOT_ALLOWED`
  in the A2L; `checksum` is emitted into the A2L `MOD_PAR` block.

For PC, a measurement's stable virtual address is its `address` and its extension
is `extension`. If omitted, addresses are deterministically allocated from the
first RAM segment and written into the generated A2L/address map. All addresses
must fit a configured virtual segment. The emitted `address_map.json`, A2L, and
recorder config share this map, including for standalone `a2l` runs.

### Optional PE/COFF RVA symbol map

PC projects can optionally derive A2L addresses from PE/COFF symbols after a
Windows build. This uses `objutils.pecoff.PeParser` when it is installed; the
normal PC path has no dependency on this optional parser. PE values are always
treated as RVAs (the equivalent of `oj_coff_extract.py --no-image-base`):
COFF section-relative values are made relative to their section RVA and
preferred-image-base PDB values have their image base removed. Therefore A2L
addresses remain stable with PE32, PE32+, and ASLR.

The extracted RVA is added to the configured `rva_base`, then checked against
the Flash Emulator segments. This preserves the configured virtual-address
contract: the A2L still addresses emulator memory, never a process pointer or
ASLR-dependent load address.

```json
{
  "pe_symbols": {
    "file": "generated/engine_pc/build/Debug/engine.exe",
    "rva_base": "0x20000000",
    "aliases": { "engine.speed": "speed_symbol" },
    "required": true
  }
}
```

`pe_symbols` is a top-level key and requires `target: "pc"`. `file` is relative
to the JSON model unless absolute. Measurements use their `pe_symbol`, an
`aliases` value, or their name (in that order). `rva_base` defaults to zero; set
it so the resulting addresses fit a configured segment. `required` defaults to
true and gives a clear error for missing symbols; use false to retain
configured/emulator addresses for unavailable symbols. Run `a2l` after the PE
exists to refresh the A2L, recorder config, and address map.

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

Set the environment variable `CXCP_SRC_PATH` to the root of the cXCP repository so `tools/xcp.h` can be copied into `sketch/` and tracked. The generator will copy it automatically when missing or changed.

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
