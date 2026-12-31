import json
import logging
import subprocess
from enum import Enum
from hashlib import sha256
from pathlib import Path
from typing import Any, TypedDict

from objutils.elf import ElfParser

from pyxcp_appgen.cxcp_config_defaults import (
    default_optional_commands,
    normalize_optional_commands,
)
from pyxcp_appgen.model import PROTOCOL_DEFAULT


class ByteOrder(Enum):
    LITTLE_ENDIAN = "BYTE_ORDER_MSB_LAST"
    BIG_ENDIAN = "BYTE_ORDER_MSB_FIRST"

    @classmethod
    def from_string(cls, s: str) -> "ByteOrder":
        s = s.lower()
        if s == "<":
            return cls.LITTLE_ENDIAN
        elif s == ">":
            return cls.BIG_ENDIAN
        raise ValueError(f"Unknown byte order: {s}")


# Type definitions for clarity
# Single source of truth for every data type used across generators:
#   asam - A2L dataType keyword (MEASUREMENT/CHARACTERISTIC blocks)
#   code - pyXCP recorder type code (xcp_rec_config.json)
#   c    - C type used in generated sources
#   size - object size in bytes (address allocation)
#   init - C initializer literal
class TypeSpec(TypedDict):
    asam: str
    code: str
    c: str
    size: int
    init: str


TYPE_TABLE: dict[str, TypeSpec] = {
    "uint8": {"asam": "UBYTE", "code": "U8", "c": "uint8_t", "size": 1, "init": "0"},
    "int8": {"asam": "SBYTE", "code": "I8", "c": "int8_t", "size": 1, "init": "0"},
    "uint16": {
        "asam": "UWORD",
        "code": "U16",
        "c": "uint16_t",
        "size": 2,
        "init": "0U",
    },
    "int16": {"asam": "SWORD", "code": "I16", "c": "int16_t", "size": 2, "init": "0"},
    "uint32": {
        "asam": "ULONG",
        "code": "U32",
        "c": "uint32_t",
        "size": 4,
        "init": "0UL",
    },
    "int32": {"asam": "SLONG", "code": "I32", "c": "int32_t", "size": 4, "init": "0"},
    "uint64": {
        "asam": "A_UINT64",
        "code": "U64",
        "c": "uint64_t",
        "size": 8,
        "init": "0ULL",
    },
    "int64": {"asam": "A_INT64", "code": "I64", "c": "int64_t", "size": 8, "init": "0"},
    "float16": {
        "asam": "FLOAT16_IEEE",
        "code": "F16",
        "c": "float",
        "size": 2,
        "init": "0.0",
    },
    "float": {
        "asam": "FLOAT32_IEEE",
        "code": "F32",
        "c": "float",
        "size": 4,
        "init": "0.0f",
    },
    "double": {
        "asam": "FLOAT64_IEEE",
        "code": "F64",
        "c": "double",
        "size": 8,
        "init": "0.0",
    },
}

TYPES: dict[str, str] = {name: spec["asam"] for name, spec in TYPE_TABLE.items()}
TYPE_MAP_A2L: dict[str, str] = {name: spec["code"] for name, spec in TYPE_TABLE.items()}
INITIALIZERS: dict[str, str] = {name: spec["init"] for name, spec in TYPE_TABLE.items()}
C_TYPES: dict[str, str] = {name: spec["c"] for name, spec in TYPE_TABLE.items()}
TYPE_SIZES: dict[str, int] = {name: spec["size"] for name, spec in TYPE_TABLE.items()}

# A2L MOD_COMMON block: byte order comes from the detected target endianness,
# alignment constants are architectural defaults (see
# docs/config_parameter_overview.md).
MOD_COMMON_ALIGNMENT_DEFAULTS: dict[str, int] = {
    "alignment_byte": 1,
    "alignment_word": 2,
    "alignment_long": 4,
    "alignment_float16_ieee": 2,
    "alignment_float32_ieee": 4,
    "alignment_float64_ieee": 8,
    "alignment_int64": 8,
}
MOD_COMMON_ALIGNMENTS = tuple(
    (key.upper().replace("_", " "), value)
        for key, value in MOD_COMMON_ALIGNMENT_DEFAULTS.items()
)
MOD_COMMON_DEFAULT_BYTE_ORDER = ByteOrder.LITTLE_ENDIAN.value


