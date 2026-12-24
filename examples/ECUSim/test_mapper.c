#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
    #include <windows.h>
#elif defined(__linux__)
    #include <link.h>
#endif

#include "app_config.h"
#include "xcp.h"
#include "xcp_hw.h"

#define CHECK(condition)                                                                                                           \
    do {                                                                                                                           \
        if (!(condition)) {                                                                                                        \
            fprintf(stderr, "Check failed at line %d: %s\n", __LINE__, #condition);                                                \
            return 1;                                                                                                              \
        }                                                                                                                          \
    } while (0)

Xcp_OptionsType Xcp_Options = { 0 };

#if defined(__linux__)
static int main_image_base(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size;
    if (info->dlpi_name == NULL || info->dlpi_name[0] == '\0') {
        *(uintptr_t *)data = (uintptr_t)info->dlpi_addr;
        return 1;
    }
    return 0;
}
#endif

static int check_id(uint8_t type, const char *expected) {
    uint8_t     id_data[] = { XCP_GET_ID, type };
    Xcp_PduType request   = { sizeof(id_data), id_data };
    uint8_t    *payload   = Xcp_CtoOut.data + XCP_TRANSPORT_LAYER_BUFFER_OFFSET;
    uint32_t    length    = (uint32_t)strlen(expected);
    uint32_t    offset    = 0;

    Xcp_DispatchCommand(&request);
    CHECK(payload[0] == XCP_PACKET_IDENTIFIER_RES);
    CHECK(Xcp_GetDWord(&(Xcp_PduType){ Xcp_CtoOut.len, payload }, 4) == length);

    while (offset < length) {
        uint8_t     upload_data[] = { XCP_UPLOAD, (uint8_t)((length - offset > 7U) ? 7U : length - offset) };
        Xcp_PduType upload        = { sizeof(upload_data), upload_data };
        Xcp_DispatchCommand(&upload);
        CHECK(payload[0] == XCP_PACKET_IDENTIFIER_RES);
        CHECK(Xcp_CtoOut.len == (uint16_t)(upload_data[1] + 1U));
        CHECK(memcmp(payload + 1, expected + offset, upload_data[1]) == 0);
        offset += upload_data[1];
    }
    return 0;
}

int main(void) {
    Xcp_MtaType source          = Xcp_GetNonPagedAddress(Xcp_GetId0.name);
    Xcp_MtaType mapped          = { 0 };
    uintptr_t   image_base      = 0;
    void const *image_objects[] = { &Xcp_CtoOut, &Xcp_GetId0, Xcp_GetId0.name };
    size_t      image_idx;

    FlsEmu_Init(&FlsEmu_Config);
    XcpHw_Init();
    Xcp_GetState()->connected = XCP_TRUE;

    CHECK(check_id(0, XCP_GET_ID_0) == 0);
    CHECK(check_id(1, XCP_GET_ID_1) == 0);
    CHECK(Xcp_HookFunction_AddressMapper(&mapped, &source) == XCP_MEMORY_MAPPED);
    CHECK(mapped.address == source.address);
    source.ext = 1U;
    CHECK(Xcp_HookFunction_AddressMapper(&mapped, &source) == XCP_MEMORY_NOT_MAPPED);
    source.ext = 0U;
#if defined(_WIN32)
    image_base = (uintptr_t)GetModuleHandleA(NULL);
#elif defined(__linux__)
    CHECK(dl_iterate_phdr(main_image_base, &image_base) != 0);
#endif
    for (image_idx = 0; image_idx < sizeof(image_objects) / sizeof(image_objects[0]); ++image_idx) {
        source = Xcp_GetNonPagedAddress(image_objects[image_idx]);
        source.address -= image_base;
        if (FlsEmu_MemoryMapper(&mapped, &source) == XCP_MEMORY_NOT_MAPPED) {
            break;
        }
    }
    CHECK(image_idx < sizeof(image_objects) / sizeof(image_objects[0]));
    CHECK(Xcp_HookFunction_AddressMapper(&mapped, &source) == XCP_MEMORY_MAPPED);
    CHECK(mapped.address == (Xcp_PointerSizeType)image_objects[image_idx]);

    source.address = 0xc000U;
    source.ext     = 0;
    CHECK(Xcp_HookFunction_AddressMapper(&mapped, &source) == XCP_MEMORY_MAPPED);
    CHECK(mapped.address == (Xcp_PointerSizeType)FlsEmu_BasePointer(2));
    source.address = 0x8000U;
    source.ext     = 0xffU;
    CHECK(Xcp_HookFunction_AddressMapper(&mapped, &source) == XCP_MEMORY_ADDRESS_INVALID);

    FlsEmu_DeInit();
    XcpHw_Deinit();
    return 0;
}
