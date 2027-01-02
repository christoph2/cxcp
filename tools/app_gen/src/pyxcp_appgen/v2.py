"""Configuration schema V2: flat top-level format, detection, and V1 migration.

Two input forms are accepted and normalized into one canonical model:

* **V2** (preferred): ``name``, ``target``, ``transport``, ``optional_commands``,
  ``measurements``, ``characteristics``, ``groups``, ``segments``, optional
  ``pe_symbols`` and ``a2l`` blocks — all flat at the top level. See
  ``docs/schema-v2-proposal.md``.
* **V1** (legacy): the historical ``project.module.*`` nesting including its
  aliases (``modules[0]``, ``id``, ``ref_measurements``, ``event_num``, ...).
  It is run through :func:`pyxcp_appgen.utils.normalize_model` first and then
  converted by :func:`v1_to_canonical`.

The canonical model is what every renderer consumes. Keys such as ``read_write``,
``label``, ``typedefs`` and ``compu_methods`` are deliberately dropped:
they never influenced any generated artifact
(see ``docs/config_parameter_overview.md``).
"""

from __future__ import annotations

import copy
import logging
import os
import re
from typing import Any, Dict, List

from . import utils
from .cxcp_config_defaults import default_optional_commands, load_spec, normalize_optional_commands
from .pc import _number, normalize_segments, validate_pe_symbols

LOGGER = logging.getLogger("rich")

VALID_TARGETS = ("arduino", "pc", "pico", "esp32")
VALID_TRANSPORTS = ("SXI", "CAN", "ETH", "BTH")
VALID_FRAMEWORKS = ("platformio", "esp_idf")

# Transport layer support per microcontroller target/backend. The entries mirror
# the transport implementations shipped in the cXCP repository:
#   * Raspberry Pi Pico: SXI over USB-CDC only (src/tl/sxi/pico_cdc.c).
#   * ESP32 + PlatformIO (Arduino framework): SXI serial and Bluetooth
#     (src/tl/sxi/arduino_serial.cpp, src/tl/bt/ardbt.cpp).
#   * ESP32 + ESP-IDF: XCP-on-Ethernet/UDP (src/tl/eth/esp32.c).
TARGET_TRANSPORTS = {
    "pico": ("SXI",),
    ("esp32", "platformio"): ("SXI", "BTH"),
    ("esp32", "esp_idf"): ("ETH",),
}

# Default boards per platform when the model does not specify one. The ESP32
# default matches examples/pio's classic DevKit V1 environment; switch to a
# native-USB board (e.g. "esp32-s3-devkitc-1") via the "board" key.
DEFAULT_BOARDS = {
    "pico": "pico",
    ("esp32", "platformio"): "esp32doit-devkit-v1",
}

V2_MARKER_KEYS = ("measurements", "characteristics", "groups", "segments")

DEFAULT_A2L_META = {
    "asap2_version": [1, 71],
    "header_version": "1.0",
    "includes": ["XCP_104.aml"],
}


def is_v2_model(data: Dict[str, Any]) -> bool:
    """Classify a loaded document; reject documents mixing both forms."""
    if not isinstance(data, dict):
        raise TypeError("JSON model must be a dictionary.")
    markers = [key for key in V2_MARKER_KEYS if key in data]
    if markers and "project" in data:
        raise ValueError(
            "Mixed configuration detected: remove either the V1 'project' block or the "
            f"V2 top-level keys {markers}."
        )
    return bool(markers) or "project" not in data


def _normalize_framework(target: str, raw: Any) -> str | None:
    """Validate the optional 'framework' key (ESP32 backend selection)."""
    if raw is None:
        return "platformio" if target == "esp32" else None
    if not isinstance(raw, str):
        raise ValueError("'framework' must be a string.")
    framework = raw.strip().lower()
    if framework not in VALID_FRAMEWORKS:
        raise ValueError(
            f"Invalid framework {raw!r}. Choose one of {VALID_FRAMEWORKS!r}."
        )
    if target != "esp32":
        raise ValueError("'framework' requires target 'esp32'.")
    return framework


