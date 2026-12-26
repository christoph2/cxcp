"""Conformance tests for the XCP slave state machine and RESUME mode.

Covers the slave-side scenarios of the RESUME mode specification
(ASAM MCD-1 XCP 1.5.0, sections 4.1.7 and 5.3): startup state selection,
persistent DAQ configuration, EV_RESUME_MODE, CONNECT during RESUME,
DISCONNECT / fatal-error cleanup, and transport-readiness gating.

The DAQ configuration is set up through the pybind11 bindings (the same
XcpDaq_* functions the wire commands call); everything that is protocol
observable (state transitions, SET_REQUEST, GET_STATUS, events, DTO
transfer) goes through the wire via dispatch_command().
"""

import sys

import pytest

from cxcp import (
    ERR_SUCCESS,
    MemoryInfo,
    Xcp_ConnectionStateType,
    Xcp_GetConnectionState,
    dispatch_command,
    get_daq_counts,
    mock_persistence_get_record_len,
    mock_persistence_reset,
    xcp_init,
    xcp_resume_get_session_config_id,
    xcp_resume_is_resume_mode,
    xcp_resume_is_transfer_active,
    xcp_resume_set_transport_ready,
    xcp_set_mta,
    xcp_tl_get_last_payload,
    xcp_tl_reset_last_send,
    xcpdaq_alloc,
    xcpdaq_alloc_odt,
    xcpdaq_alloc_odt_entry,
    xcpdaq_free,
    xcpdaq_set_list_mode,
    xcpdaq_set_pointer,
    xcpdaq_start_stop_single_list,
    xcpdaq_trigger_event,
    xcpdaq_write_entry,
)

CONNECT = 0xFF
DISCONNECT = 0xFE
GET_STATUS = 0xFD
SET_REQUEST = 0xF9
GET_DAQ_PROCESSOR_INFO = 0xDA
GET_DAQ_LIST_MODE = 0xDF
START_STOP_DAQ_LIST = 0xDE
START_STOP_SYNCH = 0xDD

CLEAR_DAQ_REQ = 0x08
STORE_DAQ_REQ_NO_RESUME = 0x02
STORE_DAQ_REQ_RESUME = 0x04
STORE_CAL_REQ = 0x01

SESSION_ID = 0x1234

# GET_DAQ_PROCESSOR_INFO / DAQ properties.
DAQ_PROP_RESUME_SUPPORTED = 0x04

# GET_DAQ_LIST_MODE response bits.
DAQ_LIST_MODE_RESUME = 0x80
DAQ_LIST_MODE_RUNNING = 0x40

# GET_STATUS session status bits.
SESSION_STATUS_DAQ_RUNNING = 0x40

# XCP error codes used below.
ERR_CMD_UNKNOWN = 0x20
ERR_MODE_NOT_VALID = 0x27
ERR_SEQUENCE = 0x29
ERR_OUT_OF_RANGE = 0x22


def _word(value):
    return value.to_bytes(2, sys.byteorder)


DAQ_DATA = _word(0x1234) + b"\x00\x00"


def _reset_slave():
    """Simulate a cold slave: empty non-volatile storage, clean TX capture."""
    mock_persistence_reset()
    xcp_tl_reset_last_send()


def _connect():
    xcp_init()
    _, _, response = dispatch_command(bytes((CONNECT, 0x00)))
    assert response[:1] == b"\xFF"


def _write_test_data(memory):
    """Put known bytes (0x34, 0x12) at test memory offset 0 via MODIFY_BITS."""
    xcp_set_mta(memory.absolute_address(0))
    _, _, response = dispatch_command(b"\xEC\x00\xFF\xFF" + _word(0x1234))
    assert response[:1] == b"\xFF"


def _configure_single_daq_list_selected():
    """One DAQ list: 1 ODT with a single 4-byte entry, event channel 0,
    selected for storage (START_STOP_DAQ_LIST mode 2)."""
    memory = MemoryInfo()
    _write_test_data(memory)

    assert xcpdaq_free() == ERR_SUCCESS
    assert xcpdaq_alloc(1) == ERR_SUCCESS
    assert xcpdaq_alloc_odt(0, 1) == ERR_SUCCESS
    assert xcpdaq_alloc_odt_entry(0, 0, 1) == ERR_SUCCESS
    xcpdaq_set_pointer(0, 0, 0)
    xcpdaq_write_entry(0, 4, 0, memory.absolute_address(0))
    xcpdaq_set_list_mode(0, 0, 0, 1, 0)  # mode 0, event channel 0, prescaler 1

    _, _, response = dispatch_command(bytes((START_STOP_DAQ_LIST, 0x02, 0x00, 0x00)))
    assert response[:1] == b"\xFF"


