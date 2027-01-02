<%
# Shared fragment for every microcontroller target (pico / esp32-platformio /
# esp32-esp_idf). The includer must have included "xcp.h"
# beforehand. Written in the intersection of C and C++ so it compiles in
# .c and .cpp translation units alike; external contracts carry explicit
# extern "C" guards.
%>\
#ifdef __cplusplus
extern "C" {
#endif

% for measurement in measurements:
volatile ${c_type(measurement)} ${measurement_symbol(measurement)} = ${get_initializer(measurement)};
% endfor

static void XcpApp_RetainMeasurements(void) {
    /* Volatile reads keep measurements in the ELF even when the mapper is disabled. */
% for measurement in measurements:
    (void)${measurement_symbol(measurement)};
% endfor
}

Xcp_MemoryMappingResultType Xcp_HookFunction_AddressMapper(Xcp_MtaType *destination,
                                                         Xcp_MtaType const *source) {
    if (source->ext != 0U) {
        return XCP_MEMORY_NOT_MAPPED;
    }
% for measurement in measurements:
    {
        uintptr_t start = (uintptr_t)&${measurement_symbol(measurement)};
        uintptr_t address = (uintptr_t)source->address;
        if (address >= start && address - start < sizeof(${measurement_symbol(measurement)})) {
            *destination = *source;
            return XCP_MEMORY_MAPPED;
        }
    }
% endfor
    return XCP_MEMORY_NOT_MAPPED;
}

#ifdef __cplusplus
}
#endif