def _transport_choices(target: str, framework: str | None) -> tuple[str, ...] | None:
    """Valid transports for a target/backend combination, or None if unrestricted."""
    if target == "arduino":
        return None  # every transport is available through the generic Arduino path
    if target == "pc":
        return ("ETH",)
    if target == "pico":
        return TARGET_TRANSPORTS["pico"]
    return TARGET_TRANSPORTS[(target, framework or "platformio")]


def _default_transport(target: str, framework: str | None) -> str:
    choices = _transport_choices(target, framework)
    if choices is None:
        return "SXI"
    if "ETH" in choices and target == "pc":
        return "ETH"
    return choices[0]


def _transport_hint(target: str, framework: str | None, transport: str) -> str:
    """Actionable advice for rejected transport/framework combinations."""
    if target == "esp32" and transport == "CAN":
        return (
            "CAN on ESP32 requires vendor CAN libraries (e.g. MCP2515); use the "
            "generic 'arduino' target with those libraries installed instead."
        )
    if target == "esp32" and framework == "platformio" and transport == "ETH":
        return (
            "XCP-on-Ethernet for ESP32 is provided by the ESP-IDF backend; set "
            "'framework': \"esp_idf\" or use target 'pc'."
        )
    if target == "esp32" and framework == "esp_idf" and transport in ("SXI", "BTH"):
        return (
            "Serial/Bluetooth transports are provided by the PlatformIO backend; "
            "set 'framework': \"platformio\"."
        )
    if target == "pico":
        return "The Raspberry Pi Pico target provides SXI over USB-CDC only."
    return ""


def _check_target_transport(
        target: Any, transport: Any, framework: Any = None,
) -> tuple[str, str, str | None]:
    target = str(target or "arduino").lower()
    if target not in VALID_TARGETS:
        raise ValueError(f"Invalid target {target!r}. Choose one of {VALID_TARGETS!r}.")
    framework = _normalize_framework(target, framework)

    choices = _transport_choices(target, framework)
    if transport is None:
        return target, _default_transport(target, framework), framework
    resolved = str(transport).upper()
    if resolved not in VALID_TRANSPORTS:
        raise ValueError(f"Invalid transport {resolved!r}. Choose one of {VALID_TRANSPORTS!r}.")
    if choices is not None and resolved not in choices:
        hint = _transport_hint(target, framework, resolved)
        message = (
            f"Target {target!r}"
            + (f" with framework {framework!r}" if framework else "")
            + f" does not support transport {resolved!r}; valid options: {choices!r}."
        )
        if hint:
            message = f"{message} {hint}"
        raise ValueError(message)
    return target, resolved, framework


def _normalize_board(target: str, framework: str | None, raw: Any) -> str | None:
    """Validate the optional 'board' key (Pico PICO_BOARD / PlatformIO board id)."""
    if raw is None:
        if target == "pico":
            return DEFAULT_BOARDS["pico"]
        if (target, "platformio") == (target, framework) and framework == "platformio":
            return DEFAULT_BOARDS[(target, "platformio")]
        return None
    if not isinstance(raw, str) or not raw.strip():
        raise ValueError("'board' must be a non-empty string.")
    if target == "arduino":
        raise ValueError(
            "'board' is not used by the arduino target; select boards with --fqbn/--port."
        )
    if target == "pc":
        raise ValueError("'board' requires target 'pico' or 'esp32'.")
    if target == "esp32" and framework == "esp_idf":
        raise ValueError(
            "'board' is controlled by sdkconfig for the esp_idf framework; remove it or "
            "switch to 'framework': \"platformio\"."
        )
    return raw.strip()


def _normalize_idf_target(target: str, framework: str | None, raw: Any) -> str | None:
    if raw is None:
        return None
    if target != "esp32" or framework != "esp_idf":
        raise ValueError("'idf_target' requires target 'esp32' and framework 'esp_idf'.")
    if not isinstance(raw, str) or not re.fullmatch(r"[a-z0-9]+", raw.strip().lower()):
        raise ValueError("'idf_target' must be a non-empty ESP-IDF target name.")
    return raw.strip().lower()