def _store(request_mode, session_id=SESSION_ID):
    _, _, response = dispatch_command(
        bytes((SET_REQUEST, request_mode)) + _word(session_id)
    )
    return response


def _resume_startup():
    """Store a RESUME configuration and restart the (simulated) slave."""
    _connect()
    _configure_single_daq_list_selected()
    assert _store(STORE_DAQ_REQ_RESUME)[:1] == b"\xFF"

    xcp_tl_reset_last_send()
    xcp_init()


def _last_payload():
    _, _, payload = xcp_tl_get_last_payload()
    return payload


# ---------------------------------------------------------------------------
# Startup state selection (STATE-002/003, scenarios 22.1-22.3)
# ---------------------------------------------------------------------------


def test_startup_without_configuration_is_disconnected():
    _reset_slave()
    xcp_init()

    assert Xcp_GetConnectionState() == Xcp_ConnectionStateType.XCP_DISCONNECTED
    assert xcp_resume_is_resume_mode() is False

    # Ordinary commands are ignored without a response (STATE-004).
    _, _, response = dispatch_command(bytes((GET_STATUS,)))
    assert response == b""

    # CONNECT establishes the session.
    _, _, response = dispatch_command(bytes((CONNECT, 0x00)))
    assert response[:1] == b"\xFF"
    assert Xcp_GetConnectionState() == Xcp_ConnectionStateType.XCP_CONNECTED


def test_startup_with_resume_configuration_enters_resume():
    _reset_slave()
    _resume_startup()

    # STATE-002: a stored RESUME configuration selects the RESUME state.
    assert Xcp_GetConnectionState() == Xcp_ConnectionStateType.XCP_RESUME
    assert xcp_resume_is_resume_mode() is True
    assert xcp_resume_get_session_config_id() == SESSION_ID

    # EV_RESUME_MODE is sent once the transport is ready.
    assert _last_payload() == b""
    xcp_resume_set_transport_ready(True)
    assert _last_payload() == b"\xFD\x00" + _word(SESSION_ID)
    xcp_tl_reset_last_send()
    xcp_resume_set_transport_ready(True)
    assert _last_payload() == b""

    # STATE-007: ordinary commands are ignored in RESUME.
    _, _, response = dispatch_command(bytes((GET_STATUS,)))
    assert response == b""

    # CONNECT remains accepted.
    _, _, response = dispatch_command(bytes((CONNECT, 0x00)))
    assert response[:1] == b"\xFF"
    assert Xcp_GetConnectionState() == Xcp_ConnectionStateType.XCP_CONNECTED


def test_resume_supported_capability_is_advertised():
    _reset_slave()
    _resume_startup()
    dispatch_command(bytes((CONNECT, 0x00)))

    _, _, response = dispatch_command(bytes((GET_DAQ_PROCESSOR_INFO,)))
    assert response[:1] == b"\xFF"
    assert response[1] & DAQ_PROP_RESUME_SUPPORTED


# ---------------------------------------------------------------------------
# CONNECT during RESUME (STATE-008, scenario 22.5)
# ---------------------------------------------------------------------------


def test_connect_during_resume_preserves_dto_transfer():
    _reset_slave()
    _resume_startup()

    # RESUME-011: automatic transfer waits until the physical communication
    # channel is operational.
    assert xcp_resume_is_transfer_active() is False
    xcp_tl_reset_last_send()
    xcpdaq_trigger_event(0)
    assert _last_payload() == b""

    xcp_resume_set_transport_ready(True)
    assert xcp_resume_is_transfer_active() is True

    # Automatic DAQ transfer: PID 0 + the 4-byte ODT entry.
    xcpdaq_trigger_event(0)
    assert _last_payload() == b"\x00" + DAQ_DATA

    # CONNECT during RESUME acknowledges and transitions to CONNECTED...
    _, _, response = dispatch_command(bytes((CONNECT, 0x00)))
    assert response[:1] == b"\xFF"
    assert Xcp_GetConnectionState() == Xcp_ConnectionStateType.XCP_CONNECTED

    # ...while the running DTO transfer is preserved (STATE-008).
    xcpdaq_trigger_event(0)
    assert _last_payload() == b"\x00" + DAQ_DATA

    # Auto-restored lists report RESUME=1 and RUNNING=1 (RESUME-009, 14.2).
    _, _, response = dispatch_command(bytes((GET_DAQ_LIST_MODE, 0x00, 0x00, 0x00)))
    assert response[:1] == b"\xFF"
    assert response[1] & DAQ_LIST_MODE_RESUME
    assert response[1] & DAQ_LIST_MODE_RUNNING


