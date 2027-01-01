import itertools as it
import json
from pathlib import Path
from typing import Any, Dict, Iterable, List, Optional

DEFAULT_SPEC_PATH = Path(__file__).parents[4] / "xcp_config_defaults.json"

OPTIONAL_COMMANDS_BY_GROUP = {
    "cmd_std": (
        "BUILD_CHECKSUM",
        "GET_COMM_MODE_INFO",
        "GET_ID",
        "GET_SEED",
        "GET_VERSION",
        "SET_MTA",
        "SET_REQUEST",
        "SHORT_UPLOAD",
        "UNLOCK",
        "UPLOAD",
        "USER_CMD",
    ),
    "cmd_cal": ("DOWNLOAD_MAX", "DOWNLOAD_NEXT", "MODIFY_BITS", "SHORT_DOWNLOAD"),
    "cmd_pag": (
        "COPY_CAL_PAGE",
        "GET_PAGE_INFO",
        "GET_PAG_PROCESSOR_INFO",
        "GET_SEGMENT_INFO",
        "GET_SEGMENT_MODE",
        "SET_SEGMENT_MODE",
    ),
    "cmd_daq": (
        "ALLOC_DAQ",
        "ALLOC_ODT",
        "ALLOC_ODT_ENTRY",
        "FREE_DAQ",
        "GET_DAQ_CLOCK",
        "GET_DAQ_EVENT_INFO",
        "GET_DAQ_LIST_INFO",
        "GET_DAQ_LIST_MODE",
        "GET_DAQ_PROCESSOR_INFO",
        "GET_DAQ_RESOLUTION_INFO",
        "READ_DAQ",
        "SET_DAQ_LIST_MODE",
        "WRITE_DAQ_MULTIPLE",
    ),
    "cmd_pgm": (
        "GET_PGM_PROCESSOR_INFO",
        "GET_SECTOR_INFO",
        "PROGRAM_FORMAT",
        "PROGRAM_MAX",
        "PROGRAM_NEXT",
        "PROGRAM_PREPARE",
        "PROGRAM_VERIFY",
    ),
}

OPTIONAL_COMMAND_GROUP_SWITCHES = {
    "cmd_cal": "XCP_ENABLE_CAL_COMMANDS",
    "cmd_pag": "XCP_ENABLE_PAG_COMMANDS",
    "cmd_daq": "XCP_ENABLE_DAQ_COMMANDS",
    "cmd_pgm": "XCP_ENABLE_PGM_COMMANDS",
}


def load_spec(spec_path: Path = DEFAULT_SPEC_PATH) -> List[Dict[str, Any]]:
    with open(spec_path, "r", encoding="utf-8") as f:
        return json.load(f)


def _is_on(value: Any) -> bool:
    if isinstance(value, str):
        return value.strip().upper() in {"1", "ON", "TRUE", "XCP_ON"}
    return bool(value)


def normalize_optional_commands(commands: Iterable[str]) -> List[str]:
    if isinstance(commands, (str, bytes)):
        raise ValueError("'optional_commands' must be a list of command names.")
    try:
        values = list(commands)
    except TypeError as exc:
        raise ValueError("'optional_commands' must be a list of command names.") from exc

    allowed = {command for group in OPTIONAL_COMMANDS_BY_GROUP.values() for command in group}
    normalized = []
    seen = set()
    for value in values:
        if not isinstance(value, str):
            raise ValueError(f"Invalid optional command {value!r}: command names must be strings.")
        command = value.strip().upper()
        if command not in allowed:
            raise ValueError(f"Unknown optional command {value!r}.")
        if command in seen:
            raise ValueError(f"Duplicate optional command {value!r}.")
        normalized.append(command)
        seen.add(command)
    return normalized


def default_optional_commands(spec: Optional[Iterable[Dict[str, Any]]] = None) -> List[str]:
    spec_entries = spec if spec is not None else load_spec()
    defaults = {entry["name"]: entry.get("default") for entry in spec_entries}
    return [
        command
        for group, commands in OPTIONAL_COMMANDS_BY_GROUP.items()
        for command in commands
        if _is_on(defaults.get(f"XCP_ENABLE_{command}", False))
    ]


def grouped_spec(spec: List[Dict[str, Any]]) -> Iterable[tuple[str, Iterable[Dict[str, Any]]]]:
    return it.groupby(sorted(spec, key=lambda x: x["group"]), key=lambda x: x["group"])


def _to_c_value(entry: Dict[str, Any], value: Any) -> Optional[str]:
    kind = entry.get("type")
    if kind == "define":
        return None
    if kind == "bool":
        if isinstance(value, str):
            return "XCP_ON" if value.strip().upper() in {"XCP_ON", "ON", "TRUE"} else "XCP_OFF"
        return "XCP_ON" if bool(value) else "XCP_OFF"
    if kind == "string" and isinstance(value, str) and not value.startswith('"'):
        return f"\"{value}\""
    return str(value)


GROUPS = [
    'identification',
    'general',
    'protection',
    'checksum',
    'cmd_std',
    'cmd_daq',
    'cmd_cal',
    'cmd_pag',
    'cmd_pgm',
    'daq',
    'pgm',
    'customization',
    'api',
    'time_correlation',
    'application',
]

TR_REL = {
    "CAN": ['tl_can'],
    "BTH": ['tl_bth'],
    "ETH": ['tl_eth', 'eth_discovery'],
    "SXI": ['tl_sxi']
}