def _normalize_output_dir(value: Any) -> str | None:
    if value is None:
        return None
    if not isinstance(value, str) or not value.strip():
        raise ValueError("'output_dir' must be a non-empty relative path string.")
    if os.path.isabs(value):
        raise ValueError("'output_dir' must be relative to the JSON model file.")
    return value


def _resolve_optional_commands(data: Dict[str, Any]) -> List[str]:
    commands = data.get("optional_commands", default_optional_commands())
    if not isinstance(commands, list):
        raise ValueError("'optional_commands' must be a list of command names.")
    return normalize_optional_commands(commands)


def _take_alias(item: Dict[str, Any], *names: str, default: Any = None) -> Any:
    for name in names:
        if name in item and item[name] is not None:
            return item[name]
    return default


def normalize_v2_measurements(raw: Any) -> List[Dict[str, Any]]:
    """Strict V2 measurement validation with a single type vocabulary."""
    if not isinstance(raw, list):
        raise TypeError("'measurements' must be a list.")
    measurements: List[Dict[str, Any]] = []
    seen = set()
    for index, item in enumerate(raw):
        if not isinstance(item, dict):
            raise TypeError(f"measurements[{index}] must be an object.")
        name = _take_alias(item, "name", "id")
        if not isinstance(name, str) or not name.strip():
            raise ValueError(f"measurements[{index}].name is required.")
        if name in seen:
            raise ValueError(f"Duplicate measurement name: {name}.")
        seen.add(name)
        data_type = item.get("type", "uint32")
        if data_type not in utils.TYPE_TABLE:
            known = ", ".join(sorted(utils.TYPE_TABLE))
            raise ValueError(
                f"Measurement {name!r} has unsupported type {data_type!r}. Known types: {known}."
            )
        measurement: Dict[str, Any] = {
            "name": name,
            "type": data_type,
            "comment": item.get("comment", ""),
            "unit": _take_alias(item, "unit", "phys_unit", default=""),
        }
        for key in ("min", "max"):
            if key in item:
                measurement[key] = item[key]
        address = _take_alias(item, "ecu_address", "address")
        if address is not None:
            measurement["address"] = address
        extension = _take_alias(item, "ecu_address_extension", "extension", "address_extension")
        if extension is not None:
            measurement["extension"] = extension
        compu_method = item.get("compu_method")
        if compu_method is not None:
            measurement["compu_method"] = compu_method
        pe_symbol = item.get("pe_symbol")
        if pe_symbol is not None:
            measurement["pe_symbol"] = pe_symbol
        measurements.append(measurement)
    return measurements


def normalize_v2_characteristics(raw: Any) -> List[Dict[str, Any]]:
    if not isinstance(raw, list):
        raise TypeError("'characteristics' must be a list.")
    characteristics: List[Dict[str, Any]] = []
    seen = set()
    for index, item in enumerate(raw):
        if not isinstance(item, dict):
            raise TypeError(f"characteristics[{index}] must be an object.")
        name = _take_alias(item, "name", "id")
        if not isinstance(name, str) or not name.strip():
            raise ValueError(f"characteristics[{index}].name is required.")
        if name in seen:
            raise ValueError(f"Duplicate characteristic name: {name}.")
        seen.add(name)
        data_type = item.get("type", "")
        if data_type and data_type not in utils.TYPE_TABLE:
            known = ", ".join(sorted(utils.TYPE_TABLE))
            raise ValueError(
                f"Characteristic {name!r} has unsupported type {data_type!r}. Known types: {known}."
            )
        characteristic: Dict[str, Any] = {
            "name": name,
            "type": data_type,
            "comment": item.get("comment", ""),
            "unit": _take_alias(item, "unit", "phys_unit", default=""),
        }
        for key in ("value", "min", "max"):
            if key in item:
                characteristic[key] = item[key]
        characteristics.append(characteristic)
    return characteristics


