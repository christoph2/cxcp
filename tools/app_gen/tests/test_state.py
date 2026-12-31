import json
from pathlib import Path

import pytest

from pyxcp_appgen.state import ProjectState


@pytest.fixture
def state(tmp_path):
    return ProjectState(tmp_path / ".project-state.json")


# ---------------------------------------------------------------------------
# board_has_changed / update_last_built_fqbn
# ---------------------------------------------------------------------------

def test_board_has_changed_no_previous_build(state):
    """With no recorded build, any fqbn is treated as changed."""
    assert state.board_has_changed("arduino:avr:uno") is True


def test_board_has_changed_same_fqbn(state):
    state.update_last_built_fqbn("arduino:avr:uno")
    assert state.board_has_changed("arduino:avr:uno") is False


def test_board_has_changed_different_fqbn(state):
    state.update_last_built_fqbn("arduino:avr:uno")
    assert state.board_has_changed("esp32:esp32:esp32s3") is True


def test_update_last_built_fqbn_persists(tmp_path):
    """State is written to disk and re-read correctly."""
    state_file = tmp_path / ".project-state.json"
    s = ProjectState(state_file)
    s.update_last_built_fqbn("esp32:esp32:esp32s3")
    s.save()

    s2 = ProjectState(state_file)
    assert s2.board_has_changed("esp32:esp32:esp32s3") is False
    assert s2.board_has_changed("arduino:avr:uno") is True


# ---------------------------------------------------------------------------
# elf_changed_since_last_a2l / update_last_a2l_elf_hash
# ---------------------------------------------------------------------------

def test_elf_changed_no_previous_hash(state, tmp_path):
    """With no recorded A2L ELF hash, the ELF is always considered changed."""
    elf = tmp_path / "sketch.ino.elf"
    elf.write_bytes(b"\x7fELF")
    assert state.elf_changed_since_last_a2l(elf) is True


def test_elf_changed_missing_elf(state, tmp_path):
    """Missing ELF file is treated as changed (no hash available)."""
    elf = tmp_path / "nonexistent.elf"
    assert state.elf_changed_since_last_a2l(elf) is True


def test_elf_changed_same_content(state, tmp_path):
    elf = tmp_path / "sketch.ino.elf"
    elf.write_bytes(b"\x7fELF\x00\x01")
    state.update_last_a2l_elf_hash(elf)
    assert state.elf_changed_since_last_a2l(elf) is False


def test_elf_changed_after_content_change(state, tmp_path):
    elf = tmp_path / "sketch.ino.elf"
    elf.write_bytes(b"\x7fELF\x00\x01")
    state.update_last_a2l_elf_hash(elf)

    # Simulate recompilation for a different board
    elf.write_bytes(b"\x7fELF\x00\x02")
    assert state.elf_changed_since_last_a2l(elf) is True


def test_update_last_a2l_elf_hash_persists(tmp_path):
    """State is written to disk and re-read correctly."""
    state_file = tmp_path / ".project-state.json"
    elf = tmp_path / "sketch.ino.elf"
    elf.write_bytes(b"\x7fELF\xde\xad\xbe\xef")

    s = ProjectState(state_file)
    s.update_last_a2l_elf_hash(elf)
    s.save()

    s2 = ProjectState(state_file)
    assert s2.elf_changed_since_last_a2l(elf) is False