TR_SEL = {
    "CAN": "    #define TP_CAN\n    #define XCP_TRANSPORT_LAYER XCP_ON_CAN\n",
    "BTH": "    #define TP_BLUETOOTH\n    #define XCP_TRANSPORT_LAYER XCP_ON_BTH\n",
    "ETH": "    #define TP_ETHER\n    #define XCP_TRANSPORT_LAYER XCP_ON_ETHERNET\n",
    "SXI": "    #define TP_SXI\n    #define XCP_TRANSPORT_LAYER XCP_ON_SXI\n"
}


def render_xcp_config(
        destination: Path,
        transport: str,
        spec: Optional[Iterable[Dict[str, Any]]] = None,
        overrides: Optional[Dict[str, Any]] = None,
        optional_commands: Optional[Iterable[str]] = None,
        extras: Optional[Dict[str, Any]] = None,
) -> None:
    spec = list(spec) if spec is not None else load_spec()
    selected_commands = normalize_optional_commands(
        default_optional_commands(spec) if optional_commands is None else optional_commands
    )
    selected = set(selected_commands)
    command_overrides = {
        f"XCP_ENABLE_{command}": command in selected
        for commands in OPTIONAL_COMMANDS_BY_GROUP.values()
        for command in commands
    }
    for group, switch in OPTIONAL_COMMAND_GROUP_SWITCHES.items():
        if any(command in selected for command in OPTIONAL_COMMANDS_BY_GROUP[group]):
            command_overrides[switch] = True

    merged_overrides = dict(overrides or {})
    merged_overrides.update(command_overrides)
    defaults = {entry["name"]: entry.get("default") for entry in spec}

    def effective_value(name: str) -> Any:
        return merged_overrides.get(name, defaults.get(name))

    if _is_on(effective_value("XCP_ENABLE_GET_SEED")) != _is_on(effective_value("XCP_ENABLE_UNLOCK")):
        raise ValueError("GET_SEED and UNLOCK must either both be enabled or both be disabled.")
    if _is_on(effective_value("XCP_ENABLE_MASTER_BLOCKMODE")) and "DOWNLOAD_NEXT" not in selected:
        raise ValueError("Master block-mode requires optional command DOWNLOAD_NEXT.")

    daq_config_type = effective_value("XCP_DAQ_CONFIG_TYPE")
    dynamic_daq_commands = {"ALLOC_DAQ", "ALLOC_ODT", "ALLOC_ODT_ENTRY", "FREE_DAQ"}
    if selected.intersection(dynamic_daq_commands) and daq_config_type != "XCP_DAQ_CONFIG_TYPE_DYNAMIC":
        raise ValueError("DAQ allocation commands require XCP_DAQ_CONFIG_TYPE_DYNAMIC.")
    if "ALLOC_ODT" in selected and "ALLOC_DAQ" not in selected:
        raise ValueError("ALLOC_ODT requires ALLOC_DAQ.")
    if "ALLOC_ODT_ENTRY" in selected and "ALLOC_ODT" not in selected:
        raise ValueError("ALLOC_ODT_ENTRY requires ALLOC_ODT.")
    if (
            _is_on(effective_value("XCP_ENABLE_DAQ_COMMANDS"))
            and daq_config_type == "XCP_DAQ_CONFIG_TYPE_NONE"
            and not _is_on(effective_value("XCP_DAQ_ENABLE_PREDEFINED_LISTS"))
    ):
        raise ValueError("DAQ commands require predefined lists or a configurable DAQ list type.")
    if "WRITE_DAQ_MULTIPLE" in selected:
        try:
            max_cto = int(str(effective_value("XCP_MAX_CTO")).strip().strip("()"), 0)
        except (TypeError, ValueError) as exc:
            raise ValueError("XCP_MAX_CTO must be an integer when WRITE_DAQ_MULTIPLE is enabled.") from exc
        if max_cto < 10:
            raise ValueError("WRITE_DAQ_MULTIPLE requires XCP_MAX_CTO of at least 10.")

    overrides = merged_overrides

    lines = [
        "#if !defined(__XCP_CONFIG_H)",
        "    #define __XCP_CONFIG_H\n\n",
    ]
    selected_groups = list(GROUPS)
    tr_specific = TR_REL.get(transport)
    if tr_specific:
        selected_groups.extend(tr_specific)
    lines.append(TR_SEL.get(transport, "\n"))
    PARAMETER_GROUPS = {group_name: sorted(group, key=lambda x: x["name"]) for group_name, group in grouped_spec(spec)}
    for group_name in selected_groups:
        group = PARAMETER_GROUPS.get(group_name)
        if not group:
            print("Empty group for:", group_name)
            continue
        lines.append(f"    /*\n    ** {group_name.upper().replace('_', ' ')}\n    */")
        for entry in sorted(group, key=lambda x: x["name"]):
            name = entry["name"]
            if extras and name in extras:
                value = extras[name]
            else:
                value = overrides.get(name, entry.get("default"))
            c_value = _to_c_value(entry, value)
            if c_value is None:
                lines.append(f"    #define {name}")
            else:
                lines.append(f"    #define {name}    {c_value}")
    if transport == "ETH":
        # Older Arduino amalgamations still consume the previous name.
        lines.append("    #define XCP_ON_ETHERNET_ARDUINO_DRIVER XCP_ON_ETHERNET_DRIVER")
    lines.append("")
    lines.append("#endif /* __XCP_CONFIG_H*/\n")
    lines.append("")

    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text("\n".join(lines), encoding="utf-8")


__all__ = [
    "DEFAULT_SPEC_PATH",
    "default_optional_commands",
    "load_spec",
    "normalize_optional_commands",
    "render_xcp_config",
]