def _allocate_event_number(preferred: Any, taken: set[int]) -> int:
    if preferred is not None:
        if isinstance(preferred, bool) or not isinstance(preferred, int) or preferred < 0:
            raise ValueError(f"Event number {preferred!r} must be a non-negative integer.")
        if preferred in taken:
            raise ValueError(f"Duplicate event number: {preferred}.")
        return preferred
    candidate = 0
    while candidate in taken:
        candidate += 1
    return candidate


def normalize_v2_groups(raw: Any, measurement_names: List[str]) -> List[Dict[str, Any]]:
    if not isinstance(raw, list):
        raise TypeError("'groups' must be a list.")
    known = set(measurement_names)
    groups: List[Dict[str, Any]] = []
    taken: set[int] = set()
    seen_names = set()
    reserved = {
        item["event"] for item in raw
        if isinstance(item, dict) and isinstance(item.get("event"), int)
        and not isinstance(item["event"], bool) and item["event"] >= 0
    }
    for index, item in enumerate(raw):
        if not isinstance(item, dict):
            raise TypeError(f"groups[{index}] must be an object.")
        name = item.get("name")
        if not isinstance(name, str) or not name.strip():
            raise ValueError(f"groups[{index}].name is required.")
        if name in seen_names:
            raise ValueError(f"Duplicate group name: {name}.")
        seen_names.add(name)

        members = []
        for member in item.get("measurements", []) or []:
            member_name = member if isinstance(member, str) else (
                member.get("name") if isinstance(member, dict) else None
            )
            if member_name is None:
                raise TypeError(f"groups[{index}] contains an invalid measurement reference.")
            if member_name not in known:
                LOGGER.warning("Group %r references unknown measurement %r.", name, member_name)
            members.append(member_name)

        preferred = item.get("event")
        event = _allocate_event_number(preferred, taken if preferred is not None else taken | reserved)
        if event > 254:
            raise ValueError(f"group {name!r}.event must be between 0 and 254.")
        taken.add(event)
        interval_ms = _take_alias(item, "interval_ms", "interval", default=10)
        if isinstance(interval_ms, bool) or not isinstance(interval_ms, int) or interval_ms < 0:
            raise ValueError(f"group {name!r}.interval_ms must be a non-negative integer.")
        utils.event_cycle(interval_ms)

        groups.append({
            "name": name,
            "event": event,
            "interval_ms": interval_ms,
            "measurements": members,
            "comment": item.get("comment", ""),
            "priority": item.get("priority", 0),
            "prescaler": item.get("prescaler", 1),
            "stim": bool(_take_alias(item, "stim", "stim_enabled", default=False)),
            "timestamps": bool(_take_alias(item, "timestamps", "enable_timestamps", default=False)),
        })
    return groups


def default_v2_measurement() -> Dict[str, Any]:
    """Mirror of the historical V1 implicit default measurement."""
    return {
        "name": "measurement",
        "type": "uint32",
        "comment": "Default XCP DAQ measurement",
        "unit": "",
        "min": 0,
        "max": 4294967295,
    }


def default_v2_group(measurement_names: List[str]) -> List[Dict[str, Any]]:
    return [{
        "name": "default_event",
        "event": 0,
        "interval_ms": 10,
        "measurements": list(measurement_names),
        "comment": "",
        "priority": 0,
        "prescaler": 1,
        "stim": False,
        "timestamps": False,
    }]


