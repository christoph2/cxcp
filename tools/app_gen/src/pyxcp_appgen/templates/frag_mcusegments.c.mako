<%
# Shared fragment for every microcontroller target (pico / esp32-platformio /
# esp32-esp_idf). The includer must have included "xcp.h" and "flsemu.h"
# beforehand. Written in the intersection of C and C++ so it compiles in
# .c and .cpp translation units alike; external contracts carry explicit
# extern "C" guards.
%>\
/*
** Flash-Emulator memory layout derived from the project 'segments' model.
** Virtual addresses stay stable across builds; CAL/PAG commands operate on
** emulated pages backed by RAM (see flsemu_backend.c).
*/

#ifdef __cplusplus
extern "C" {
#endif

% for segment in segments:
% if segment["type"] == "RAM":
static uint8_t ${segment["c_name"]}_storage[${segment["size"]}] = {0};
static FlsEmu_PersistentArrayType ${segment["c_name"]}_backing = {
    XCP_NULL, XCP_NULL, ${segment["c_name"]}_storage, 0
};
% endif
% endfor

% for segment in segments:
static FlsEmu_SegmentType ${segment["c_name"]} = {
    "${segment["name"]}", ${segment["size"]}U, ${segment["write_size"]}U,
    ${segment["sector_size"]}U, ${segment["page_size"]}U, ${segment["blocks"]}U,
    (Xcp_PointerSizeType)0x${format(segment["base_address"], "X")},
% if segment["type"] == "RAM":
    &${segment["c_name"]}_backing,
% else:
    XCP_NULL, /* allocated by FlsEmu_OpenCreate via the backend below */
% endif
    0U, 0U, FLSEMU_${segment["type"]}, ${segment["address_extension"]}U
};
% endfor
static FlsEmu_SegmentType *FlsEmu_Segments[] = {
% for segment in segments:
    &${segment["c_name"]},
% endfor
};
static const FlsEmu_ConfigType FlsEmuConfig = {
    ${len(segments)}U, FlsEmu_Segments
};

/* Route XCP memory accesses through the Flash Emulator first. Unlike the PC
** target there is no OS-level XcpHw_MemoryMapper on microcontrollers, so
** unmapped regions are rejected instead of forwarded. */
Xcp_MemoryMappingResultType Xcp_HookFunction_AddressMapper(Xcp_MtaType *destination,
                                                         Xcp_MtaType const *source) {
    return FlsEmu_MemoryMapper(destination, source);
}

/* Initialize every measurement through its mapped virtual address. */
static void initialize_measurements(void) {
% for measurement in measurements:
    {
        Xcp_MtaType source = {
            ${int(measurement.get("extension") or 0)}U,
            (Xcp_PointerSizeType)(${measurement["address"]})
        };
        Xcp_MtaType destination = {0, 0};
        if (FlsEmu_MemoryMapper(&destination, &source) == XCP_MEMORY_MAPPED) {
            *(volatile ${c_type(measurement)} *)destination.address = ${get_initializer(measurement)};
        }
    }
% endfor
}

#ifdef __cplusplus
}
#endif