def test_connect_before_transport_ready_does_not_start_automatic_transfer():
    _reset_slave()
    _resume_startup()
    dispatch_command(bytes((CONNECT, 0x00)))
    xcp_tl_reset_last_send()
    xcpdaq_trigger_event(0)
    assert _last_payload() == b""

    xcp_resume_set_transport_ready(True)
    xcpdaq_trigger_event(0)
    assert _last_payload() == b"\x00" + DAQ_DATA


def test_multiple_selected_lists_survive_restart():
    _reset_slave()
    _connect()
    memory = MemoryInfo()
    _write_test_data(memory)
    assert xcpdaq_free() == ERR_SUCCESS
    assert xcpdaq_alloc(2) == ERR_SUCCESS
    for list_number in range(2):
        assert xcpdaq_alloc_odt(list_number, 1) == ERR_SUCCESS
    for list_number in range(2):
        assert xcpdaq_alloc_odt_entry(list_number, 0, 1) == ERR_SUCCESS
        xcpdaq_set_pointer(list_number, 0, 0)
        xcpdaq_write_entry(0, 4, 0, memory.absolute_address(0))
        xcpdaq_set_list_mode(list_number, 0, list_number, 1, 0)
        _, _, response = dispatch_command(bytes((START_STOP_DAQ_LIST, 2)) + _word(list_number))
        assert response[:1] == b"\xff"

    assert _store(STORE_DAQ_REQ_RESUME)[:1] == b"\xff"
    xcp_init()
    assert Xcp_GetConnectionState() == Xcp_ConnectionStateType.XCP_RESUME
    _, list_count, _ = get_daq_counts()
    assert list_count == 2
    xcp_resume_set_transport_ready(True)
    for list_number in range(2):
        xcpdaq_trigger_event(list_number)
        assert _last_payload() == bytes((list_number,)) + DAQ_DATA


def test_store_rejects_selection_that_would_renumber_lists():
    _reset_slave()
    _connect()
    memory = MemoryInfo()
    assert xcpdaq_free() == ERR_SUCCESS
    assert xcpdaq_alloc(2) == ERR_SUCCESS
    for list_number in range(2):
        assert xcpdaq_alloc_odt(list_number, 1) == ERR_SUCCESS
    for list_number in range(2):
        assert xcpdaq_alloc_odt_entry(list_number, 0, 1) == ERR_SUCCESS
        xcpdaq_set_pointer(list_number, 0, 0)
        xcpdaq_write_entry(0, 4, 0, memory.absolute_address(0))
        xcpdaq_set_list_mode(list_number, 0, list_number, 1, 0)
    _, _, response = dispatch_command(bytes((START_STOP_DAQ_LIST, 2)) + _word(1))
    assert response[:1] == b"\xff"
    assert _store(STORE_DAQ_REQ_RESUME)[:2] == bytes((0xfe, ERR_SEQUENCE))


# ---------------------------------------------------------------------------
# Persistent configuration without RESUME (scenario 22.2, sections 8.1-8.3)
# ---------------------------------------------------------------------------


def test_store_no_resume_restores_configuration_without_autostart():
    _reset_slave()
    _connect()
    _configure_single_daq_list_selected()
    assert _store(STORE_DAQ_REQ_NO_RESUME, 0xABCD)[:1] == b"\xFF"

    # Restart: the configuration is available, but no automatic transfer.
    xcp_tl_reset_last_send()
    xcp_init()

    assert Xcp_GetConnectionState() == Xcp_ConnectionStateType.XCP_DISCONNECTED
    assert xcp_resume_is_resume_mode() is False
    assert _last_payload() == b""  # No EV_RESUME_MODE.

    _, _, response = dispatch_command(bytes((CONNECT, 0x00)))
    assert response[:1] == b"\xFF"

    # GET_STATUS returns the stored Session Configuration ID.
    _, _, response = dispatch_command(bytes((GET_STATUS,)))
    assert response[:1] == b"\xFF"
    assert int.from_bytes(response[4:6], sys.byteorder) == 0xABCD
    assert not response[1] & SESSION_STATUS_DAQ_RUNNING

    # The configuration was restored (no need to repeat the DAQ setup)...
    _, list_count, _ = get_daq_counts()
    assert list_count == 1

    # ...and can be started explicitly (14.1: RESUME=0, RUNNING=0, SELECTED=0).
    _, _, response = dispatch_command(bytes((GET_DAQ_LIST_MODE, 0x00, 0x00, 0x00)))
    assert response[1] == 0

    _, _, response = dispatch_command(bytes((START_STOP_DAQ_LIST, 0x02, 0x00, 0x00)))
    assert response[:1] == b"\xFF"
    _, _, response = dispatch_command(bytes((START_STOP_SYNCH, 0x01)))
    assert response[:1] == b"\xFF"

    _, _, response = dispatch_command(bytes((GET_STATUS,)))
    assert response[1] & SESSION_STATUS_DAQ_RUNNING

    xcpdaq_trigger_event(0)
    assert _last_payload() == b"\x00" + DAQ_DATA


