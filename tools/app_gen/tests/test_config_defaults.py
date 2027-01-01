import pytest

from pyxcp_appgen.cxcp_config_defaults import load_spec, render_xcp_config


def test_render_xcp_config_bth_includes_bluetooth_section(tmp_path):
    destination = tmp_path / "xcp_config.h"

    render_xcp_config(destination, "BTH")

    content = destination.read_text(encoding="utf-8")
    assert "#define TP_BLUETOOTH" in content
    assert "#define XCP_TRANSPORT_LAYER XCP_ON_BTH" in content
    assert "#define XCP_ON_BTH_ARDUINO_DRIVER" in content
    assert "#define XCP_ON_BTH_DEVICE_NAME" in content
    assert "#define XCP_ON_BTH_PIN" in content
    assert "#define XCP_ON_BTH_BLE_SERVICE_UUID" in content
    assert "#define XCP_ON_BTH_BLE_RX_UUID" in content
    assert "#define XCP_ON_BTH_BLE_TX_UUID" in content


def test_render_xcp_config_transport_groups_do_not_leak_between_calls(tmp_path):
    bth_destination = tmp_path / "bth_config.h"
    eth_destination = tmp_path / "eth_config.h"

    render_xcp_config(bth_destination, "BTH")
    render_xcp_config(eth_destination, "ETH")

    eth_content = eth_destination.read_text(encoding="utf-8")
    assert "#define XCP_ON_BTH_DEVICE_NAME" not in eth_content
    assert "#define XCP_ON_ETHERNET_PORT" in eth_content
    assert "#define XCP_ON_ETHERNET_DRIVER    XCP_ON_ETHERNET_DRIVER_WIFI" in eth_content
    assert "#define XCP_ON_ETHERNET_ARDUINO_DRIVER XCP_ON_ETHERNET_DRIVER" in eth_content


def test_optional_commands_are_case_insensitive_and_override_defaults(tmp_path):
    destination = tmp_path / "xcp_config.h"

    render_xcp_config(destination, "SXI", optional_commands=["gEt_Id", "get_pag_processor_info"])

    content = destination.read_text(encoding="utf-8")
    assert "#define XCP_ENABLE_GET_ID    XCP_ON" in content
    assert "#define XCP_ENABLE_GET_VERSION    XCP_OFF" in content
    assert "#define XCP_ENABLE_GET_PAG_PROCESSOR_INFO    XCP_ON" in content
    assert "#define XCP_ENABLE_PAG_COMMANDS    XCP_ON" in content


@pytest.mark.parametrize(
    ("commands", "spec_updates", "error"),
    [
        (["GET_SEED"], {}, "GET_SEED and UNLOCK"),
        (["ALLOC_DAQ"], {"XCP_DAQ_CONFIG_TYPE": "XCP_DAQ_CONFIG_TYPE_STATIC"}, "DAQ allocation commands"),
        (["ALLOC_ODT"], {}, "ALLOC_ODT requires ALLOC_DAQ"),
        (["ALLOC_DAQ", "ALLOC_ODT_ENTRY"], {}, "ALLOC_ODT_ENTRY requires ALLOC_ODT"),
        (["WRITE_DAQ_MULTIPLE"], {"XCP_MAX_CTO": "9"}, "XCP_MAX_CTO of at least 10"),
    ],
)
def test_optional_command_dependencies_are_validated(tmp_path, commands, spec_updates, error):
    spec = load_spec()
    for entry in spec:
        if entry["name"] in spec_updates:
            entry["default"] = spec_updates[entry["name"]]

    with pytest.raises(ValueError, match=error):
        render_xcp_config(tmp_path / "xcp_config.h", "SXI", spec=spec, optional_commands=commands)


def test_unknown_optional_command_is_rejected(tmp_path):
    with pytest.raises(ValueError, match="Unknown optional command"):
        render_xcp_config(tmp_path / "xcp_config.h", "SXI", optional_commands=["NOT_A_COMMAND"])
