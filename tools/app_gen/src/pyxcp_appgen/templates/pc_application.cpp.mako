#include <cstdint>
#include <chrono>
#include <thread>

extern "C" {
#include "xcp.h"
#include "xcp_hw.h"
#include "xcp_threads.h"
}

extern "C" {
% for measurement in measurements:
volatile ${c_type(measurement)} ${measurement_symbol(measurement)} = ${get_initializer(measurement)};
% endfor

XCP_DAQ_BEGIN_EVENTS
% for group in event_slots:
% if group is None:
    XCP_DAQ_DEFINE_EVENT("", 0, XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_1MS, 0),
% else:
    XCP_DAQ_DEFINE_EVENT(${a2l_string(group["name"])}, XCP_DAQ_EVENT_CHANNEL_TYPE_DAQ | XCP_DAQ_CONSISTENCY_DAQ_LIST, XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_${event_cycle(group["interval_ms"])[2]}, ${event_cycle(group["interval_ms"])[0]}),
% endif
% endfor
XCP_DAQ_END_EVENTS

Xcp_MemoryMappingResultType Xcp_HookFunction_AddressMapper(Xcp_MtaType *destination,
                                                             Xcp_MtaType const *source) {
    return XcpHw_MemoryMapper(destination, source);
}
}

extern "C" void Application_Run(void) {
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono;

% for group in groups:
% if group["interval_ms"] > 0:
    auto next_event_${group["event"]} = Clock::now();
% endif
% endfor
    while (!XcpThrd_IsShuttingDown()) {
        const auto now = Clock::now();
% for group in groups:
% if group["interval_ms"] > 0:
        if (now >= next_event_${group["event"]}) {
            XcpDaq_TriggerEvent(${group["event"]}U);
            next_event_${group["event"]} += milliseconds(${group["interval_ms"]});
            if (now > next_event_${group["event"]}) {
                next_event_${group["event"]} = now + milliseconds(${group["interval_ms"]});
            }
        }
% endif
% endfor
        std::this_thread::sleep_for(milliseconds(1));
    }
}