def check_program(prog: str, args=None) -> str | None:
    """Checks if a program can be executed successfully.

    Returns the output of the program if successful, None otherwise.
    """
    if args is None:
        args = []
    try:
        result = subprocess.check_output([prog] + args, text=True)
        return result
    except (subprocess.CalledProcessError, FileNotFoundError):
        return None


def sha256_hash_of_file(file_name: str | Path) -> str | None:
    """Calculates the SHA256 hash of a file."""
    file_path = Path(file_name)
    if not file_path.exists():
        logging.getLogger("rich").info(f"File {file_name} does not exist.")
        return None
    with file_path.open("rb") as f:
        return sha256(f.read()).hexdigest()


def get_byte_order_from_elf(elf_file: Path) -> str | None:
    """Determines the byte order of an ELF file."""
    if not elf_file.exists():
        logging.getLogger("rich").info(f"ELF file {elf_file} does not exist.")
        return None
    try:
        ep = ElfParser(str(elf_file))
        byte_order = ByteOrder.from_string(ep.endianess).value
        ep.close()
        return byte_order
    except Exception as e:
        logging.getLogger("rich").error(f"Failed to get byte order from ELF: {e}")
        return None


def get_byte_order_from_pe(pe_file: Path) -> ByteOrder:
    """Determines the byte order of a PE file."""
    pe_file = Path(pe_file)
    return ByteOrder.LITTLE_ENDIAN  # For the sake of simplicity,
    # assume PE files are little-endian.


def load_symbol_addresses_from_elf(elf_file: Path, symbol_list: list[str]) -> dict[
    str,
    int,
]:
    """Looks up symbol addresses in an ELF file."""
    logger = logging.getLogger("rich")
    if not symbol_list:
        logger.info("No measurement names found; skipping DWARF lookup.")
        return {}
    if not elf_file.exists():
        logger.warning(f"ELF file '{elf_file}' does not exist; skipping.")
        return {}

    try:
        ep = ElfParser(str(elf_file))
        symbols: Any = ep.symbols.fetch(symbol_list=symbol_list, group_by_section=False)
        symbol_addresses: dict[str, int] = {}
        for symbol in symbols:
            name = getattr(symbol, "symbol_name", None)
            value = getattr(symbol, "st_value", None)
            if isinstance(name, str) and isinstance(value, int):
                symbol_addresses[name] = value
        logger.info(f"Found {len(symbol_addresses)} ELF variable symbols.")

        missing = set(symbol_list) - set(symbol_addresses.keys())
        if missing:
            logger.info(f"Symbols not found in ELF: {sorted(missing)}")
        else:
            logger.info("All symbols found in ELF.")
        ep.close()
        return symbol_addresses
    except Exception as e:
        logger.error(f"ELF symbol query failed: {e}")
        raise


def _pe_parser_class() -> type[Any]:
    try:
        from objutils.pecoff import PeParser
    except ImportError as exc:
        raise RuntimeError(
            "PE symbol support requires objutils.pecoff.PeParser.",
        ) from exc
    return PeParser


