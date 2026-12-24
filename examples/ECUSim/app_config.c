#include "app_config.h"

#include <stdint.h>

#include "xcp.h"
#include "xcp_hw.h"

#define CALRAM_SIZE     (16U * 1024U)
#define CALRAM_ADDRESS  (0xc000U)
#define FLS_SECTOR_SIZE (256U)
#define FLS_PAGE_SIZE   (16U * 1024U)

static uint8_t                    calram[CALRAM_SIZE];
static FlsEmu_PersistentArrayType ECUSim_RamBacking = { XCP_NULL, XCP_NULL, calram, 0 };

static FlsEmu_SegmentType ECUSim_PagedFlash = {
    "ECUSim_Flash", FLSEMU_KB(512), 2, FLS_SECTOR_SIZE, FLS_PAGE_SIZE, 4, 0x8000, XCP_NULL, 0, 0, FLSEMU_FLASH, 0
};

static FlsEmu_SegmentType ECUSim_Eeprom = { "ECUSim_EEPROM", FLSEMU_KB(4), 2, 4, FLSEMU_KB(4),  1,
                                            0x4000,          XCP_NULL,     0, 0, FLSEMU_EEPROM, 0 };

static FlsEmu_SegmentType ECUSim_Ram = { "ECUSim_RAM",   CALRAM_SIZE,        1, 1, CALRAM_SIZE, 1,
                                         CALRAM_ADDRESS, &ECUSim_RamBacking, 0, 0, FLSEMU_RAM,  0 };

static FlsEmu_SegmentType const *segments[] = {
    &ECUSim_PagedFlash,
    &ECUSim_Eeprom,
    &ECUSim_Ram,
};

const FlsEmu_ConfigType FlsEmu_Config = {
    3,
    (FlsEmu_SegmentType **)segments,
};

/* Simulator only: this does not restrict network clients' memory access. */
bool Xcp_HookFunction_CheckMemoryAccess(Xcp_MtaType mta, uint32_t length, Xcp_MemoryAccessType access, bool programming) {
    XCP_UNREFERENCED_PARAMETER(mta);
    XCP_UNREFERENCED_PARAMETER(length);
    XCP_UNREFERENCED_PARAMETER(access);
    XCP_UNREFERENCED_PARAMETER(programming);
    return XCP_TRUE;
}

Xcp_MemoryMappingResultType Xcp_HookFunction_AddressMapper(Xcp_MtaType *dst, Xcp_MtaType const *src) {
    Xcp_MemoryMappingResultType result = FlsEmu_MemoryMapper(dst, src);

    if (result != XCP_MEMORY_NOT_MAPPED) {
        return result;
    }

    return XcpHw_MemoryMapper(dst, src);
}
