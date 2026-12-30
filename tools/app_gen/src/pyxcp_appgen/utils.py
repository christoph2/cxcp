from enum import IntEnum
import json
import logging
from hashlib import sha256
from pathlib import Path
from typing import Any
from enum import Enum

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
TYPES: dict[str, str] = {
    "uint8": "UBYTE", "int8": "SBYTE", "uint16": "UWORD", "int16": "SWORD",
    "uint32": "ULONG", "int32": "SLONG", "uint64": "A_UINT64", "int64": "A_INT64",
    "float16": "FLOAT16_IEEE", "float": "FLOAT32_IEEE", "double": "FLOAT64_IEEE",
}

INITIALIZERS: dict[str, str] = {
    "uint8": "0", "int8": "0", "uint16": "0U", "int16": "0",
    "uint32": "0UL", "int32": "0", "uint64": "0ULL", "int64": "0",
    "float16": "0.0", "float": "0.0f", "double": "0.0",
}

TYPE_MAP_A2L: dict[str, str] = {
    "uint8": "U8", "int8": "I8", "uint16": "U16", "int16": "I16",
    "uint32": "U32", "int32": "I32", "uint64": "U64", "int64": "I64",
    "float16": "F16", "float": "F32", "double": "F64",
}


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
        return ByteOrder.from_string(ep.endianess).value
    except Exception as e:
        logging.getLogger("rich").error(f"Failed to get byte order from ELF: {e}")
        return None


def get_byte_order_from_pe(pe_file: Path) -> ByteOrder:
    """Determines the byte order of a PE file."""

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
    defaults = {
        "byte_order": "MSB_LAST", "alignment_byte": 1, "alignment_word": 2,
        "alignment_long": 4, "alignment_float16_ieee": 2, "alignment_float32_ieee": 4,
        "alignment_float64_ieee": 8, "alignment_int64": 8,
    }
    if not mod_common:
        logger.warning("No mod_common configuration found. Adding defaults.")
        return defaults

    for key, value in defaults.items():
        if key not in mod_common:
            logger.info(f"Setting default for mod_common: '{key}': {value}")
            mod_common[key] = value
    return mod_common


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
        raise TypeError("'optional_commands' must be a list of command names.")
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

    protocol = data_model.setdefault("protocol", {})
    timeouts = protocol.setdefault("timeouts", {})

    protocol.setdefault("version", PROTOCOL_DEFAULT.version)
    protocol.setdefault("max_cto", PROTOCOL_DEFAULT.max_cto)
    protocol.setdefault("max_dto", PROTOCOL_DEFAULT.max_dto)
    for key, value in PROTOCOL_DEFAULT.timeouts.as_dict().items():
        timeouts.setdefault(key, value)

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
