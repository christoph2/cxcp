import subprocess

import pytest

from pyxcp_appgen.arduino import run_arduino_cli


def _result(code):
    return lambda *args, **kwargs: subprocess.CompletedProcess([], code, "out", "")


def test_success_does_not_raise(monkeypatch):
    monkeypatch.setattr(subprocess, "run", _result(0))
    run_arduino_cli(["version"])


def test_nonzero_exit_raises(monkeypatch):
    monkeypatch.setattr(subprocess, "run", _result(1))
    with pytest.raises(subprocess.CalledProcessError):
        run_arduino_cli(["version"])


def test_missing_cli_gives_hint(monkeypatch):
    def missing(*args, **kwargs):
        raise FileNotFoundError

    monkeypatch.setattr(subprocess, "run", missing)
    with pytest.raises(RuntimeError, match="arduino-cli not found"):
        run_arduino_cli(["version"])
