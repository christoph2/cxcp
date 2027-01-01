"""PC/CMake target support and shared memory-segment normalization."""

from __future__ import annotations

import logging
import re
import shutil
import subprocess
from pathlib import Path
from typing import Any, Dict, List

def _number(value: Any, field: str) -> int:
    if isinstance(value, bool):
        raise ValueError(f"segment field {field!r} must be an integer, not a boolean.")
    try:
        return int(value, 0) if isinstance(value, str) else int(value)
    except (TypeError, ValueError) as exc:
        raise ValueError(
            f"segment field {field!r} must be an integer or a 0x-prefixed string.",
        ) from exc


def c_identifier(name: str) -> str:
    """Return a deterministic C identifier suitable for generated local symbols."""
    identifier = re.sub(r"\W", "_", name)
    if not identifier or identifier[0].isdigit():
        identifier = f"segment_{identifier}"
    return identifier


def _normalize_checksum(raw: Any, segment_name: str) -> Dict[str, Any] | None:
    if raw is None:
        return None
    if (
        not isinstance(raw, dict)
        or not isinstance(raw.get("type"), str)
        or not raw["type"]
    ):
        raise ValueError(
            f"segment {segment_name!r}.checksum must be an object with a 'type'.",
        )
    checksum = {"type": raw["type"]}
    if "max_block_size" in raw:
        checksum["max_block_size"] = raw["max_block_size"]
    return checksum


def _normalize_protected_pages(raw: Any, segment_name: str, pages: int) -> List[int]:
    if raw is None:
        return []
    if not isinstance(raw, list) or any(
        isinstance(page, bool) or not isinstance(page, int) for page in raw
    ):
        raise ValueError(
            f"segment {segment_name!r}.protected_pages must be a list of integers.",
        )

    protected = sorted(set(raw))
    for page in protected:
        if not 0 <= page < pages:
            raise ValueError(
                f"segment {segment_name!r}.protected_pages entry {page} outside page "
                f"range 0..{pages - 1}.",
            )
    return protected