def load_symbol_addresses_from_pe(pe_file: Path, symbol_list: list[str]) -> dict[
    str,
    int,
]:
    """Load PE symbols as RVAs, independent of the executable image base."""
    try:
        parser: Any = _pe_parser_class()(str(pe_file))
    except ImportError as exc:
        raise RuntimeError(
            "PE symbol support requires objutils.pecoff.PeParser.",
        ) from exc
    try:
        image_base = parser.image_base()
        sections = parser.sections
        result: dict[str, int] = {}
        for symbol in parser.symbols:
            name = symbol.get("name") if isinstance(symbol, dict) else getattr(
                symbol,
                "name",
                None,
            )
            if name not in symbol_list:
                continue
            value = symbol.get("value") if isinstance(symbol, dict) else getattr(
                symbol,
                "value",
                None,
            )
            section_number = (
                symbol.get("section_number")
                if isinstance(symbol, dict)
                else getattr(symbol, "section_number", None)
            )
            if section_number and 0 < section_number <= len(sections):
                section = sections[section_number - 1]
                virtual_address = (
                    section.get("virtual_address")
                    if isinstance(section, dict)
                    else getattr(section, "virtual_address", 0)
                )
                if isinstance(
                        name,
                        str,
                ) and value is not None and virtual_address is not None:
                    result[name] = int(value) + int(virtual_address)
            else:
                if isinstance(name, str) and value is not None:
                    result[name] = int(value) - int(image_base)
        return result
    finally:
        close = getattr(parser, "close", None)
        if close:
            close()


def validate_events(events: list[dict[str, Any]] | None) -> list[dict[str, Any]]:
    """Validates and completes event configuration."""
    logger = logging.getLogger("rich")
    if not events:
        logger.warning("No events configured. Adding default event.")
        return [{"name": "default_event", "number": 0, "interval": 10}]

    names: set[str] = set()
    numbers: set[int] = set()

    for event in events:
        name = event.get("name")
        if not name:
            raise ValueError("Event name is required.")
        if name in names:
            raise ValueError(f"Duplicate event name: {name}")
        names.add(name)

        number = event.get("number")
        if number is not None:
            if not isinstance(number, int) or number < 0:
                raise ValueError(
                    f"Event number must be a non-negative integer, got: {number}",
                )
            if number in numbers:
                raise ValueError(f"Duplicate event number: {number}")
            numbers.add(number)

    next_number = 0
    for event in events:
        if event.get("number") is None:
            while next_number in numbers:
                next_number += 1
            event["number"] = next_number
            numbers.add(next_number)
    return events


def validate_mod_common(mod_common: dict[str, Any] | None) -> dict[str, Any]:
    """Validates and completes mod_common configuration with defaults."""
    logger = logging.getLogger("rich")
    defaults: dict[str, str | int] = {"byte_order": MOD_COMMON_DEFAULT_BYTE_ORDER}
    defaults.update(MOD_COMMON_ALIGNMENT_DEFAULTS)
    if not mod_common:
        logger.warning("No mod_common configuration found. Adding defaults.")
        return defaults

    for key, value in defaults.items():
        if key not in mod_common:
            logger.info(f"Setting default for mod_common: '{key}': {value}")
            mod_common[key] = value
    return mod_common


def normalize_protocol(protocol: Any) -> dict[str, Any]:
    """Complete protocol settings without changing the supplied object."""
    if protocol is None:
        protocol = {}
    if not isinstance(protocol, dict):
        raise TypeError("'protocol' configuration must be an object.")
    result = dict(protocol)
    timeouts = result.get("timeouts", {})
    if not isinstance(timeouts, dict):
        raise TypeError("'protocol.timeouts' configuration must be an object.")
    result["timeouts"] = dict(timeouts)
    result.setdefault("version", PROTOCOL_DEFAULT.version)
    result.setdefault("max_cto", PROTOCOL_DEFAULT.max_cto)
    result.setdefault("max_dto", PROTOCOL_DEFAULT.max_dto)
    for key, maximum in (("max_cto", 255), ("max_dto", 65531)):
        value = result[key]
        if isinstance(value, bool) or not isinstance(value, int) or not 8 <= value <= maximum:
            raise ValueError(f"'protocol.{key}' must be an integer from 8 to {maximum}.")
    for key, value in PROTOCOL_DEFAULT.timeouts.as_dict().items():
        result["timeouts"].setdefault(key, value)
    block_mode = result.get("block_mode", {})
    if not isinstance(block_mode, dict):
        raise TypeError("'protocol.block_mode' must be an object.")
    slave = block_mode.get("slave", False)
    master = block_mode.get("master", {})
    if not isinstance(slave, bool) or not isinstance(master, dict):
        raise TypeError("'protocol.block_mode' requires a boolean slave and an object master.")
    master = {**{"max_bs": 0, "min_st": 0}, **master}
    for key in ("max_bs", "min_st"):
        value = master[key]
        if isinstance(value, bool) or not isinstance(value, int) or not 0 <= value <= 255:
            raise ValueError(f"'protocol.block_mode.master.{key}' must be an integer from 0 to 255.")
    result["block_mode"] = {**block_mode, "slave": slave, "master": master}
    seed_key = result.get("seed_and_key_external_function")
    if seed_key is not None and (
        not isinstance(seed_key, str) or not seed_key or len(seed_key.encode("utf-8")) > 255
        or any(ord(char) < 32 for char in seed_key)
    ):
        raise ValueError("'protocol.seed_and_key_external_function' must be a non-empty string of at most 255 characters.")
    return result


