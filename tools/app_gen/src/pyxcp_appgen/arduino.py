import logging
import os
import shutil
import subprocess
import sys
from pathlib import Path
from typing import List, Union
from .utils import delete_directory


def find_arduino_cli() -> str:
    """Locate arduino-cli on PATH or bundled with the Arduino IDE (Windows)."""
    found = shutil.which("arduino-cli")
    if found:
        return found
    local_app_data = os.environ.get("LOCALAPPDATA")
    if local_app_data:
        bundled = Path(local_app_data).joinpath(
            "Programs", "Arduino IDE", "resources", "app", "lib",
            "backend", "resources", "arduino-cli.exe",
        )
        if bundled.is_file():
            return str(bundled)
    return "arduino-cli"


def run_arduino_cli(
    commands: List[str],
    working_directory: Union[str, Path] = ".",
    verbose: bool = False,
) -> None:
    """Executes an arduino-cli command and raises an exception on failure."""
    full_cmd = [find_arduino_cli()] + commands
    logging.getLogger("rich").info(f"Executing: {' '.join(full_cmd)}")
    try:
        result = subprocess.run(
            full_cmd,
            cwd=working_directory,
            capture_output=True,
            text=True,
            encoding='utf-8',
            errors='replace',
        )
    except FileNotFoundError as e:
        raise RuntimeError(
            "arduino-cli not found. Install it "
            "(https://arduino.github.io/arduino-cli/latest/installation/) "
            "and add it to PATH.",
        ) from e
    if result.returncode != 0:
        logging.getLogger("rich").error(
            f"arduino-cli failed with exit code {result.returncode}",
        )
        if result.stdout:
            logging.getLogger("rich").error(f"STDOUT:\n{result.stdout}")
        if result.stderr:
            logging.getLogger("rich").error(f"STDERR:\n{result.stderr}")
        raise subprocess.CalledProcessError(
            result.returncode,
            full_cmd,
            result.stdout,
            result.stderr,
        )
    if verbose:
        if result.stdout:
            logging.getLogger("rich").info(result.stdout.rstrip())
        if result.stderr:
            logging.getLogger("rich").info(result.stderr.rstrip())


class ArduinoManager:
    """Handles Arduino CLI operations like compile, upload, and clean."""

    def __init__(self, sketch_path: Path, verbose: bool = False):
        self.sketch_path = sketch_path
        self.verbose = verbose
        # arduino-cli expects the main .ino to share the sketch folder's name.
        self.main_source = sketch_path / f"{sketch_path.name}.ino"
        self.build_path = self.sketch_path / "arduino-build"

    def build(self, fqbn: str) -> None:
        """Compiles the project."""
        if not self.build_path.exists():
            self.build_path.mkdir(parents=True)
        commands = [
            "compile", "--fqbn", fqbn,
            "--build-path", str(self.build_path),
            str(self.main_source),
        ]
        if self.verbose:
            commands.insert(1, "-v")
        run_arduino_cli(commands, self.sketch_path, verbose=self.verbose)

    def upload(self, fqbn: str, port: str) -> None:
        """Uploads the compiled sketch to the board."""
        commands = [
            "upload", "-p", port, "--fqbn", fqbn,
            "--input-dir", str(self.build_path),
        ]
        if self.verbose:
            commands.insert(1, "-v")
        run_arduino_cli(commands, self.sketch_path, verbose=self.verbose)

    def clean(self) -> None:
        """Cleans the build artifacts."""
        try:
            if self.build_path.exists():
                delete_directory(self.build_path)
            logging.getLogger("rich").info("Clean successful.")
        except subprocess.CalledProcessError as e:
            logging.getLogger("rich").warning(
                f"Clean command failed but continuing: {e}",
            )
