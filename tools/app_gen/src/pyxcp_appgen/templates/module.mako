<%
    flash_segments = [s for s in segments if s["type"] == "FLASH"]
    epk_segment = (flash_segments or segments)[0] if segments else None
    epk_text = f"{name}_EPK"
%>\
ASAP2_VERSION ${a2l_meta['asap2_version'][0]} ${a2l_meta['asap2_version'][1]}
/begin PROJECT ${name} ""
/begin HEADER ""
    VERSION "${a2l_meta['header_version']}"
    PROJECT_NO ${a2l_meta['project_no']}
/end HEADER

/begin MODULE ${name} ""
% for inc in a2l_meta['includes']:
/include "${inc}"
% endfor

/begin IF_DATA XCP
    /begin PROTOCOL_LAYER
        ${hex(protocol.get('version'))} ${hex(protocol.get('timeouts', {}).get('t1', 0))} ${hex(protocol.get('timeouts', {}).get('t2', 0))} ${hex(protocol.get('timeouts', {}).get('t3', 0))} ${hex(protocol.get('timeouts', {}).get('t4', 0))} ${hex(protocol.get('timeouts', {}).get('t5', 0))} ${hex(protocol.get('timeouts', {}).get('t6', 0))} ${hex(protocol.get('timeouts', {}).get('t7', 0))} ${hex(max_cto)} ${hex(max_dto)} ${endianness} ADDRESS_GRANULARITY_BYTE
% for cmd in sorted(optional_commands):
% if cmd == "GET_VERSION":
        OPTIONAL_LEVEL1_CMD ${cmd}
% else:
        OPTIONAL_CMD ${cmd}
% endif
% endfor
% if protocol["block_mode"]["slave"] or protocol["block_mode"]["master"]["max_bs"] > 0:
        COMMUNICATION_MODE_SUPPORTED BLOCK
% if protocol["block_mode"]["slave"]:
            SLAVE
% endif
% if protocol["block_mode"]["master"]["max_bs"] > 0:
            MASTER ${hex(protocol["block_mode"]["master"]["max_bs"])} ${hex(protocol["block_mode"]["master"]["min_st"])}
% endif
% endif
% if protocol.get("seed_and_key_external_function"):
        SEED_AND_KEY_EXTERNAL_FUNCTION ${a2l_string(protocol["seed_and_key_external_function"])}
% endif
    /end PROTOCOL_LAYER
% if daq_enabled:
    /begin DAQ
        ${"DYNAMIC" if config_defaults["XCP_DAQ_CONFIG_TYPE"] == "XCP_DAQ_CONFIG_TYPE_DYNAMIC" else "STATIC"} 0 ${len(event_slots)} 0
        OPTIMISATION_TYPE_DEFAULT ADDRESS_EXTENSION_FREE
        IDENTIFICATION_FIELD_TYPE_ABSOLUTE GRANULARITY_ODT_ENTRY_SIZE_DAQ_BYTE ${hex((max_dto - 1) & 0xFF)}
        NO_OVERLOAD_INDICATION
% if config_defaults["XCP_DAQ_ENABLE_PRESCALER"]:
        PRESCALER_SUPPORTED
% endif
% if config_defaults["XCP_ENABLE_RESUME_MODE"]:
        RESUME_SUPPORTED
% endif
% if config_defaults["XCP_DAQ_ENABLE_TIMESTAMPING"]:
        /begin TIMESTAMP_SUPPORTED
            1 ${{"XCP_DAQ_TIMESTAMP_SIZE_1": "SIZE_BYTE", "XCP_DAQ_TIMESTAMP_SIZE_2": "SIZE_WORD", "XCP_DAQ_TIMESTAMP_SIZE_4": "SIZE_DWORD"}[config_defaults["XCP_DAQ_TIMESTAMP_SIZE"]]} ${config_defaults["XCP_DAQ_TIMESTAMP_UNIT"].removeprefix("XCP_DAQ_TIMESTAMP_")}
        /end TIMESTAMP_SUPPORTED