def _merge_a2l_meta(data: Dict[str, Any], name: str) -> Dict[str, Any]:
    meta = dict(DEFAULT_A2L_META)
    meta["project_no"] = name.upper()
    block = data.get("a2l") or {}
    if not isinstance(block, dict):
        raise TypeError("'a2l' configuration must be an object.")
    if "asap2_version" in block:
        version = block["asap2_version"]
        if (
            not isinstance(version, (list, tuple))
            or len(version) != 2
            or any(isinstance(part, bool) or not isinstance(part, int) or part < 0 for part in version)
        ):
            raise ValueError("'a2l.asap2_version' must be a pair of non-negative integers.")
        meta["asap2_version"] = list(version)
    for key in ("header_version", "project_no"):
        if key in block:
            if not isinstance(block[key], str) or not block[key].strip():
                raise ValueError(f"'a2l.{key}' must be a non-empty string.")
            meta[key] = block[key]
    if "includes" in block:
        includes = block["includes"]
        if not isinstance(includes, list) or not all(isinstance(entry, str) for entry in includes):
            raise ValueError("'a2l.includes' must be a list of strings.")
        meta["includes"] = list(includes)
    return meta


def _normalize_ethernet(value: Any) -> Dict[str, Any]:
    if value is None:
        value = {}
    if not isinstance(value, dict):
        raise TypeError("'ethernet' must be an object.")
    unknown = set(value) - {"port", "driver", "wifi_ssid", "wifi_password", "mac_address"}
    if unknown:
        raise ValueError(f"Unknown ethernet settings: {', '.join(sorted(unknown))}.")
    defaults = {entry["name"]: entry["default"] for entry in load_spec() if "default" in entry}
    port = value.get("port", int(defaults["XCP_ON_ETHERNET_PORT"]))
    if isinstance(port, bool) or not isinstance(port, int) or not 1 <= port <= 65535:
        raise ValueError("'ethernet.port' must be an integer between 1 and 65535.")
    driver = value.get("driver", defaults["XCP_ON_ETHERNET_DRIVER"])
    if not isinstance(driver, str):
        raise ValueError("'ethernet.driver' must be WIFI or ETHERNET.")
    driver = driver.upper().removeprefix("XCP_ON_ETHERNET_DRIVER_")
    if driver not in ("WIFI", "ETHERNET"):
        raise ValueError("'ethernet.driver' must be WIFI or ETHERNET.")
    credentials = {}
    for key in ("wifi_ssid", "wifi_password"):
        text = value.get(key, "")
        if not isinstance(text, str) or any(ord(char) < 32 or ord(char) == 127 for char in text):
            raise ValueError(f"'ethernet.{key}' must be a string without control characters.")
        credentials[key] = text
    mac = value.get("mac_address")
    if mac is not None:
        if not isinstance(mac, str) or re.fullmatch(r"[0-9a-fA-F]{2}(?::[0-9a-fA-F]{2}){5}", mac) is None:
            raise ValueError("'ethernet.mac_address' must contain six colon-separated hexadecimal octets.")
        mac = mac.upper()
    return {"port": port, "driver": driver, **credentials, "mac_address": mac}


def normalize_v2(data: Dict[str, Any], project_name: str = "xcp_app") -> Dict[str, Any]:
    """Normalize a V2 document into the canonical model."""
    name = data.get("name") or project_name
    if not isinstance(name, str) or not name.strip():
        raise ValueError("'name' must be a non-empty string.")

    target, transport, framework = _check_target_transport(
        data.get("target"), data.get("transport"), data.get("framework"),
    )
    board = _normalize_board(target, framework, data.get("board"))
    raw_measurements = data.get("measurements")
    measurements = (
        [default_v2_measurement()] if raw_measurements is None
        else normalize_v2_measurements(raw_measurements)
    )
    characteristics = normalize_v2_characteristics(data.get("characteristics", []))
    measurement_names = [measurement["name"] for measurement in measurements]
    raw_groups = data.get("groups")
    groups = normalize_v2_groups(raw_groups, measurement_names) if raw_groups else \
        default_v2_group(measurement_names)

    pe_symbols = validate_pe_symbols(data.get("pe_symbols"))
    if pe_symbols is not None and target != "pc":
        raise ValueError("'pe_symbols' requires target 'pc'.")

    return {
        "name": name,
        "target": target,
        "transport": transport,
        "framework": framework,
        "board": board,
        "idf_target": _normalize_idf_target(target, framework, data.get("idf_target")),
        "output_dir": _normalize_output_dir(data.get("output_dir")),
        "optional_commands": _resolve_optional_commands(data),
        "protocol": utils.normalize_protocol(data.get("protocol")),
        "ethernet": _normalize_ethernet(data.get("ethernet")),
        "measurements": measurements,
        "characteristics": characteristics,
        "groups": groups,
        "segments": normalize_segments(data.get("segments")),
        "pe_symbols": pe_symbols,
        "a2l": _merge_a2l_meta(data, name),
        "endianness": None,  # filled in by main from the built ELF/PE
    }


