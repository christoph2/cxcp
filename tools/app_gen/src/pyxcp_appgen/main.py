# python
import argparse
import json
import logging
import os
import platform
import shutil
import sys
import traceback
from pathlib import Path
from typing import Any

from arduinodisco import discover_boards
from rich.console import Console
from rich.logging import RichHandler
from rich.prompt import Prompt
from rich.table import Table

from pyxcp_appgen import utils, v2
from pyxcp_appgen.arduino import ArduinoManager
from pyxcp_appgen.cxcp_config_defaults import (
    DEFAULT_SPEC_PATH,
    OPTIONAL_COMMANDS_BY_GROUP,
    render_xcp_config,
)
from pyxcp_appgen.embedded import (
    Esp32IdfManager,
    Esp32PlatformIoManager,
    PicoManager,
)
from pyxcp_appgen.pc import PcManager
from pyxcp_appgen.renderer import Renderer
from pyxcp_appgen.state import ProjectState

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
TEMPLATES_DIR = os.path.join(SCRIPT_DIR, "templates")


class AppGenerator:
    """
    Generator für A2L- und Arduino-Quellcode basierend auf einem JSON-Modell.

    Akzeptiert das flache V2-Format sowie das legacy ``project.module.*``-Format
    (siehe ``pyxcp_appgen.v2``); intern arbeitet der Generator ausschließlich
    auf dem kanonischen Modell.
    """

    def __init__(
        self,
        json_file: str,
        port: str | None = None,
        fqbn: str | None = None,
        board: str | None = None,
        select_board: bool = True,
        prepare_files: bool = True,
        verbose: bool = False,
    ) -> None:
        self.logger = logging.getLogger("rich")

        self.project_config_file: Path = Path(json_file).absolute()
        self.base_dir: Path = self.project_config_file.parent.absolute()

        raw_model = utils.load_config_json(self.project_config_file)
        if board is not None:
            # CLI override; applicability is validated during normalization.
            raw_model["board"] = board
        self.model: dict[str, Any] = v2.load_and_normalize(
            raw_model,
            self.project_config_file.stem,
        )
        self.target = self.model["target"]
        self.transport = self.model["transport"]
        self.framework = self.model.get("framework")
        project_name = self.model["name"]

        # Output root: V1 'sketch' fixed directory for Arduino, configurable via
        # 'output_dir' everywhere; native/embedded toolchains default next to
        # the model under generated/<name>/ (docs/schema-v2-proposal.md §2).
        if self.target == "arduino":
            output_dir = self.model.get("output_dir") or "sketch"
        else:
            output_dir = self.model.get("output_dir") or f"generated/{project_name}"
        self.output_path: Path = self.base_dir / output_dir
        self.sketch_pth: Path = self.output_path
        # arduino-cli requires the sketch main file to carry the sketch folder's name
        # (historically always "sketch/sketch.ino"; custom output_dir folders renamed
        # it). Only meaningful for the arduino target but kept as stable metadata.
        self.sketch_ino: Path = self.sketch_pth / f"{self.sketch_pth.name}.ino"

        self.cli_port = port
        self.cli_fqbn = fqbn

        self.output_path.mkdir(parents=True, exist_ok=True)
        self.state = ProjectState(self.sketch_pth / ".project-state.json")

        if self.target == "arduino":
            # Remove a main file left behind by the previous fixed "sketch.ino" naming;
            # a second .ino in the folder would be merged into the translation unit.
            legacy_main = self.sketch_pth / "sketch.ino"
            if legacy_main != self.sketch_ino and legacy_main.exists():
                legacy_main.unlink()
                self.logger.info(f"Removed obsolete sketch file: {legacy_main}")

        self.a2l_file = self.sketch_pth / f"{project_name}.a2l"
        self.xcp_rec_config_file = self.sketch_pth / "xcp_rec_config.json"
        self.xcp_config_file = self.output_path / "xcp_config.h"

        self.arduino_manager = (
            ArduinoManager(self.sketch_pth, verbose=verbose)
            if self.target == "arduino"
            else None
        )
        self._resolve_endianness()
        if prepare_files:
            self._prepare_platform_assets()
            self._ensure_xcp_config()

        if select_board and self.target == "arduino":
            self._handle_board_selection()

        self.symbol_addresses: dict[str, int] = {}
        self.renderer = Renderer(TEMPLATES_DIR, self.model, self.symbol_addresses)

    def __del__(self) -> None:
        state = getattr(self, "state", None)
        if state is not None:
            state.save()

    @property
    def elf_file(self) -> Path:
        """Location of the firmware image produced by each target's toolchain."""
        if self.target == "arduino":
            return self.sketch_pth / "arduino-build" / f"{self.sketch_ino.name}.elf"
        if self.target == "pc":
            build = self.output_path / "build"
            executable = self.model["name"] + (
                ".exe" if sys.platform == "win32" else ""
            )
            candidates = [build / executable, build / "Debug" / executable]
            return next((path for path in candidates if path.is_file()), candidates[0])
        if self.target == "pico":
            # pico_add_extra_outputs writes <project>.elf beside the UF2/BIN outputs.
            return self.output_path / "build" / f"{self.model['name']}.elf"
        if self.framework == "platformio":
            return self.output_path / ".pio" / "build" / "xcp_app" / "firmware.elf"
        # esp_idf: default build directory named after project(${name}).
        return self.output_path / "build" / f"{self.model['name']}.elf"

    def _resolve_endianness(self) -> None:
        """Detect target byte order once; stored short ('MSB_LAST'/'MSB_FIRST') or
        None."""
        if self.target == "pc" and sys.platform == "win32":
            order = utils.get_byte_order_from_pe(self.elf_file)
        else:
            order = utils.get_byte_order_from_elf(self.elf_file)
        self.model["endianness"] = (
            order.value if isinstance(order, utils.ByteOrder) else order
        )

    def _handle_board_selection(self) -> None:
        available_boards: dict[str, str] = {}
        for board_info in discover_boards():
            fqbn = getattr(board_info.board, "fqbn", None)
            if fqbn:
                available_boards[board_info.port.device] = fqbn
        self.state.boards["available"] = available_boards

        if self.cli_port or self.cli_fqbn:
            if not self.cli_port or not self.cli_fqbn:
                raise RuntimeError(
                    "Both --port and --fqbn are required when selecting a board via "
                    "CLI.",
                )
            self.logger.info(
                f"Using CLI board selection: {self.cli_fqbn} on {self.cli_port}",
            )
            self.state.boards["selected"] = {self.cli_port: self.cli_fqbn}
            return

        selected_port_fqbn = self.state.boards.get("selected")
        if selected_port_fqbn:
            port, fqbn = next(iter(selected_port_fqbn.items()))
            if port in available_boards:
                if available_boards[port] == fqbn:
                    self.logger.info(
                        f"Using previously selected board: {fqbn} on {port}",
                    )
                    return  # Board is still valid
                else:
                    av_fqbn = available_boards.get(port)
                    if (
                        av_fqbn
                        and av_fqbn.startswith("esp32")
                        and fqbn.startswith(
                            "esp32",
                        )
                    ):
                        # Special case ESP32: Override genereic
                        # "esp32:esp32:esp32_family"
                        return

        selected_board = self.discover_board(available_boards)
        if selected_board:
            fqbn = getattr(selected_board.board, "fqbn", None)
            port = selected_board.port.device
            if not fqbn:
                raise RuntimeError("Selected board has no FQBN.")
            self.logger.info(f"Selected board: {fqbn}, Port: {port}")
            self.state.boards["selected"] = {port: fqbn}
        elif not self.state.boards.get("selected"):
            self.logger.error("No board selected or discovered. Cannot proceed.")
            raise RuntimeError("Board selection is required.")

    def save_defaults(self) -> None:
        """Persist the normalized canonical model so it can be edited as a template."""
        self.project_config_file.write_text(
            json.dumps(
                v2.canonical_for_export(self.model),
                indent=2,
                ensure_ascii=False,
            )
            + "\n",
            encoding="utf-8",
        )
        self.logger.info(f"Saved completed configuration: {self.project_config_file}")

    def _sync_repo_asset(self, relative_source: str, destination: Path) -> None:
        """Copy one file from the cXCP repository beside the project when it changed.

        Generated trees are regenerable artifacts: hand edits inside them are
        overwritten on the next run like elsewhere in this generator — persist
        customizations through the JSON model instead. An existing destination
        keeps working while CXCP_SRC_PATH is unset (offline regeneration).
        """
        env_root = os.environ.get("CXCP_SRC_PATH")
        source = Path(env_root) / relative_source if env_root else None

        source_hash = (
            utils.sha256_hash_of_file(source) if source and source.exists() else None
        )
        dest_hash = utils.sha256_hash_of_file(destination)

        if source_hash is None and not destination.exists():
            raise FileNotFoundError(
                f"{relative_source} not found. Set CXCP_SRC_PATH to the cXCP "
                "repository root so the asset can be copied.",
            )

        copy_needed = source_hash is not None and source_hash != dest_hash
        if copy_needed:
            if source is None or not source.exists():
                raise FileNotFoundError(
                    f"Cannot copy {relative_source} because no source path is "
                    f"available.",
                )
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, destination)
            self.logger.info(f"Copied {relative_source} to {destination}")

        # Always track the destination hash for build invalidation.
        self.state.update_hash(destination)

    def _prepare_platform_assets(self) -> None:
        """Distribute toolchain-specific repository assets into the output tree."""
        if self.target == "arduino":
            # Single-header cXCP distribution next to the sketch sources.
            self._sync_repo_asset(
                os.path.join("tools", "xcp.h"),
                self.sketch_pth / "xcp.h",
            )
            return

        if self.target == "pico":
            example_assets = os.path.join("examples", "debug_on_pico")
            self._sync_repo_asset(
                os.path.join(example_assets, "tusb_config.h"),
                self.output_path / "tusb_config.h",
            )
            self._sync_repo_asset(
                os.path.join(example_assets, "usb_descriptors.c"),
                self.output_path / "usb_descriptors.c",
            )
            return

        if self.target == "esp32" and self.framework == "esp_idf":
            example_dir = os.path.join("examples", "ESP32")
            sdkconfig = self.output_path / "sdkconfig"
            if not sdkconfig.exists():
                self._sync_repo_asset(os.path.join(example_dir, "sdkconfig"), sdkconfig)
            self._sync_repo_asset(
                os.path.join(example_dir, "main", "idf_component.yml"),
                self.output_path / "main" / "idf_component.yml",
            )

    def _ensure_xcp_config(self, force: bool = False) -> None:
        """Generate xcp_config.h from the JSON defaults."""
        spec_path = DEFAULT_SPEC_PATH
        dest = self.xcp_config_file
        needs_regen = (
            force
            or not dest.exists()
            or self.state.file_is_modified(spec_path)
            or self.state.file_is_modified(self.project_config_file)
        )
        overrides = {}
        if self.target == "pc":
            platform_name = platform.platform()
        elif self.target == "arduino":
            platform_name = "Arduino"
            boards = getattr(self.state, "boards", None)
            if boards is not None:
                selected_board = list(boards.get("selected", {}).values())
                if selected_board:
                    platform_name += f" ({selected_board[0]})"
        elif self.target == "pico":
            board = self.model.get("board") or "?"
            platform_name = f"Raspberry Pi Pico ({board})"
        elif self.target == "esp32":
            framework_label = (
                "PlatformIO" if self.framework == "platformio" else "ESP-IDF"
            )
            board = self.model.get("board")
            platform_name = f"ESP32 ({framework_label}" + (
                f", {board})" if board else ")"
            )
        else:
            platform_name = self.target

        platform_display_name = (
            f"BlueParrot XCPon{self.transport} -- platform: {platform_name}"
        )
        overrides["XCP_GET_ID_0"] = platform_display_name
        overrides["XCP_GET_ID_1"] = platform_display_name

        extras = {
            "XCP_DAQ_MAX_EVENT_CHANNEL": len(utils.event_slots(self.model["groups"])),
        }
        protocol = self.model.get("protocol", {})
        utils.protocol_packet_sizes(protocol, self.transport)
        overrides["XCP_MAX_CTO"] = protocol["max_cto"]
        overrides["XCP_MAX_DTO"] = protocol["max_dto"]

        if self.transport == "ETH":
            ethernet = self.model["ethernet"]
            overrides["XCP_ON_ETHERNET_PORT"] = ethernet["port"]
            overrides["XCP_ON_ETHERNET_DRIVER"] = (
                f"XCP_ON_ETHERNET_DRIVER_{ethernet['driver']}"
            )
            if self.target in ("arduino", "esp32"):
                overrides["XCP_ON_ETHERNET_WIFI_SSID"] = json.dumps(
                    ethernet["wifi_ssid"], ensure_ascii=False
                )
                overrides["XCP_ON_ETHERNET_WIFI_PASSWORD"] = json.dumps(
                    ethernet["wifi_password"], ensure_ascii=False
                )
                if (
                    ethernet["driver"] == "WIFI"
                    and not ethernet["wifi_ssid"]
                    and not ethernet["wifi_password"]
                ):
                    self.logger.warning(
                        "Wi-Fi SSID and password are empty; a network connection is unlikely."
                    )
            if self.target == "esp32" and self.framework == "esp_idf":
                self._sync_idf_network_config(ethernet)

        # Native and embedded generated projects provide their own mapper.
        if self.target == "pc":
            overrides["XCP_ENABLE_ADDRESS_MAPPER"] = True
        if protocol:
            block_mode = protocol.get("block_mode", {})
            slave_bm = block_mode.get("slave", False)
            master_bm = block_mode.get("master", {"max_bs": 0, "min_st": 0})
            if master_bm.get("max_bs", 0) > 0:
                overrides["XCP_MAX_BS"] = master_bm.get("max_bs", 0)
                overrides["XCP_MIN_ST"] = master_bm.get("min_st", 0)
                overrides["XCP_ENABLE_MASTER_BLOCKMODE"] = "XCP_ON"
                overrides["XCP_ENABLE_CAL_COMMANDS"] = "XCP_ON"
            if slave_bm:
                overrides["XCP_ENABLE_SLAVE_BLOCKMODE"] = "XCP_ON"
                overrides["XCP_ENABLE_CAL_COMMANDS"] = "XCP_ON"
        selected_commands = utils.effective_optional_commands(self.model)
        if self.target in ("pc", "pico", "esp32") and set(selected_commands) & set(
            OPTIONAL_COMMANDS_BY_GROUP["cmd_pag"]
        ):
            raise ValueError("Generated PC and MCU projects do not provide PAG hooks.")
        config_inputs = {
            "transport": self.transport,
            "overrides": {
                key: value
                for key, value in overrides.items()
                if key
                not in ("XCP_ON_ETHERNET_WIFI_SSID", "XCP_ON_ETHERNET_WIFI_PASSWORD")
            },
            "model_hash": utils.sha256_hash_of_file(self.project_config_file),
            "extras": extras,
            "optional_commands": selected_commands,
        }
        needs_regen = (
            needs_regen
            or self.state.state.get(
                "last_xcp_config_inputs",
            )
            != config_inputs
        )
        if needs_regen:
            render_xcp_config(
                dest,
                self.transport,
                optional_commands=selected_commands,
                overrides=overrides,
                extras=extras,
            )
            self.logger.info(f"Generated cXCP config header: {dest}")
            self.state.state["last_xcp_config_inputs"] = config_inputs
        self.state.update_hash(dest)
        self.state.update_hash(spec_path)

    def _sync_idf_network_config(self, ethernet: dict[str, Any]) -> None:
        """Apply JSON network settings without disturbing other sdkconfig options."""
        sdkconfig = self.output_path / "sdkconfig"
        wifi = ethernet["driver"] == "WIFI"
        updates = {
            "CONFIG_EXAMPLE_CONNECT_WIFI": "y" if wifi else None,
            "CONFIG_EXAMPLE_CONNECT_ETHERNET": None if wifi else "y",
        }
        if wifi:
            updates["CONFIG_EXAMPLE_WIFI_SSID_PWD_FROM_STDIN"] = None
            updates["CONFIG_EXAMPLE_WIFI_SSID"] = json.dumps(
                ethernet["wifi_ssid"], ensure_ascii=False
            )
            updates["CONFIG_EXAMPLE_WIFI_PASSWORD"] = json.dumps(
                ethernet["wifi_password"], ensure_ascii=False
            )
        original = sdkconfig.read_text(encoding="utf-8")
        lines = original.splitlines()
        remaining = dict(updates)
        result = []
        for line in lines:
            key = (
                line.split("=", 1)[0]
                if line.startswith("CONFIG_")
                else (
                    line.removeprefix("# ").removesuffix(" is not set")
                    if line.startswith("# CONFIG_") and line.endswith(" is not set")
                    else ""
                )
            )
            if not wifi and key in (
                "CONFIG_EXAMPLE_WIFI_SSID",
                "CONFIG_EXAMPLE_WIFI_PASSWORD",
                "CONFIG_EXAMPLE_WIFI_SSID_PWD_FROM_STDIN",
            ):
                continue
            if key in updates:
                if key not in remaining:
                    continue
                value = remaining.pop(key)
                result.append(
                    f"{key}={value}" if value is not None else f"# {key} is not set"
                )
            else:
                result.append(line)
        for key, value in remaining.items():
            result.append(
                f"{key}={value}" if value is not None else f"# {key} is not set"
            )
        rendered = "\n".join(result) + "\n"
        if rendered != original:
            sdkconfig.write_text(rendered, encoding="utf-8", newline="\n")

    def generate(self, force: bool = False) -> None:
        """Generates the target-specific application sources."""
        if self.target == "pc":
            self.renderer.render_pc_project(self.output_path)
            self.logger.info("PC project successfully generated.")
            return

        if self.target in ("pico", "esp32"):
            if self.target == "pico":
                self.renderer.render_pico_project(self.output_path)
            elif self.framework == "platformio":
                self.renderer.render_esp32_platformio_project(self.output_path)
            else:
                self.renderer.render_esp32_idf_project(self.output_path)
            self.logger.info(
                f"{self.model['name']} {self.target} project successfully generated.",
            )
            return

        if force or self.state.file_is_modified(self.project_config_file):
            self.renderer.render_sketch(self.sketch_ino)
            self.state.update_hash(self.project_config_file)
            self.logger.info("Sketch successfully generated.")
        else:
            self.logger.info("Sketch is up to date.")

    def _embedded_manager(self):
        """Instantiate the vendor toolchain frontend for pico/esp32 targets."""
        if self.target == "pico":
            return PicoManager(self.output_path, artifact_stem=self.model["name"])
        if self.framework == "platformio":
            return Esp32PlatformIoManager(self.output_path)
        return Esp32IdfManager(
            self.output_path,
            artifact_stem=self.model["name"],
            wired=self.model["ethernet"]["driver"] == "ETHERNET",
        )

    def _prepare_idf_target(self, manager: Esp32IdfManager) -> None:
        target = self.model.get("idf_target")
        previous = self.state.state.get("idf_target")
        if target is None:
            self.logger.warning(
                "No idf_target configured; ESP-IDF may select a default target "
                "that is incompatible with the actual hardware."
            )
            if previous is not None:
                self.state.state.pop("idf_target")
                self.state.save()
            return

        sdkconfig = self.output_path / "sdkconfig"
        configured = False
        if sdkconfig.is_file():
            configured = f'CONFIG_IDF_TARGET="{target}"' in sdkconfig.read_text(
                encoding="utf-8"
            ).splitlines()
        if previous == target and configured:
            return

        # set-target can invalidate the existing configuration even if it fails.
        self.state.state.pop("idf_target", None)
        self.state.save()
        manager.set_target(target)
        self._sync_idf_network_config(self.model["ethernet"])
        self.state.state["idf_target"] = target
        self.state.save()

    def build(self, force: bool = False) -> None:
        """Compiles the project to an ELF file."""
        if self.target == "pc":
            self.generate(force=force)
            PcManager(self.output_path).build()
            return

        if self.target in ("pico", "esp32"):
            # CMake/PlatformIO/ESP-IDF perform their own incremental rebuilds,
            # so freshness lives with the toolchain rather than hash gating here.
            self.generate(force=force)
            manager = self._embedded_manager()
            if isinstance(manager, Esp32IdfManager):
                self._prepare_idf_target(manager)
            if isinstance(manager, PicoManager):
                manager.build(self.model.get("board"))
            else:
                manager.build()
            if self.elf_file.exists():
                self.state.update_hash(self.elf_file)
                self.logger.info(f"Build successful. ELF file: {self.elf_file}")
            return

        # Ensure sources exist and match the current configuration even when
        # 'build' is invoked standalone (mirrors the PC branch above).
        self.generate(force=force)

        user_code = self.sketch_pth / "user_code.ino"
        if not user_code.exists():
            user_code.write_text(
                "// User code goes here\nvoid setup_user() {}\nvoid loop_user() {}\n",
                encoding="utf-8",
            )
            self.logger.info(f"Stub created: {user_code}")

        selected = self.state.boards.get("selected")
        if not selected:
            raise RuntimeError("No board selected. Build not possible.")
        fqbn = next(iter(selected.values()))

        rebuild_needed = (
            force
            or not self.elf_file.exists()
            or self.state.file_is_modified(self.sketch_ino)
            or self.state.file_is_modified(user_code)
            or self.state.board_has_changed(fqbn)
        )

        if rebuild_needed:
            if self.arduino_manager is None:
                raise RuntimeError(
                    "Arduino manager is unavailable for an Arduino target.",
                )
            self.arduino_manager.build(fqbn)
            if not self.elf_file.exists():
                raise RuntimeError(
                    f"arduino-cli finished but the expected ELF {self.elf_file} is "
                    "missing — inspect the build directory for the actual artifact "
                    "name.",
                )
            self.state.update_last_built_fqbn(fqbn)
            self.state.update_hash(self.elf_file)
            self.state.update_hash(self.sketch_ino)
            self.state.update_hash(user_code)
            self.logger.info(f"Build successful. ELF file: {self.elf_file}")
        else:
            self.logger.info("Build is up to date.")

    def create_a2l_artifacts(self, force: bool = False) -> None:
        """Extracts symbols and generates A2L + pyXCP config."""
        artifact = self.load_symbol_addresses()
        self.renderer.symbol_addresses = self.symbol_addresses
        self._resolve_endianness()
        elf_changed = self.state.elf_changed_since_last_a2l(artifact)
        symbols_changed = self.symbol_addresses != self.state.state.get(
            "last_a2l_symbol_addresses",
        )
        model_hash = utils.sha256_hash_of_file(self.project_config_file)
        model_changed = model_hash != self.state.state.get("last_a2l_model_hash")

        if (
            force
            or elf_changed
            or symbols_changed
            or model_changed
            or self.state.file_is_modified(
                self.a2l_file,
            )
        ):
            self.renderer.render_a2l(self.a2l_file)
            self.state.update_hash(self.a2l_file)
            self.logger.info(f"A2L file generated: {self.a2l_file}")

        if (
            force
            or elf_changed
            or symbols_changed
            or model_changed
            or self.state.file_is_modified(
                self.xcp_rec_config_file,
            )
        ):
            self.renderer.render_xcp_rec_config(self.xcp_rec_config_file)
            self.state.update_hash(self.xcp_rec_config_file)
            self.logger.info(
                f"XCP recorder config generated: {self.xcp_rec_config_file}",
            )
        if elf_changed:
            self.state.update_last_a2l_elf_hash(artifact)
        if self.target != "arduino":
            self.renderer.render_address_map(self.output_path / "address_map.json")
        self.state.state["last_a2l_model_hash"] = model_hash
        self.state.state["last_a2l_symbol_addresses"] = self.symbol_addresses.copy()

    def upload(self) -> None:
        """Uploads the generated firmware to the board."""
        if self.target == "pc":
            raise RuntimeError(
                "The PC target runs natively; there is nothing to upload.",
            )
        if self.target in ("pico", "esp32"):
            manager = self._embedded_manager()
            if isinstance(manager, Esp32IdfManager):
                self._prepare_idf_target(manager)
            if isinstance(manager, (Esp32IdfManager, Esp32PlatformIoManager)):
                manager.upload(self.cli_port)
            else:  # PicoManager flashes by copying the UF2 in BOOTSEL mode
                manager.upload()
            self.logger.info("Upload successful.")
            return
        selected = self.state.boards.get("selected")
        if not selected:
            raise RuntimeError("No board or port selected. Upload not possible.")
        port, fqbn = next(iter(selected.items()))
        if self.arduino_manager is None:
            raise RuntimeError(
                "Arduino manager is unavailable for an Arduino target.",
            )
        self.arduino_manager.upload(fqbn, port)
        self.logger.info("Upload successful.")

    def clean(self) -> None:
        if self.target == "pc":
            PcManager(self.output_path).clean()
            return
        if self.target in ("pico", "esp32"):
            self._embedded_manager().clean()
            return
        if self.arduino_manager is None:
            raise RuntimeError(
                "Arduino manager is unavailable for an Arduino target.",
            )
        self.arduino_manager.clean()

    def load_symbol_addresses(self) -> Path:
        pe_config = self.model.get("pe_symbols")
        if self.target == "pc" and sys.platform == "darwin":
            raise RuntimeError(
                "The macOS PC address mapper does not support executable symbols."
            )
        if pe_config and (sys.platform != "win32" or self.target != "pc"):
            raise ValueError("'pe_symbols' requires a Windows PC target.")
        if pe_config and (pe_config["rva_base"] != 0 or not pe_config["required"]):
            raise ValueError("PE symbols must use rva_base=0 and required=true.")
        artifact = self.base_dir / pe_config["file"] if pe_config else self.elf_file
        if not artifact.is_file():
            raise FileNotFoundError(
                f"Executable {artifact} not found; build the project first."
            )
        aliases = pe_config["aliases"] if pe_config else {}
        symbols = {}
        for measurement in self.renderer.get_measurements():
            if self.target != "arduino" and int(measurement.get("extension") or 0) != 0:
                raise ValueError(
                    "Generated measurement symbols require address extension 0."
                )
            name = measurement["name"]
            pe_symbol = measurement.get("pe_symbol")
            if pe_symbol and (self.target != "pc" or sys.platform != "win32"):
                raise ValueError("'pe_symbol' requires a Windows PC target.")
            symbols[name] = (
                pe_symbol
                or aliases.get(name)
                or self.renderer.measurement_symbol(measurement)
            )
        if self.target == "pc" and sys.platform == "win32":
            addresses = utils.load_symbol_addresses_from_pe(
                artifact, list(symbols.values())
            )
        else:
            addresses = utils.load_symbol_addresses_from_elf(
                artifact, list(symbols.values())
            )
        missing = [symbol for symbol in symbols.values() if symbol not in addresses]
        if missing:
            raise ValueError(
                f"Executable {artifact} is missing measurement symbols: {missing}."
            )
        self.symbol_addresses = {
            name: addresses[symbol] for name, symbol in symbols.items()
        }
        for name, address in self.symbol_addresses.items():
            if not isinstance(address, int) or not 0 <= address <= 0xFFFFFFFF:
                raise ValueError(
                    f"Symbol {name!r} address {address!r} does not fit an XCP address."
                )
        return artifact

    def discover_board(self, available_boards: dict[str, str]) -> Any | None:
        found_boards = discover_boards()
        if not found_boards:
            self.logger.warning("No boards found.")
            return None

        if len(found_boards) == 1:
            return found_boards[0]

        # Prioritize known boards
        known_ports = self.state.boards.get("available", {}).keys()
        sorted_boards = sorted(
            found_boards,
            key=lambda b: b.port.device not in known_ports,
        )

        console = Console()
        table = Table(title="Available boards")
        table.add_column("#", justify="right", style="cyan", no_wrap=True)
        table.add_column("FQBN", style="magenta")
        table.add_column("Port", style="green")

        for i, board_info in enumerate(sorted_boards):
            fqbn = getattr(board_info.board, "fqbn", "")
            table.add_row(str(i), fqbn, board_info.port.device)

        console.print(table)
        choices = [str(i) for i in range(len(sorted_boards))]
        choice = Prompt.ask("Select a board", choices=choices, default="0")
        return sorted_boards[int(choice)]


