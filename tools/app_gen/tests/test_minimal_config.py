import json

import pytest

from pyxcp_appgen.main import AppGenerator


def test_save_defaults_does_not_require_board_or_xcp_header(tmp_path):
    config = tmp_path / "minimal.json"
    config.write_text("{}", encoding="utf-8")

    generator = AppGenerator(str(config), select_board=False, prepare_files=False)
    generator.save_defaults()

    saved = json.loads(config.read_text(encoding="utf-8"))
    assert saved["name"] == "minimal"
    assert saved["target"] == "arduino"
    assert saved["transport"] == "SXI"
    assert saved["groups"][0]["measurements"] == ["measurement"]
    assert saved["segments"][0]["name"] == "calibration"
    assert "GET_VERSION" in saved["optional_commands"]
    assert not (tmp_path / "sketch" / "xcp_config.h").exists()


def test_optional_commands_are_normalized_before_saving(tmp_path):
    config = tmp_path / "minimal.json"
    config.write_text('{"optional_commands": ["gEt_Id"]}', encoding="utf-8")

    generator = AppGenerator(str(config), select_board=False, prepare_files=False)
    generator.save_defaults()

    saved = json.loads(config.read_text(encoding="utf-8"))
    assert saved["optional_commands"] == ["GET_ID"]


def test_optional_commands_must_be_a_json_list(tmp_path):
    config = tmp_path / "minimal.json"
    config.write_text('{"optional_commands": {"GET_ID": true}}', encoding="utf-8")

    with pytest.raises(ValueError, match="'optional_commands' must be a list"):
        AppGenerator(str(config), select_board=False, prepare_files=False)
