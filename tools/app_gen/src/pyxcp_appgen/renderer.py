"""Mako rendering of generated artifacts from the canonical V2 model."""

import json
import logging
from pathlib import Path
from typing import Any, Dict, List, Optional, Union

from mako.exceptions import text_error_template
from mako.lookup import TemplateLookup

from . import utils


class Renderer:
    """Handles rendering of Mako templates for source code and A2L files."""

    def __init__(
        self,
        templates_dir: str,
        model: Dict[str, Any],
        symbol_addresses: Dict[str, int],
    ):
        self.logger = logging.getLogger("rich")
        self.lookup = TemplateLookup(
            directories=[templates_dir],
            input_encoding="utf-8",
            output_encoding="utf-8",
        )
        self.model = model
        self.symbol_addresses = symbol_addresses
        # DAQ lists can be reallocated at runtime only when ALLOC_DAQ is enabled;
        # A2L DAQ_EVENT annotations are derived from this (proposal rule D2).
        self._variable_daq = "ALLOC_DAQ" in model.get("optional_commands", [])

    def _render_to_file(
        self,
        template_name: str,
        out_path: Path,
        **context: Any,
    ) -> None:
        try:
            tpl = self.lookup.get_template(template_name)
            render_ctx = {
                "model": self.model,
                "name": self.model["name"],
                "a2l_meta": self.model["a2l"],
                "optional_commands": self.model["optional_commands"],
                "protocol": self.model.get("protocol", {}),
                "measurements": self.model["measurements"],
                "characteristics": self.model["characteristics"],
                "groups": self.model["groups"],
                "segments": self.model["segments"],
                "endianness": self.model.get(
                    "endianness",
                ) or utils.MOD_COMMON_DEFAULT_BYTE_ORDER,
                "mod_common_alignments": utils.MOD_COMMON_ALIGNMENTS,
                "variable_daq": self._variable_daq,
                "symbol_addresses": self.symbol_addresses,
                "measurements_map": {m["name"]: m for m in
                    self.model.get("measurements", [])},
                "c_type": self.c_type,
                "get_initializer": self.get_initializer,
                "c_to_asam_type": self.c_to_asam_type,
                "measurement_entry": self.measurement_entry,
                "daq_event_for": self.daq_event_for,
                "measurement_a2l_address": self.measurement_a2l_address,
                "measurement_a2l_extension": self.measurement_a2l_extension,
                **context,
            }
            rendered = tpl.render(**render_ctx)
        except Exception:
            self.logger.error(text_error_template().render())
            raise

        out_path.parent.mkdir(parents=True, exist_ok=True)
        if isinstance(rendered, bytes):
            rendered = rendered.decode("utf-8")
        with open(out_path, "w", encoding="utf-8", newline="\n") as f:
            f.write(rendered)
        self.logger.info(f"Wrote rendered template to {out_path}")

    def render_sketch(self, sketch_ino_path: Path) -> None:
        self._render_to_file("arduino_src.mako", sketch_ino_path)

    def render_pc_project(self, output_dir: Path) -> None:
        self._render_to_file("pc_cmake.mako", output_dir / "CMakeLists.txt")
        self._render_to_file("pc_main.cpp.mako", output_dir / "main.cpp")
        self._render_to_file("pc_application.cpp.mako", output_dir / "application.cpp")

    def render_address_map(self, address_map_path: Path) -> None:
        address_map_path.parent.mkdir(parents=True, exist_ok=True)
        address_map_path.write_text(
            json.dumps(self.symbol_addresses, indent=2, sort_keys=True) + "\n",
            encoding="utf-8",
        )
        self.logger.info(f"Wrote generated address map to {address_map_path}")

    def render_a2l(self, a2l_file_path: Path) -> None:
        self._render_to_file("module.mako", a2l_file_path)

    def render_xcp_rec_config(self, config_path: Path) -> None:
        self._render_to_file("groups_measurements.mako", config_path)

    def get_measurements(self) -> list:
        return self.model.get("measurements", [])

    @staticmethod
    def c_type(measurement: Dict[str, Any]) -> str:
        data_type = measurement.get("type")
        if data_type not in utils.C_TYPES:
            known = ", ".join(sorted(utils.C_TYPES))
            raise ValueError(
                f"Measurement {measurement.get('name', '<unnamed>')!r} has "
                f"unsupported type "
                f"{data_type!r}. Known types: {known}.",
            )
        return utils.C_TYPES[data_type]

    @staticmethod
    def c_to_asam_type(tp: Optional[str]) -> str:
        return utils.TYPES.get(tp, "<none>") if tp else "<none>"

    @staticmethod
    def get_initializer(measurement: Dict[str, Any]) -> str:
        tp = measurement.get("type")
        return utils.INITIALIZERS.get(tp, "0") if tp else "0"

    def measurement_entry(
        self,
        item: Union[str, Dict[str, Any]],
        measurements_map: Dict[str, Dict[str, Any]],
        symbol_addresses: Dict[str, int],
    ) -> Optional[List[Any]]:
        name = item if isinstance(item, str) else item.get("name")
        if not name:
            return None
        meas = measurements_map.get(name, {})
        addr = symbol_addresses.get(name)
        extension = int(meas.get("extension") or 0)
        tp: str = meas.get("type", "")
        code: str = utils.TYPE_MAP_A2L.get(tp, "none")
        return [name, addr, extension, code]

    def daq_event_for(self, measurement_name: str) -> Optional[Dict[str, Any]]:
        """Derive a measurement's A2L DAQ_EVENT annotation from its first group."""
        for group in self.model.get("groups", []):
            if measurement_name in group.get("measurements", []):
                return {"event": group["event"], "variable": self._variable_daq}
        return None

    def measurement_a2l_address(self, measurement: Dict[str, Any]) -> str:
        """Stable virtual address for the A2L: ELF/PE symbols win over configured
        ones."""
        name = measurement["name"]
        if name in self.symbol_addresses:
            return f"0x{self.symbol_addresses[name]:X}"
        address = measurement.get("address")
        if address is None:
            return "0x0"
        try:
            value = int(address, 0) if isinstance(address, str) else int(address)
        except (TypeError, ValueError) as exc:
            raise ValueError(
                f"Measurement {name!r} has a non-numeric address {address!r}.",
            ) from exc
        return f"0x{value:X}"

    @staticmethod
    def measurement_a2l_extension(measurement: Dict[str, Any]) -> int:
        return int(measurement.get("extension") or 0)