# ---------------------------------------------------------------------------
# V1 (legacy project.module.*) conversion
# ---------------------------------------------------------------------------

def _convert_memory_segment(raw: Any, index: int) -> Dict[str, Any]:
    """Translate a V1 ``memory_segments`` entry into the unified segment shape."""
    if not isinstance(raw, dict):
        raise TypeError(f"memory_segments[{index}] must be an object.")
    name = raw.get("name")
    if not isinstance(name, str) or not name:
        raise ValueError(f"memory_segments[{index}].name must be a non-empty string.")
    memory_type = str(raw.get("type", "FLASH")).upper()
    size = _number(raw.get("size"), f"{name}.size")

    pages_raw: List[Dict[str, Any]] = []
    checksum = None
    xcp_segments = ((raw.get("if_data") or {}).get("XCP") or {}).get("segments") or []
    for xcp_segment in xcp_segments:
        if not isinstance(xcp_segment, dict):
            continue
        pages_raw.extend(page for page in (xcp_segment.get("pages") or []) if isinstance(page, dict))
        if checksum is None and isinstance(xcp_segment.get("checksum"), dict):
            checksum = xcp_segment["checksum"]

    pages = max(len(pages_raw), 1)
    if memory_type == "RAM" and pages > 1:
        LOGGER.warning("RAM segment %r lists %d pages; keeping a single page.", name, pages)
        pages = 1
        pages_raw = pages_raw[:1]
    if size % pages == 0:
        page_size = size // pages
    else:
        page_size = size
        pages = 1
        pages_raw = pages_raw[:1]

    protected_pages = sorted({
        page.get("page")
        for page in pages_raw
        if isinstance(page.get("page"), int)
        and str(page.get("xcp_write_access", "")).upper().endswith("NOT_ALLOWED")
    })

    segment: Dict[str, Any] = {
        "name": name,
        "type": memory_type,
        "base_address": _number(_take_alias(raw, "addr", "base_address", "address"), f"{name}.addr"),
        "size": size,
        "page_size": page_size,
        "pages": pages,
    }
    if protected_pages:
        segment["protected_pages"] = protected_pages
    if checksum and isinstance(checksum.get("type"), str):
        segment["checksum"] = dict(checksum)
    return segment


def _graft_legacy_metadata(segments: List[Dict[str, Any]], memory_segments: List[Any]) -> None:
    """Carry checksum/protected-page metadata from V1 memory_segments onto pc.segments."""
    by_address = {}
    for index, raw in enumerate(memory_segments):
        if isinstance(raw, dict):
            try:
                by_address[_number(_take_alias(raw, "addr", "base_address", "address"), "addr")] = (
                    raw.get("name") or f"memory_segments[{index}]",
                    raw,
                )
            except ValueError:
                continue
    for segment in segments:
        legacy = by_address.pop(segment["base_address"], None)
        if legacy is None:
            continue
        legacy_name, legacy_raw = legacy
        xcp_segments = ((legacy_raw.get("if_data") or {}).get("XCP") or {}).get("segments") or []
        pages_raw = [
            page
            for xcp_segment in xcp_segments if isinstance(xcp_segment, dict)
            for page in (xcp_segment.get("pages") or []) if isinstance(page, dict)
        ]
        protected = sorted({
            page.get("page") for page in pages_raw
            if isinstance(page.get("page"), int)
            and str(page.get("xcp_write_access", "")).upper().endswith("NOT_ALLOWED")
            and page["page"] < segment["pages"]
        })
        if protected:
            segment["protected_pages"] = protected
        for xcp_segment in xcp_segments:
            if isinstance(xcp_segment, dict) and isinstance(xcp_segment.get("checksum"), dict):
                segment["checksum"] = dict(xcp_segment["checksum"])
                break
    for address, (legacy_name, _raw) in by_address.items():
        LOGGER.warning(
            "Legacy memory_segment %r at 0x%X does not match any unified segment and was "
            "dropped during migration.", legacy_name, address,
        )


