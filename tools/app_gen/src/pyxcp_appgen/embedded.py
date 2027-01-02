"""Build/upload frontends for the microcontroller targets (Pico, ESP32).

Each manager wraps one vendor toolchain (CMake + Pico SDK, PlatformIO,
ESP-IDF) behind the same small interface the generator uses for PC and
Arduino projects. Missing toolchains produce actionable RuntimeErrors instead
of cryptic subprocess failures.
"""

from __future__ import annotations

import logging
import os
import shutil
import subprocess
import sys
from pathlib import Path

LOGGER = logging.getLogger("rich")


def find_program(*names: str) -> str | None:
    """Return the first executable found on PATH among *names*."""
    for name in names:
        found = shutil.which(name)
        if found:
            return found
    return None


def run_command(
    command: list[str],
    cwd: Path,
    hint: str = "",
    env: dict[str, str] | None = None,
) -> None:
    """Run a build command with captured output and consistent diagnostics."""
    LOGGER.info("Executing: %s", " ".join(command))
    try:
        result = subprocess.run(
            command,
            cwd=str(cwd),
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            env=env,
        )
    except FileNotFoundError as exc:
        message = f"'{command[0]}' was not found."
        if hint:
            message = f"{message} {hint}"
        raise RuntimeError(message) from exc
    if result.returncode != 0:
        LOGGER.error("%s failed with exit code %d", command[0], result.returncode)
        if result.stdout:
            LOGGER.error("STDOUT:\n%s", result.stdout)
        if result.stderr:
            LOGGER.error("STDERR:\n%s", result.stderr)
        raise subprocess.CalledProcessError(
            result.returncode, command, result.stdout, result.stderr
        )
    if LOGGER.isEnabledFor(logging.INFO):
        for stream_name in ("stdout", "stderr"):
            content = getattr(result, stream_name)
            if content:
                LOGGER.info(content.rstrip())


class PicoManager:
    """Configures, builds and uploads a generated Raspberry Pi Pico project.

    Build prerequisites: the Pico SDK (``PICO_SDK_PATH``), an arm-none-eabi
    toolchain and preferably Ninja. Upload flashes the produced UF2 onto a
    board that is plugged in BOOTSEL mode (mass-storage volume ``RPI-RP2``).
    """

    def __init__(self, project_path: Path, artifact_stem: str | None = None) -> None:
        self.project_path = Path(project_path)
        self.build_path = self.project_path / "build"
        # CMake names the executable after the model ('add_executable(${name})').
        self.artifact_stem = artifact_stem or self.project_path.name
        self.logger = LOGGER

    @property
    def elf_file(self) -> Path:
        return self.build_path / f"{self.artifact_stem}.elf"

    def configure(self, board: str | None = None) -> None:
        sdk_path = os.environ.get("PICO_SDK_PATH")
        if not sdk_path:
            raise RuntimeError(
                "PICO_SDK_PATH is not set. Install the Raspberry Pi Pico SDK and "
                "point PICO_SDK_PATH at its checkout "
                "(https://www.raspberrypi.com/documentation/pico-sdk/getting_started.html)."
            )
        command = ["cmake", "-S", str(self.project_path), "-B", str(self.build_path)]
        if board:
            command.append(f"-DPICO_BOARD={board}")
        # Prefer Ninja when available; the CMake default generator otherwise.
        if find_program("ninja", "ninja-build"):
            command.extend(["-G", "Ninja"])
        run_command(command, self.project_path)

    def build(self, board: str | None = None) -> None:
        self.configure(board)
        run_command(["cmake", "--build", str(self.build_path)], self.project_path)

    def clean(self) -> None:
        if self.build_path.exists():
            shutil.rmtree(self.build_path, ignore_errors=True)
            self.logger.info("Removed %s", self.build_path)

    def upload(self) -> None:
        """Copy the freshly built UF2 to a board waiting in BOOTSEL mode."""
        candidates = sorted(self.build_path.glob("*.uf2"))
        if not candidates:
            raise RuntimeError(
                f"No UF2 file found under {self.build_path}; run 'build' first."
            )
        uf2_file = candidates[-1]
        volume = find_boot_volume()
        if volume is None:
            raise RuntimeError(
                "No Raspberry Pi board in BOOTSEL mode found (expected a volume "
                "named 'RPI-RP2'). Hold the BOOTSEL button while plugging in (or "
                "re-plugging) the board, then retry the upload."
            )
        destination = volume / uf2_file.name
        shutil.copy2(uf2_file, destination)
        self.logger.info(
            "Flashed %s to %s — the board reboots into the new firmware.",
            destination,
            volume,
        )


class Esp32PlatformIoManager:
    """Runs PlatformIO Core ('pio') for a generated ESP32 Arduino-framework project."""

    def __init__(self, project_path: Path) -> None:
        self.project_path = Path(project_path)
        self.build_path = self.project_path / ".pio"
        self.logger = LOGGER

    @property
    def elf_file(self) -> Path:
        return self.build_path / "build" / "xcp_app" / "firmware.elf"

    def _pio_command(self) -> str:
        binary = find_program("pio", "platformio")
        if binary is None:
            raise RuntimeError(
                "PlatformIO Core not found. Install it with 'pip install "
                "platformio' (or follow https://docs.platformio.org/page/core/installation.html)."
            )
        return binary

    def build(self, env: str = "xcp_app") -> None:
        pio = self._pio_command()
        run_command(
            [pio, "run", "-d", str(self.project_path), "-e", env], self.project_path
        )

    def upload(self, port: str | None = None, env: str = "xcp_app") -> None:
        pio = self._pio_command()
        command = [pio, "run", "-d", str(self.project_path), "-e", env, "-t", "upload"]
        if port:
            command.extend(["--upload-port", port])
        run_command(command, self.project_path)

    def clean(self) -> None:
        if self.build_path.exists():
            shutil.rmtree(self.build_path, ignore_errors=True)
            self.logger.info("Removed %s", self.build_path)