def normalize_segment(index: int, raw_segment: Any) -> Dict[str, Any]:
    """Validate one memory segment and complete its derived fields."""
    if not isinstance(raw_segment, dict):
        raise ValueError(f"segments[{index}] must be an object.")
    segment = dict(raw_segment)
    name = segment.get("name")
    if not isinstance(name, str) or not name:
        raise ValueError(f"segments[{index}].name must be a non-empty string.")

    memory_type = str(segment.get("type", "RAM")).upper()
    if memory_type not in {"FLASH", "EEPROM", "RAM"}:
        raise ValueError(f"Unsupported segment type {memory_type!r} for {name!r}.")
    address = _number(
        segment.get("base_address", segment.get("address")),
        f"{name}.base_address",
    )

    size = _number(segment.get("size"), f"{name}.size")
    page_size = _number(segment.get("page_size", size), f"{name}.page_size")
    sector_size = _number(segment.get("sector_size", 1), f"{name}.sector_size")
    pages = _number(
        segment.get("pages", size // page_size if page_size else 0),
        f"{name}.pages",
    )
    extension = _number(
        segment.get("address_extension", segment.get("extension", 0)),
        f"{name}.address_extension",
    )
    write_size = _number(segment.get("write_size", 1), f"{name}.write_size")
    blocks = _number(segment.get("blocks", 1), f"{name}.blocks")
    if min(size, page_size, sector_size, pages, write_size, blocks) <= 0:
        raise ValueError(
            f"segment {name!r} sizes, pages, write_size and blocks must be positive.",
        )
    if size != page_size * pages:
        raise ValueError(f"segment {name!r} requires size == page_size * pages.")
    if not 0 <= extension <= 255:
        raise ValueError(f"segment {name!r}.address_extension must be in range 0..255.")
    if memory_type == "RAM" and pages != 1:
        raise ValueError(f"RAM segment {name!r} must have exactly one page.")

    segment.update(
        {
            "name": name,
            "c_name": c_identifier(name),
            "type": memory_type,
            "base_address": address,
            "size": size,
            "page_size": page_size,
            "sector_size": sector_size,
            "pages": pages,
            "address_extension": extension,
            "write_size": write_size,
            "blocks": blocks,
        }
    )
    segment["protected_pages"] = _normalize_protected_pages(
        segment.pop("protected_pages", None),
        name,
        pages,
    )
    checksum = _normalize_checksum(segment.pop("checksum", None), name)
    if checksum is not None:
        segment["checksum"] = checksum
    return segment


def normalize_segments(raw_segments: Any) -> List[Dict[str, Any]]:
    """Validate explicitly supplied memory segment metadata."""
    if raw_segments is None:
        raw_segments = []
    if not isinstance(raw_segments, list):
        raise ValueError("'segments' must be a list.")

    segments: List[Dict[str, Any]] = []
    seen_names = set()
    for index, raw_segment in enumerate(raw_segments):
        segment = normalize_segment(index, raw_segment)
        if segment["name"] in seen_names:
            raise ValueError(f"Duplicate segment name: {segment['name']}.")
        seen_names.add(segment["name"])
        segments.append(segment)
    return segments


def validate_pe_symbols(raw: Any) -> Dict[str, Any] | None:
    """Validate the optional PE/COFF RVA symbol map configuration."""
    if raw is None:
        return None
    if not isinstance(raw, dict) or not isinstance(raw.get("file"), str):
        raise ValueError("'pe_symbols' must be an object with a string 'file'.")
    aliases = raw.get("aliases", {})
    if not isinstance(aliases, dict) or not all(
        isinstance(measurement, str) and isinstance(symbol, str)
        for measurement, symbol in aliases.items()
    ):
        raise ValueError(
            "'pe_symbols.aliases' must map measurement names to PE symbol names.",
        )
    result = dict(raw)
    result["aliases"] = aliases
    result["rva_base"] = _number(raw.get("rva_base", 0), "pe_symbols.rva_base")
    required = raw.get("required", True)
    if not isinstance(required, bool):
        raise ValueError("'pe_symbols.required' must be a boolean.")
    result["required"] = required
    return result


def normalize_pc_config(config: Dict[str, Any]) -> Dict[str, Any]:
    """Legacy helper: validate a V1 'pc' block and return
    transport/segments/pe_symbols."""
    result = dict(config)
    transport = str(result.get("transport", "ETH")).upper()
    if transport != "ETH":
        raise ValueError("The PC target currently supports only transport = 'ETH'.")
    result["transport"] = transport
    result["segments"] = normalize_segments(result.get("segments"))
    pe_symbols = validate_pe_symbols(result.get("pe_symbols"))
    if pe_symbols is not None:
        result["pe_symbols"] = pe_symbols
    return result


class PcManager:
    """Runs CMake for a generated PC target without any Arduino dependency."""

    def __init__(self, project_path: Path) -> None:
        self.project_path = project_path
        self.build_path = project_path / "build"
        self.logger = logging.getLogger("rich")

    def _run(self, command: List[str]) -> None:
        self.logger.info("Executing: %s", " ".join(command))
        result = subprocess.run(
            command,
            cwd=self.project_path,
            capture_output=True,
            text=True,
            encoding="utf-8",
        )
        if result.returncode != 0:
            if result.stdout:
                self.logger.error("STDOUT:\n%s", result.stdout)
            if result.stderr:
                self.logger.error("STDERR:\n%s", result.stderr)
            raise subprocess.CalledProcessError(
                result.returncode,
                command,
                result.stdout,
                result.stderr,
            )

    def configure(self) -> None:
        self._run(["cmake", "-S", str(self.project_path), "-B", str(self.build_path)])

    def build(self, config: str = "") -> None:
        self.configure()
        command = ["cmake", "--build", str(self.build_path)]
        if config:
            command.extend(["--config", config])
        self._run(command)

    def clean(self) -> None:
        if (self.build_path / "CMakeCache.txt").exists():
            self._run(["cmake", "--build", str(self.build_path), "--target", "clean"])
        elif self.build_path.exists():
            shutil.rmtree(self.build_path)