# ---------------------------------------------------------------------------
# DISCONNECT, CLEAR_DAQ_REQ and error handling (scenarios 22.7-22.9)
# ---------------------------------------------------------------------------


def test_disconnect_keeps_persistent_configuration():
    _reset_slave()
    _resume_startup()
    dispatch_command(bytes((CONNECT, 0x00)))

    _, _, response = dispatch_command(bytes((DISCONNECT,)))
    assert response[:1] == b"\xFF"
    assert Xcp_GetConnectionState() == Xcp_ConnectionStateType.XCP_DISCONNECTED

    # The persistent configuration survives disconnecting (section 16).
    assert mock_persistence_get_record_len() > 0

    # A new session still reports the stored Session Configuration ID,
    # while the session/DAQ state was reset.
    _, _, response = dispatch_command(bytes((CONNECT, 0x00)))
    assert response[:1] == b"\xFF"
    _, _, response = dispatch_command(bytes((GET_STATUS,)))
    assert int.from_bytes(response[4:6], sys.byteorder) == SESSION_ID
    assert not response[1] & SESSION_STATUS_DAQ_RUNNING

    # Restart enters RESUME again (the record was not erased).
    xcp_init()
    assert Xcp_GetConnectionState() == Xcp_ConnectionStateType.XCP_RESUME


def test_clear_daq_req_removes_stored_configuration():
    _reset_slave()
    _connect()
    _configure_single_daq_list_selected()
    assert _store(STORE_DAQ_REQ_RESUME)[:1] == b"\xFF"

    assert _store(CLEAR_DAQ_REQ, 0x0000)[:1] == b"\xFF"

    xcp_tl_reset_last_send()
    xcp_init()
    assert Xcp_GetConnectionState() == Xcp_ConnectionStateType.XCP_DISCONNECTED
    assert _last_payload() == b""  # Tombstone: no RESUME startup.

    dispatch_command(bytes((CONNECT, 0x00)))
    _, _, response = dispatch_command(bytes((GET_STATUS,)))
    assert int.from_bytes(response[4:6], sys.byteorder) == 0


def test_nonfatal_error_keeps_connected_state():
    _reset_slave()
    _connect()

    # An S2 error (ERR_OUT_OF_RANGE) does not change the top-level state
    # (STATE-010); the session stays operational. GET_DAQ_LIST_MODE:
    # reserved byte + DAQ list number (word).
    _, _, response = dispatch_command(bytes((GET_DAQ_LIST_MODE, 0x00)) + _word(5))
    assert response[:2] == bytes((0xFE, ERR_OUT_OF_RANGE))
    assert Xcp_GetConnectionState() == Xcp_ConnectionStateType.XCP_CONNECTED

    _, _, response = dispatch_command(bytes((GET_STATUS,)))
    assert response[:1] == b"\xFF"


# ---------------------------------------------------------------------------
# SET_REQUEST validation
# ---------------------------------------------------------------------------


@pytest.mark.parametrize("mode", [0x00, 0x10, 0x80, 0x06])
def test_set_request_rejects_invalid_mode(mode):
    _reset_slave()
    _connect()

    response = _store(mode)
    assert response[:2] == bytes((0xFE, ERR_MODE_NOT_VALID))
    assert Xcp_GetConnectionState() == Xcp_ConnectionStateType.XCP_CONNECTED


def test_set_request_store_cal_not_implemented():
    _reset_slave()
    _connect()

    response = _store(STORE_CAL_REQ)
    assert response[:2] == bytes((0xFE, ERR_CMD_UNKNOWN))


def test_set_request_without_selected_lists_fails():
    _reset_slave()
    _connect()

    # No DAQ lists are configured/selected at all.
    response = _store(STORE_DAQ_REQ_RESUME)
    assert response[:2] == bytes((0xFE, ERR_SEQUENCE))


def test_set_request_short_cto_rejected():
    _reset_slave()
    _connect()

    # SET_REQUEST requires the Session Configuration ID (4 bytes minimum).
    _, _, response = dispatch_command(bytes((SET_REQUEST, STORE_DAQ_REQ_RESUME)))
    assert response[:2] == bytes((0xFE, 0x21))  # ERR_CMD_SYNTAX
