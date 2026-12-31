#include <cstdint>
#include <chrono>
#include <thread>

extern "C" {
#include "flsemu.h"
#include "xcp.h"
#include "xcp_hw.h"
#include "xcp_threads.h"
}

% for segment in segments:
% if segment["type"] == "RAM":
static uint8_t ${segment["c_name"]}_storage[${segment["size"]}] = {};
static FlsEmu_PersistentArrayType ${segment["c_name"]}_backing = {
    XCP_NULL, XCP_NULL, ${segment["c_name"]}_storage, 0
};
% endif
% endfor

extern "C" {
% for segment in segments:
static FlsEmu_SegmentType ${segment["c_name"]} = {
    "${segment["name"]}", ${segment["size"]}U, ${segment["write_size"]}U,
    ${segment["sector_size"]}U, ${segment["page_size"]}U, ${segment["blocks"]}U,
    static_cast<Xcp_PointerSizeType>(0x${format(segment["base_address"], "X")}),
    % if segment["type"] == "RAM":
    &${segment["c_name"]}_backing,
    % else:
    XCP_NULL,
    % endif
    0U, 0U, FLSEMU_${segment["type"]}, ${segment["address_extension"]}U
};
% endfor
static FlsEmu_SegmentType *FlsEmu_Segments[] = {
% for segment in segments:
    &${segment["c_name"]},
% endfor
};
extern const FlsEmu_ConfigType FlsEmu_Config = {
    ${len(segments)}U, FlsEmu_Segments
};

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
    Xcp_MemoryMappingResultType result = FlsEmu_MemoryMapper(destination, source);

    if (result != XCP_MEMORY_NOT_MAPPED) {
        return result;
    }

    return XcpHw_MemoryMapper(destination, source);
}
}

static void initialize_measurements() {
% for measurement in measurements:
    {
        Xcp_MtaType source = {
            ${measurement.get("extension", 0)}U,
            static_cast<Xcp_PointerSizeType>(${measurement["address"]})
        };
        Xcp_MtaType destination = {};
        if (FlsEmu_MemoryMapper(&destination, &source) == XCP_MEMORY_MAPPED) {
            *reinterpret_cast<volatile ${c_type(measurement)} *>(destination.address) = ${get_initializer(measurement)};
        }
    }
% endfor
}

extern "C" void Application_Initialize(void) {
    initialize_measurements();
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
