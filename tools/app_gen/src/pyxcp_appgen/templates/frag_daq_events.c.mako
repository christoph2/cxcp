<%
# Shared fragment: EEPROM-Kennung symbol + predefined DAQ event channels from
# the canonical 'groups' model. Requires "xcp.h" to be included beforehand.
%>\
#define BUILD_DATE __DATE__
#define BUILD_TIME __TIME__

#define XCP_MAKE_EPK(name) \
    const char Xcp_EEPROM_Kennung[] = name " " BUILD_DATE " " BUILD_TIME

XCP_MAKE_EPK("${name} V1.0");

XCP_DAQ_BEGIN_EVENTS
%for group in event_slots:
%if group is None:
    XCP_DAQ_DEFINE_EVENT("", 0, XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_1MS, 0),
%else:
    XCP_DAQ_DEFINE_EVENT(${a2l_string(group["name"])}, XCP_DAQ_EVENT_CHANNEL_TYPE_DAQ | XCP_DAQ_CONSISTENCY_DAQ_LIST, XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_${event_cycle(group["interval_ms"])[2]}, ${event_cycle(group["interval_ms"])[0]}),
%endif
%endfor
XCP_DAQ_END_EVENTS