def protocol_packet_sizes(protocol: dict[str, Any], transport: str) -> tuple[int, int]:
    if transport == "CAN":
        return 8, 8
    if transport == "SXI" and protocol["max_dto"] > 255:
        raise ValueError("'protocol.max_dto' must not exceed 255 with the SXI byte-length header.")
    return protocol["max_cto"], protocol["max_dto"]


def effective_optional_commands(model: dict[str, Any]) -> list[str]:
    commands = list(model["optional_commands"])
    master = model["protocol"]["block_mode"]["master"]
    if master["max_bs"] > 0 and "DOWNLOAD_NEXT" not in commands:
        commands.append("DOWNLOAD_NEXT")
    return commands


def event_cycle(interval_ms: int) -> tuple[int, int, str]:
    """Encode an exact interval in the XCP event cycle/unit fields."""
    if isinstance(interval_ms, bool) or not isinstance(interval_ms, int) or interval_ms < 0:
        raise ValueError(f"Event interval {interval_ms!r} must be a non-negative integer in ms.")
    for scale, unit, suffix in ((1, 6, "1MS"), (10, 7, "10MS"), (100, 8, "100MS"), (1000, 9, "1S")):
        if interval_ms % scale == 0 and interval_ms // scale <= 255:
            return interval_ms // scale, unit, suffix
    raise ValueError(f"Event interval {interval_ms} ms cannot be represented by XCP's 8-bit cycle.")


def event_slots(groups: list[dict[str, Any]]) -> list[dict[str, Any] | None]:
    by_number = {}
    for group in groups:
        number = group["event"]
        name = group["name"]
        if not isinstance(name, str) or not name or len(name.encode("utf-8")) > 100 or any(ord(char) < 32 for char in name):
            raise ValueError("Event names must be non-empty strings of at most 100 UTF-8 bytes without control characters.")
        if isinstance(number, bool) or not isinstance(number, int) or not 0 <= number <= 254:
            raise ValueError(f"Event number {number!r} must be between 0 and 254.")
        if number in by_number:
            raise ValueError(f"Duplicate event number: {number}.")
        event_cycle(group["interval_ms"])
        by_number[number] = group
    if not by_number:
        raise ValueError("At least one DAQ event is required.")
    return [by_number.get(index) for index in range(max(by_number) + 1)]