def _convert_v1_measurements(raw: Any) -> List[Dict[str, Any]]:
    """Lenient conversion preserving historic V1 tolerance (types validated lazily)."""
    measurements = []
    for index, item in enumerate(raw or []):
        if not isinstance(item, dict):
            raise TypeError(f"measurements[{index}] must be an object.")
        name = _take_alias(item, "name", "id")
        if not name:
            raise ValueError(f"measurements[{index}].name is required.")
        measurement: Dict[str, Any] = {
            "name": name,
            "type": item.get("type", "uint32"),
            "comment": item.get("comment", ""),
            "unit": _take_alias(item, "unit", "phys_unit", default=""),
        }
        for key in ("min", "max"):
            if key in item:
                measurement[key] = item[key]
        address = _take_alias(item, "ecu_address", "address")
        if address is not None:
            measurement["address"] = address
        extension = _take_alias(item, "ecu_address_extension", "extension", "address_extension")
        if extension is not None:
            measurement["extension"] = extension
        for key in ("compu_method", "pe_symbol"):
            if item.get(key) is not None:
                measurement[key] = item[key]
        measurements.append(measurement)
    return measurements


def _convert_v1_characteristics(raw: Any) -> List[Dict[str, Any]]:
    characteristics = []
    for index, item in enumerate(raw or []):
        if not isinstance(item, dict):
            raise TypeError(f"characteristics[{index}] must be an object.")
        name = _take_alias(item, "name", "id")
        if not name:
            raise ValueError(f"characteristics[{index}].name is required.")
        characteristic: Dict[str, Any] = {
            "name": name,
            "type": item.get("type", ""),
            "comment": item.get("comment", ""),
            "unit": _take_alias(item, "unit", "phys_unit", default=""),
        }
        for key in ("value", "min", "max"):
            if key in item:
                characteristic[key] = item[key]
        characteristics.append(characteristic)
    return characteristics


def _merge_v1_events_and_groups(events: List[Dict[str, Any]], raw_groups: List[Dict[str, Any]]) -> List[Dict[str, Any]]:
    """Merge V1 events[] (channel cadence) and groups[] (DAQ membership) into groups."""
    events_by_number = {event["number"]: event for event in events}
    taken: set[int] = set()
    groups: List[Dict[str, Any]] = []
    for group in raw_groups:
        preferred = _take_alias(group, "event_num", "event")
        event = _allocate_event_number(preferred, taken)
        taken.add(event)
        source_event = events_by_number.get(event)
        interval_ms = source_event.get("interval", 10) if source_event else 10
        members = []
        for member in group.get("measurements", []) or []:
            member_name = member if isinstance(member, str) else (
                member.get("name") if isinstance(member, dict) else None
            )
            if member_name is not None:
                members.append(member_name)
        groups.append({
            "name": group.get("name") or f"group_{len(groups)}",
            "event": event,
            "interval_ms": interval_ms,
            "measurements": members,
            "comment": group.get("comment", ""),
            "priority": group.get("priority", 0),
            "prescaler": group.get("prescaler", 1),
            "stim": bool(group.get("stim", False)),
            "timestamps": bool(_take_alias(group, "timestamps", "enable_timestamps", default=False)),
        })
    referenced = {group["event"] for group in groups}
    for event in events:
        if event["number"] not in referenced:
            groups.append({
                "name": event.get("name") or f"event_{event['number']}",
                "event": event["number"],
                "interval_ms": event.get("interval", 10),
                "measurements": [],
                "comment": "",
                "priority": 0,
                "prescaler": 1,
                "stim": False,
                "timestamps": False,
            })
    return groups