% endif
% for group in groups:
<% cycle, unit, _ = event_cycle(group["interval_ms"]) %>\
        /begin EVENT ${a2l_string(group["name"])} ${a2l_string(event_short_name(group["name"]))}
            ${group["event"]} DAQ 1 ${cycle} ${unit} 0
        /end EVENT
% endfor
    /end DAQ
% endif
% if model["transport"] == "CAN":
    /begin XCP_ON_CAN
        0x0104
        CAN_ID_MASTER ${config_defaults["XCP_ON_CAN_INBOUND_IDENTIFIER"]}
        CAN_ID_SLAVE ${config_defaults["XCP_ON_CAN_OUTBOUND_IDENTIFIER"]}
    /end XCP_ON_CAN
% endif
/end IF_DATA

/begin MOD_COMMON ""
    BYTE_ORDER ${endianness.removeprefix('BYTE_ORDER_')}
% for keyword, value in mod_common_alignments:
    ${keyword} ${value}
% endfor
/end MOD_COMMON

% for c in characteristics:
/begin CHARACTERISTIC ${c['name']} "${c.get('comment','')}"
    VALUE
    ${c.get('value','0')}
    ${c_to_asam_type(c.get('type',''))}
    0
    NO_COMPU_METHOD
    ${c.get('min','0')}
    ${c.get('max','0')}
    PHYS_UNIT "${c.get('unit','')}"
/end CHARACTERISTIC

% endfor
% for m in measurements:
<% daq = daq_event_for(m['name']) %>\
/begin MEASUREMENT ${m['name']} "${m.get('comment','')}"
    ${c_to_asam_type(m.get('type',''))}
    ${m.get('compu_method','NO_COMPU_METHOD')}
    0
    0
    ${m.get('min','0')}
    ${m.get('max','0')}
    ECU_ADDRESS ${measurement_a2l_address(m)}
    ECU_ADDRESS_EXTENSION ${measurement_a2l_extension(m)}
    PHYS_UNIT "${m.get('unit','')}"
% if daq is not None:
    /begin IF_DATA XCP
        /begin DAQ_EVENT ${"VARIABLE" if daq['variable'] else "FIXED_EVENT_LIST"}
% if daq['variable']:
            /begin DEFAULT_EVENT_LIST
                EVENT ${daq['event']}
            /end DEFAULT_EVENT_LIST
% else:
            EVENT ${daq['event']}
% endif
        /end DAQ_EVENT
    /end IF_DATA
% endif
/end MEASUREMENT

% endfor
% for g in groups:
/begin GROUP ${g['name']} "${g.get('comment','')}"
% if g.get('measurements'):
    /begin REF_MEASUREMENT ${" ".join(g['measurements'])}
    /end REF_MEASUREMENT
% endif
/end GROUP

% endfor
% if epk_segment is not None:
/begin MOD_PAR ""
    EPK "${epk_text}" ADDR_EPK 0x${format(epk_segment['base_address'], 'X')}
% for index, mem in enumerate(segments):
    /begin MEMORY_SEGMENT ${mem['name']} "" DATA ${mem['type']} INTERN 0x${format(mem['base_address'], 'X')} ${mem['size']} -1 -1 -1 -1 -1
        /begin IF_DATA XCP
            /begin SEGMENT ${index} 2 0 0 0
% if mem.get('checksum'):
                /begin CHECKSUM ${mem['checksum']['type']}
                    MAX_BLOCK_SIZE ${mem['checksum'].get('max_block_size', '0xFFFFFFFF')}
                    EXTERNAL_FUNCTION ""
                /end CHECKSUM
% endif
% for page in range(mem['pages']):
                /begin PAGE ${page}
                    ECU_ACCESS_DONT_CARE
                    XCP_READ_ACCESS_DONT_CARE
                    ${"NOT_ALLOWED" if page in mem.get('protected_pages', []) else "XCP_WRITE_ACCESS_DONT_CARE"}
                /end PAGE
% endfor
            /end SEGMENT
        /end IF_DATA
    /end MEMORY_SEGMENT
% endfor
/end MOD_PAR
% endif

/end MODULE
/end PROJECT