def main() -> None:
    logging.basicConfig(
        level="INFO",
        format="%(message)s",
        datefmt="[%X]",
        handlers=[RichHandler(rich_tracebacks=True)],
    )

    parser = argparse.ArgumentParser(description="Generate app code from JSON model.")
    parser.add_argument("json_model", help="Path to the project JSON model file")
    parser.add_argument("--port", help="Port used for build/upload flows (e.g., COM4)")
    parser.add_argument(
        "-v",
        "--verbose",
        action="store_true",
        help="Show verbose arduino-cli output for build and upload",
    )
    parser.add_argument(
        "--fqbn",
        help="Fully qualified board name for arduino-cli (e.g., arduino:avr:uno)",
    )
    parser.add_argument(
        "--board",
        help=(
            "Board override for pico (PICO_BOARD, e.g. 'pico2') or esp32 with "
            "'framework': \"platformio\" (e.g. 'esp32-s3-devkitc-1')"
        ),
    )

    subparsers = parser.add_subparsers(dest="command", help="Commands")

    generate_parser = subparsers.add_parser(
        "generate",
        help="Generate application sources for the configured target",
    )
    generate_parser.add_argument(
        "--force",
        action="store_true",
        help="Force generation",
    )

    build_parser = subparsers.add_parser(
        "build",
        help="Compile the project with its target toolchain",
    )
    build_parser.add_argument("--force", action="store_true", help="Force build")

    a2l_parser = subparsers.add_parser(
        "a2l",
        help="Extract symbols from ELF and generate A2L/pyXCP config",
    )
    a2l_parser.add_argument("--force", action="store_true", help="Force A2L generation")

    subparsers.add_parser(
        "upload",
        help="Flash/upload the built firmware to the board",
    )
    subparsers.add_parser("clean", help="Clean build artifacts")
    subparsers.add_parser(
        "migrate",
        help="Rewrite the JSON model in place using the V2 format",
    )

    parser.add_argument(
        "--force",
        action="store_true",
        help="Force execution of all steps in the default chain",
    )
    subparsers.add_parser(
        "save-defaults",
        help="Complete and save the configuration model",
    )
    for subparser in subparsers.choices.values():
        subparser.add_argument(
            "-v",
            "--verbose",
            action="store_true",
            default=argparse.SUPPRESS,
            help="Show verbose arduino-cli output for build and upload",
        )

    args = parser.parse_args()
    try:
        if args.command == "migrate":
            model_path = Path(args.json_model).absolute()
            document = utils.load_config_json(model_path)
            canonical = v2.migrate_document(document, model_path.stem)
            model_path.write_text(
                json.dumps(canonical, indent=2, ensure_ascii=False) + "\n",
                encoding="utf-8",
            )
            logging.getLogger("rich").info(
                f"Migrated configuration to V2 format: {model_path}",
            )
            return

        if args.command == "save-defaults":
            gen = AppGenerator(
                args.json_model,
                port=args.port,
                fqbn=args.fqbn,
                board=args.board,
                select_board=False,
                prepare_files=False,
            )
            gen.save_defaults()
            return

        gen = AppGenerator(
            args.json_model,
            port=args.port,
            fqbn=args.fqbn,
            board=args.board,
            verbose=args.verbose,
        )
        force = getattr(args, "force", False)

        if args.command == "generate":
            gen.generate(force=force)
        elif args.command == "build":
            gen.build(force=force)
        elif args.command == "a2l":
            gen.create_a2l_artifacts(force=force)
        elif args.command == "upload":
            gen.upload()
        elif args.command == "clean":
            gen.clean()
        else:
            # Full chain
            gen.generate(force=force)
            gen.build(force=force)
            gen.create_a2l_artifacts(force=force)

    except (ValueError, FileNotFoundError, RuntimeError) as e:
        logging.getLogger("rich").error(f"A clear error occurred: {e}")
        sys.exit(1)
    except Exception as e:  # noqa: BLE001
        logging.getLogger("rich").error(f"An unexpected error occurred: {e}")
        traceback.print_exc()
        sys.exit(1)


if __name__ == "__main__":
    main()