def normalize_model(data_model: dict[str, Any], project_name: str = "xcp_app") -> dict[
    str,
    Any,
]:
    """Complete the compact model form without removing advanced configuration."""
    optional_commands = data_model.setdefault(
        "optional_commands",
        default_optional_commands(),
    )
    if not isinstance(optional_commands, list):
        raise ValueError("'optional_commands' must be a list of command names.")
    data_model["optional_commands"] = normalize_optional_commands(
        optional_commands,
    )

    project = data_model.setdefault("project", {})
    if not isinstance(project, dict):
        raise TypeError("'project' configuration must be an object.")

    name = project.setdefault("name", project_name)
    if not isinstance(name, str) or not name.strip():
        raise ValueError("'project.name' must be a non-empty string.")
    project.setdefault("asap2_version", [1, 71])
    project.setdefault("header", {"version": "1.0", "project_no": name.upper()})
    if not isinstance(project["header"], dict):
        raise TypeError("'project.header' configuration must be an object.")
    project["header"].setdefault("version", "1.0")
    project["header"].setdefault("project_no", name.upper())

    module = project.get("module")
    if module is None:
        modules = project.get("modules")
        if isinstance(modules, list) and modules:
            module = modules[0]
        else:
            module = {}
        project["module"] = module
    if not isinstance(module, dict):
        raise TypeError("'project.module' configuration must be an object.")

    module.setdefault("name", name)
    module.setdefault("includes", ["XCP_104.aml"])
    module.setdefault("optional_commands", data_model["optional_commands"])
    module["mod_common"] = validate_mod_common(module.get("mod_common"))
    module["events"] = validate_events(module.get("events"))

    for characteristic in module.get("characteristics") or []:
        if isinstance(
                characteristic,
                dict,
        ) and "name" not in characteristic and "id" in characteristic:
            characteristic["name"] = characteristic["id"]

    # Target-specific transport defaults so a bare {} model stays runnable.
    target = str(data_model.get("target", "arduino")).lower()
    if target == "pc":
        data_model.setdefault("pc", {}).setdefault("transport", "ETH")
    elif target not in ("pico", "esp32"):
        data_model.setdefault("arduino", {}).setdefault("transport", "SXI")

    measurements = module.setdefault(
        "measurements", [
            {
                "name": "measurement",
                "comment": "Default XCP DAQ measurement",
                "type": "uint32",
                "min": 0,
                "max": 4294967295,
            },
        ],
    )
    if not isinstance(measurements, list):
        raise TypeError("'project.module.measurements' must be a list.")
    for measurement in measurements:
        if not isinstance(measurement, dict):
            raise TypeError("Each measurement must be an object.")
        if "name" not in measurement and "id" in measurement:
            measurement["name"] = measurement["id"]
        if not measurement.get("name"):
            raise ValueError("Measurement name is required.")
        measurement.setdefault("type", "uint32")
        measurement.setdefault("comment", "")

    groups = module.setdefault(
        "groups", [
            {
                "name": "default_event",
                "event_num": 0,
                "measurements": [m["name"] for m in measurements],
            },
        ],
    )
    if not isinstance(groups, list):
        raise TypeError("'project.module.groups' must be a list.")
    for group in groups:
        if not isinstance(group, dict):
            raise TypeError("Each DAQ group must be an object.")
        group.setdefault("priority", 0)
        group.setdefault("prescaler", 1)
        group.setdefault("stim", False)
        group.setdefault("enable_timestamps", False)
        if "measurements" not in group and "ref_measurements" in group:
            group["measurements"] = group["ref_measurements"]
        group.setdefault("measurements", [])

    data_model["protocol"] = normalize_protocol(data_model.get("protocol"))

    return data_model


def load_config_json(json_file: Path) -> dict[str, Any]:
    """Loads the main JSON configuration file."""
    logger = logging.getLogger("rich")
    try:
        with open(json_file, "r", encoding="utf-8") as f:
            data_model = json.load(f)
        if not isinstance(data_model, dict):
            logger.error(f"Invalid JSON format in {json_file}. Expected a dictionary.")
            raise TypeError("JSON model must be a dictionary.")
        return data_model
    except FileNotFoundError:
        logger.error(f"JSON file not found: {json_file}")
        raise
    except json.JSONDecodeError as e:
        logger.error(f"Error parsing JSON: {e}")
        raise


def delete_directory(path: str | Path) -> None:
    path = Path(path)
    for child in path.iterdir():
        if child.is_file():
            try:
                child.unlink()
            except OSError as e:
                print(f"Error deleting file: {child}. Error: {e}")
        else:
            delete_directory(child)
    try:
        path.rmdir()
    except OSError as e:
        print(f"Error deleting directory: {path}. Error: {e}")