class Esp32IdfManager:
    """Runs ESP-IDF ('idf.py') inside a prepared ESP-IDF environment."""

    def __init__(
        self,
        project_path: Path,
        artifact_stem: str | None = None,
        wired: bool = False,
    ) -> None:
        self.project_path = Path(project_path)
        self.build_path = self.project_path / "build"
        # The top-level CMakeLists calls project(${name}) with the model name.
        self.artifact_stem = artifact_stem or self.project_path.name
        self.wired = wired
        self.logger = LOGGER

    @property
    def elf_file(self) -> Path:
        return self.build_path / f"{self.artifact_stem}.elf"

    def _idf_command(self, extra: list[str] | None = None) -> list[str]:
        binary = find_program("idf.py")
        if binary is not None:
            command = [binary] + (extra or [])
        elif os.environ.get("IDF_PATH"):
            script = Path(os.environ["IDF_PATH"]) / "tools" / "idf.py"
            if not script.is_file():
                raise RuntimeError(
                    f"IDF_PATH is set but {script} does not exist; fix the ESP-IDF checkout."
                )
            command = [sys.executable, str(script)] + (extra or [])
        else:
            raise RuntimeError(
                "ESP-IDF tools unavailable. Open an ESP-IDF terminal (export.sh / "
                "export.bat / idf_cmd_windows) so idf.py and IDF_PATH are prepared."
            )
        return command

    def _prepare_wired_dependencies(self) -> None:
        if self.wired:
            # IDF component dependencies can depend on Kconfig values generated
            # by the first configure pass (for example the selected SPI PHY).
            for _ in range(2):
                run_command(
                    self._idf_command(["reconfigure"]),
                    self.project_path,
                    hint="Use an ESP-IDF exported shell.",
                    env={**os.environ, "PYTHONUTF8": "1"},
                )

    def build(self) -> None:
        self._prepare_wired_dependencies()
        run_command(
            self._idf_command(["build"]),
            self.project_path,
            hint="Use an ESP-IDF exported shell.",
            env={**os.environ, "PYTHONUTF8": "1"},
        )

    def upload(self, port: str | None = None) -> None:
        self._prepare_wired_dependencies()
        extra = ["-p", port] if port else []
        run_command(
            self._idf_command(extra + ["flash"]),
            self.project_path,
            hint="Connect the board and pass --port COMx if auto-detection fails.",
            env={**os.environ, "PYTHONUTF8": "1"},
        )

    def clean(self) -> None:
        if self.build_path.exists():
            shutil.rmtree(self.build_path, ignore_errors=True)
            self.logger.info("Removed %s (sdkconfig preserved)", self.build_path)

    def set_target(self, target: str) -> None:
        run_command(
            self._idf_command(
                ["set-target", "--project-dir", str(self.project_path), target]
            ),
            self.project_path,
            hint="Use an ESP-IDF exported shell.",
            env={**os.environ, "PYTHONUTF8": "1"},
        )


# ---------------------------------------------------------------------------
# BOOTSEL volume detection (shared by PicoManager.upload)
# ---------------------------------------------------------------------------

_RP2_VOLUME_LABEL = "RPI-RP2"


def _candidate_roots(platform_id: str) -> list[Path]:
    if platform_id == "win32":
        return []
    if sys.platform == "darwin":
        return [Path("/Volumes")]
    roots = [Path("/media"), Path("/mnt"), Path("/run/media")]
    return roots


def _find_linux_like_volume() -> Path | None:
    for root in _candidate_roots(sys.platform):
        if not root.is_dir():
            continue
        direct = root / _RP2_VOLUME_LABEL
        if direct.is_dir():
            return direct
        for child in sorted(root.iterdir()):
            mounted = child / _RP2_VOLUME_LABEL
            if mounted.is_dir():
                return mounted
    return None


def _find_windows_volume() -> Path | None:
    try:
        import ctypes
        from ctypes import wintypes
    except ImportError:  # pragma: no cover - non-Windows Python builds
        return None

    kernel32 = ctypes.windll.kernel32
    bitmask = kernel32.GetLogicalDrives()
    for index in range(26):
        if not (bitmask >> index) & 1:
            continue
        drive_root = f"{chr(ord('A') + index)}:\\"
        volume_name = ctypes.create_unicode_buffer(261)
        ok = kernel32.GetVolumeInformationW(
            wintypes.LPCWSTR(drive_root),
            volume_name,
            261,
            None,
            None,
            None,
            None,
            0,
        )
        if ok and volume_name.value.strip().upper() == _RP2_VOLUME_LABEL:
            return Path(drive_root)
    return None


def find_boot_volume() -> Path | None:
    """Locate the mounted BOOTSEL mass-storage volume of a Raspberry Pi chip."""
    if os.name == "nt":
        return _find_windows_volume()
    return _find_linux_like_volume()
