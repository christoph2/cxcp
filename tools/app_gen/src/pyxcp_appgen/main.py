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
from pyxcp_appgen.cxcp_config_defaults import DEFAULT_SPEC_PATH, render_xcp_config
from pyxcp_appgen.pc import (
    PcManager,
    assign_measurement_addresses,
    assign_pe_rva_addresses,
)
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
        select_board: bool = True,
        prepare_files: bool = True,
        verbose: bool = False,
    ) -> None:
        self.logger = logging.getLogger("rich")

        self.project_config_file: Path = Path(json_file).absolute()
        self.base_dir: Path = self.project_config_file.parent.absolute()

        raw_model = utils.load_config_json(self.project_config_file)
        self.model: dict[str, Any] = v2.load_and_normalize(
            raw_model,
            self.project_config_file.stem,
        )
        self.target = self.model["target"]
        self.transport = self.model["transport"]
        project_name = self.model["name"]

        # Output root: V1 'sketch' fixed directory for Arduino, configurable via
        # 'output_dir' for both targets (docs/schema-v2-proposal.md §2).
        if self.target == "pc":
            output_dir = self.model.get("output_dir") or f"generated/{project_name}"
        else:
            output_dir = self.model.get("output_dir") or "sketch"
        self.output_path: Path = self.base_dir / output_dir
        self.sketch_pth: Path = self.output_path
        # arduino-cli requires the sketch main file to carry the sketch folder's name
        # (historically always "sketch/sketch.ino"; custom output_dir folders renamed
        # it).
        self.sketch_ino: Path = self.sketch_pth / f"{self.sketch_pth.name}.ino"
        # arduino-cli names the ELF after the full sketch file: "<folder>.ino.elf".
        self.elf_file: Path = (
            self.sketch_pth / "arduino-build" / f"{self.sketch_ino.name}.elf"
        )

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
            if self.target == "arduino" else None
        )
        self._resolve_endianness()
        if prepare_files and self.target == "arduino":
            self._ensure_xcp_header()
        if prepare_files:
            self._ensure_xcp_config()

        if select_board and self.target == "arduino":
            self._handle_board_selection()

        self.symbol_addresses: dict[str, int] = {}
        self.renderer = Renderer(TEMPLATES_DIR, self.model, self.symbol_addresses)

    def __del__(self) -> None:
        state = getattr(self, "state", None)
        if state is not None:
            state.save()

    def _resolve_endianness(self) -> None:
        """Detect target byte order once; stored short ('MSB_LAST'/'MSB_FIRST') or
        None."""
        if self.target == "pc" and sys.platform == "win32":
            order = utils.get_byte_order_from_pe(self.elf_file)
        else:
            order = utils.get_byte_order_from_elf(self.elf_file)
        self.model["endianness"] = order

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
                    if av_fqbn and av_fqbn.startswith("esp32") and fqbn.startswith(
                            "esp32",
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
            ) + "\n",
            encoding="utf-8",
        )
        self.logger.info(f"Saved completed configuration: {self.project_config_file}")

    def _ensure_xcp_header(self) -> None:
        """Ensure xcp.h is present in the sketch root and tracked for changes."""
        dest = self.sketch_pth / "xcp.h"
        env_root = os.environ.get("CXCP_SRC_PATH")
        source = Path(env_root) / "tools" / "xcp.h" if env_root else None

        source_hash = (
            utils.sha256_hash_of_file(source) if source and source.exists() else None
        )
        dest_hash = utils.sha256_hash_of_file(dest)

        if source_hash is None and not dest.exists():
            raise FileNotFoundError(
                "xcp.h not found. Set CXCP_SRC_PATH to the cXCP repository root so "
                "tools/xcp.h is available.",
            )

        copy_needed = source_hash is not None and source_hash != dest_hash
        if copy_needed:
            if source is None:
                raise FileNotFoundError(
                    "Cannot copy xcp.h because no source path is available.",
                )
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, dest)
            self.logger.info(f"Copied xcp.h from {source} to {dest}")

        # Always track dest hash for build invalidation
        self.state.update_hash(dest)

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
        else:
            platform_name = self.target

        platform_display_name = (
            f"BlueParrot XCPon{self.transport} -- platform: {platform_name}"
        )
        overrides["XCP_GET_ID_0"] = platform_display_name
        overrides["XCP_GET_ID_1"] = platform_display_name

        extras = {"XCP_DAQ_MAX_EVENT_CHANNEL": len(self.model["groups"])}
        protocol = self.model.get("protocol", {})

        if self.target == "pc":
            overrides["XCP_ENABLE_ADDRESS_MAPPER"] = True
        extra_commands = []
        if protocol:
            block_mode = protocol.get("block_mode", {})
            slave_bm = block_mode.get("slave", False)
            master_bm = block_mode.get("master", {"max_bs": 0, "min_st": 0})
            if master_bm.get("max_bs", 0) > 0:
                overrides["XCP_MAX_BS"] = master_bm.get("max_bs", 0)
                overrides["XCP_MIN_ST"] = master_bm.get("min_st", 0)
                overrides["XCP_ENABLE_MASTER_BLOCKMODE"] = "XCP_ON"
                overrides["XCP_ENABLE_CAL_COMMANDS"] = "XCP_ON"
                extra_commands.append("DOWNLOAD_NEXT")
            if slave_bm:
                overrides["XCP_ENABLE_SLAVE_BLOCKMODE"] = "XCP_ON"
                overrides["XCP_ENABLE_CAL_COMMANDS"] = "XCP_ON"
        if needs_regen:
            render_xcp_config(
                dest,
                self.transport,
                optional_commands=self.model["optional_commands"] + extra_commands,
                overrides=overrides,
                extras=extras,
            )
            self.logger.info(f"Generated cXCP config header: {dest}")
        self.state.update_hash(dest)
        self.state.update_hash(spec_path)

    def _assign_pc_addresses(self) -> None:
        """Deterministically map PC measurement virtual addresses (idempotent)."""
        measurements = self.model["measurements"]
        self.symbol_addresses = assign_measurement_addresses(
            measurements,
            self.model["segments"],
        )
        pe_symbols = self.model.get("pe_symbols")
        if pe_symbols:
            pe_file = self.base_dir / pe_symbols["file"]
            rvas = utils.load_symbol_addresses_from_pe(
                pe_file,
                list(pe_symbols["aliases"].values()),
            )
            self.symbol_addresses.update(
                assign_pe_rva_addresses(
                    measurements,
                    self.model["segments"],
                    rvas,
                    pe_symbols["rva_base"],
                    pe_symbols["aliases"],
                    pe_symbols["required"],
                ),
            )
        self.renderer.symbol_addresses = self.symbol_addresses

    def generate(self, force: bool = False) -> None:
        """Generates the target-specific application sources."""
        if self.target == "pc":
            self._assign_pc_addresses()
            self.renderer.render_pc_project(self.output_path)
            self.logger.info("PC project successfully generated.")
            return

        if force or self.state.file_is_modified(self.project_config_file):
            self.renderer.render_sketch(self.sketch_ino)
            self.state.update_hash(self.project_config_file)
            self.logger.info("Sketch successfully generated.")
        else:
            self.logger.info("Sketch is up to date.")

    def build(self, force: bool = False) -> None:
        """Compiles the project to an ELF file."""
        if self.target == "pc":
            self.generate(force=force)
            PcManager(self.output_path).build()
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
        if self.target == "pc":
            # Re-derive the deterministic address map so a standalone 'a2l'
            # run (fresh process) stays consistent with 'generate'.
            self._assign_pc_addresses()
            self.renderer.render_a2l(self.output_path / self.a2l_file.name)
            self.renderer.render_xcp_rec_config(
                self.output_path / self.xcp_rec_config_file.name,
            )
            self.renderer.render_address_map(self.output_path / "address_map.json")
            return

        if not self.elf_file.exists():
            raise FileNotFoundError("ELF file missing. Please build first.")

        self.load_symbol_addresses()
        self.renderer.symbol_addresses = self.symbol_addresses

        elf_changed = self.state.elf_changed_since_last_a2l(self.elf_file)

        if force or elf_changed or self.state.file_is_modified(self.a2l_file):
            self.renderer.render_a2l(self.a2l_file)
            self.state.update_hash(self.a2l_file)
            self.logger.info(f"A2L file generated: {self.a2l_file}")

        if force or elf_changed or self.state.file_is_modified(
                self.xcp_rec_config_file,
        ):
            self.renderer.render_xcp_rec_config(self.xcp_rec_config_file)
            self.state.update_hash(self.xcp_rec_config_file)
            self.logger.info(
                f"XCP recorder config generated: {self.xcp_rec_config_file}",
            )
        if elf_changed:
            self.state.update_last_a2l_elf_hash(self.elf_file)

    def upload(self) -> None:
        """Uploads the sketch to the board."""
        if self.target == "pc":
            raise RuntimeError("The PC target cannot be uploaded to an Arduino board.")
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
        if self.arduino_manager is None:
            raise RuntimeError(
                "Arduino manager is unavailable for an Arduino target.",
            )
        self.arduino_manager.clean()

    def load_symbol_addresses(self) -> None:
        meas = self.renderer.get_measurements()
        symbol_list = [m.get("name") for m in meas if m.get("name")]
        self.symbol_addresses = utils.load_symbol_addresses_from_elf(
            self.elf_file,
            symbol_list,
        )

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
        level="INFO", format="%(message)s", datefmt="[%X]",
        handlers=[RichHandler(rich_tracebacks=True)],
    )

    parser = argparse.ArgumentParser(description="Generate app code from JSON model.")
    parser.add_argument("json_model", help="Path to the project JSON model file")
    parser.add_argument("--port", help="Serial port of the Arduino board (e.g., COM4)")
    parser.add_argument(
        "-v", "--verbose", action="store_true",
        help="Show verbose arduino-cli output for build and upload",
    )
    parser.add_argument(
        "--fqbn",
        help="Fully qualified board name for arduino-cli (e.g., arduino:avr:uno)",
    )

    subparsers = parser.add_subparsers(dest="command", help="Commands")

    generate_parser = subparsers.add_parser(
        "generate",
        help="Generate Arduino sketch from configuration",
    )
    generate_parser.add_argument(
        "--force",
        action="store_true",
        help="Force generation",
    )

    build_parser = subparsers.add_parser(
        "build",
        help="Compile the sketch to an ELF file",
    )
    build_parser.add_argument("--force", action="store_true", help="Force build")

    a2l_parser = subparsers.add_parser(
        "a2l",
        help="Extract symbols from ELF and generate A2L/pyXCP config",
    )
    a2l_parser.add_argument("--force", action="store_true", help="Force A2L generation")

    subparsers.add_parser("upload", help="Upload the sketch to the board")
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
            "-v", "--verbose", action="store_true", default=argparse.SUPPRESS,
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
                select_board=False,
                prepare_files=False,
            )
            gen.save_defaults()
            return

        gen = AppGenerator(
            args.json_model, port=args.port, fqbn=args.fqbn, verbose=args.verbose,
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
