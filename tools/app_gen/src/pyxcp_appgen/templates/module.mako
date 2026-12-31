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
        ${hex(protocol.get('version'))} ${hex(protocol.get('timeouts', {}).get('t1', 0))} ${hex(protocol.get('timeouts', {}).get('t2', 0))} ${hex(protocol.get('timeouts', {}).get('t3', 0))} ${hex(protocol.get('timeouts', {}).get('t4', 0))} ${hex(protocol.get('timeouts', {}).get('t5', 0))} ${hex(protocol.get('timeouts', {}).get('t6', 0))} ${hex(protocol.get('timeouts', {}).get('t7', 0))} ${hex(protocol.get('max_cto', 8))} ${hex(protocol.get('max_dto', 8))} ${endianness} ADDRESS_GRANULARITY_BYTE
% for cmd in sorted(optional_commands):
        OPTIONAL_CMD ${cmd}
% endfor
    /end PROTOCOL_LAYER
/end IF_DATA

/begin MOD_COMMON ""
    BYTE_ORDER ${endianness}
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
            /begin FIXED_EVENT_LIST
                EVENT ${daq['event']}
            /end FIXED_EVENT_LIST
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
