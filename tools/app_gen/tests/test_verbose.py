import logging
import subprocess
import sys
from unittest.mock import Mock

import pytest

from pyxcp_appgen import main
from pyxcp_appgen.arduino import ArduinoManager


@pytest.mark.parametrize(
    ("arguments", "verbose", "command"),
    [
        (["model.json", "build"], False, "build"),
        (["-v", "model.json", "build"], True, "build"),
        (["model.json", "--verbose", "build"], True, "build"),
        (["model.json", "build", "--verbose"], True, "build"),
        (["model.json", "upload", "-v"], True, "upload"),
        (["model.json", "-v"], True, None),
    ],
)
def test_cli_passes_verbose_to_generator(monkeypatch, arguments, verbose, command):
    generator = Mock()
    factory = Mock(return_value=generator)
    monkeypatch.setattr(main, "AppGenerator", factory)
    monkeypatch.setattr(sys, "argv", ["pyxcp-appgen", *arguments])

    main.main()

    factory.assert_called_once_with(
        "model.json", port=None, fqbn=None, board=None, verbose=verbose,
    )
    if command:
        getattr(generator, command).assert_called_once()
    else:
        generator.build.assert_called_once()


@pytest.mark.parametrize("verbose", [False, True])
@pytest.mark.parametrize("operation", ["build", "upload"])
def test_arduino_commands_and_output(monkeypatch, tmp_path, caplog, verbose, operation):
    run = Mock(return_value=subprocess.CompletedProcess([], 0, "stdout text", "stderr text"))
    monkeypatch.setattr(subprocess, "run", run)
    manager = ArduinoManager(tmp_path, verbose=verbose)

    with caplog.at_level(logging.INFO, logger="rich"):
        if operation == "build":
            manager.build("arduino:avr:uno")
        else:
            manager.upload("arduino:avr:uno", "COM4")

    args = run.call_args.args[0]
    assert args[1] == ("compile" if operation == "build" else "upload")
    assert ("-v" in args) is verbose
    assert ("stdout text" in caplog.text) is verbose
    assert ("stderr text" in caplog.text) is verbose


def test_generator_passes_verbose_to_arduino_manager(tmp_path):
    config = tmp_path / "model.json"
    config.write_text("{}", encoding="utf-8")

    generator = main.AppGenerator(
        str(config), select_board=False, prepare_files=False, verbose=True,
    )

    assert generator.arduino_manager.verbose is True
