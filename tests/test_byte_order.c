#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "xcp.h"

#define CHECK(condition)                                                                                                           \
    do {                                                                                                                           \
        if (!(condition)) {                                                                                                        \
            fprintf(stderr, "Check failed at line %d: %s\n", __LINE__, #condition);                                                \
            return 1;                                                                                                              \
        }                                                                                                                          \
    } while (0)

uint16_t XcpTl_GetLastSend(uint8_t *buf, uint16_t max_len);
void     XcpTl_ResetLastSend(void);

int main(void) {
    const uint16_t one          = 1;
    const bool     little       = *(const unsigned char *)&one == 1;
    uint8_t        bytes[10]    = { 0 };
    Xcp_PduType    pdu          = { sizeof(bytes), bytes };
    uint8_t        request[]    = { XCP_CONNECT, 0 };
    Xcp_PduType    connect      = { sizeof(request), request };
    uint8_t        id_request[] = { XCP_GET_ID, 0 };
    Xcp_PduType    get_id       = { sizeof(id_request), id_request };
    uint8_t        response[256];
    const uint8_t *payload        = response + XCP_TRANSPORT_LAYER_BUFFER_OFFSET;
    uint16_t       dto            = XCP_MAX_DTO;
    const uint32_t checksum       = 0x1234;
    const uint32_t id_length      = sizeof(XCP_GET_ID_0) - 1;
    uint8_t        bad_record[16] = { 'X', 'C', 'P', 'V', 1, 1, 0, 0, 0xf0, 0xff, 0xff, 0xff };
    bool           resume;
    uint16_t       session_id;
    uint32_t       record_length;

    CHECK(!XcpResume_InspectRecord(bad_record, sizeof(bad_record), &resume, &session_id, &record_length));

    CHECK(Xcp_GetByteOrder() == (little ? XCP_BYTE_ORDER_INTEL : XCP_BYTE_ORDER_MOTOROLA));
    Xcp_SetWord(&pdu, 1, 0x1234);
    Xcp_SetDWord(&pdu, 3, 0x12345678);
    CHECK(bytes[1] == (little ? 0x34 : 0x12));
    CHECK(bytes[2] == (little ? 0x12 : 0x34));
    CHECK(bytes[3] == (little ? 0x78 : 0x12));
    CHECK(bytes[4] == (little ? 0x56 : 0x34));
    CHECK(bytes[5] == (little ? 0x34 : 0x56));
    CHECK(bytes[6] == (little ? 0x12 : 0x78));
    CHECK(Xcp_GetWord(&pdu, 1) == 0x1234);
    CHECK(Xcp_GetDWord(&pdu, 3) == 0x12345678);

    Xcp_Init();
    XcpTl_ResetLastSend();
    Xcp_DispatchCommand(&connect);
    CHECK(XcpTl_GetLastSend(response, sizeof(response)) >= XCP_TRANSPORT_LAYER_BUFFER_OFFSET + 8);
    CHECK(payload[0] == XCP_PACKET_IDENTIFIER_RES);
    CHECK((payload[2] & 1u) == Xcp_GetByteOrder());
    CHECK(memcmp(payload + 4, &dto, sizeof(dto)) == 0);

    XcpTl_ResetLastSend();
    Xcp_DispatchCommand(&get_id);
    CHECK(XcpTl_GetLastSend(response, sizeof(response)) >= XCP_TRANSPORT_LAYER_BUFFER_OFFSET + 8);
    CHECK(memcmp(payload + 4, &id_length, sizeof(id_length)) == 0);

    XcpTl_ResetLastSend();
    Xcp_SendChecksumPositiveResponse((Xcp_ChecksumType)checksum);
    CHECK(XcpTl_GetLastSend(response, sizeof(response)) >= XCP_TRANSPORT_LAYER_BUFFER_OFFSET + 8);
    CHECK(memcmp(payload + 4, &checksum, sizeof(checksum)) == 0);
    return 0;
}