def v1_to_canonical(v1: Dict[str, Any]) -> Dict[str, Any]:
    """Convert a V1 document (post ``utils.normalize_model``) into the canonical model."""
    project = v1["project"]
    module = project["module"]
    name = project["name"]
    raw_target = str(v1.get("target", "arduino")).lower()
    if raw_target == "pc":
        transport_source = v1.get("pc") or {}
    elif raw_target in ("pico", "esp32"):
        # Newer flat targets carry 'transport' at the top level like V2 does.
        transport_source = {"transport": v1.get("transport")}
    else:
        transport_source = v1.get("arduino") or {}
    target, transport, framework = _check_target_transport(
        raw_target, transport_source.get("transport"), v1.get("framework"),
    )
    board = _normalize_board(target, framework, v1.get("board"))

    pc_config = v1.get("pc") or {}
    memory_segments = module.get("memory_segments") or []
    if pc_config.get("segments") is not None:
        segments = normalize_segments(pc_config["segments"])
        if memory_segments:
            _graft_legacy_metadata(segments, memory_segments)
    elif memory_segments:
        segments = normalize_segments([
            _convert_memory_segment(raw, index) for index, raw in enumerate(memory_segments)
        ])
    else:
        segments = []

    pe_symbols = validate_pe_symbols(pc_config.get("pe_symbols"))

    header = project.get("header") or {}
    a2l_meta = {
        "asap2_version": list(project.get("asap2_version") or DEFAULT_A2L_META["asap2_version"]),
        "header_version": header.get("version", DEFAULT_A2L_META["header_version"]),
        "project_no": header.get("project_no", name.upper()),
        "includes": list(module.get("includes") or DEFAULT_A2L_META["includes"]),
    }

    return {
        "name": name,
        "target": target,
        "transport": transport,
        "framework": framework,
        "board": board,
        "idf_target": _normalize_idf_target(target, framework, v1.get("idf_target")),
        "output_dir": _normalize_output_dir(v1.get("output_dir")),
        "optional_commands": list(v1.get("optional_commands") or []),
        "protocol": utils.normalize_protocol(v1.get("protocol")),
        "ethernet": _normalize_ethernet(v1.get("ethernet")),
        "measurements": _convert_v1_measurements(module.get("measurements")),
        "characteristics": _convert_v1_characteristics(module.get("characteristics")),
        "groups": _merge_v1_events_and_groups(
            module.get("events") or [], module.get("groups") or []
        ),
        "segments": segments,
        "pe_symbols": pe_symbols,
        "a2l": a2l_meta,
        "endianness": None,
    }


def load_and_normalize(data: Dict[str, Any], project_name: str = "xcp_app") -> Dict[str, Any]:
    """Detect the document form and return the canonical model."""
    if is_v2_model(data):
        return normalize_v2(data, project_name)
    return v1_to_canonical(utils.normalize_model(data, project_name))


def canonical_for_export(model: Dict[str, Any]) -> Dict[str, Any]:
    """Projection of the canonical model suitable for user-editable JSON files."""
    exported = copy.deepcopy(model)
    exported.pop("endianness", None)  # recomputed from the built ELF/PE on every run
    for optional_key in ("pe_symbols", "output_dir", "framework", "board", "idf_target"):
        if exported.get(optional_key) is None:
            exported.pop(optional_key, None)  # absent == default
    for segment in exported.get("segments", []):
        segment.pop("c_name", None)  # deterministic derivative of 'name'
        if not segment.get("protected_pages"):
            segment.pop("protected_pages", None)
        # Keep virtual addresses human-readable as 0x-hex strings.
        segment["base_address"] = f"0x{segment['base_address']:X}"
    return exported


def migrate_document(data: Dict[str, Any], project_name: str = "xcp_app") -> Dict[str, Any]:
    """Return the V2 representation of any supported document (used by the CLI)."""
    return canonical_for_export(load_and_normalize(copy.deepcopy(data), project_name))
