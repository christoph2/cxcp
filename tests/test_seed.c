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

static uint8_t  seed[255];
static uint8_t  seed_length;
static unsigned seed_calls;
static unsigned unlock_calls;
static bool     seed_available = true;

bool Xcp_HookFunction_GetSeed(uint8_t resource, Xcp_1DArrayType *result) {
    (void)resource;
    ++seed_calls;
    result->length = seed_length;
    result->data   = seed;
    return seed_available;
}

bool Xcp_HookFunction_Unlock(uint8_t resource, Xcp_1DArrayType const *key) {
    ++unlock_calls;
    return resource == XCP_RESOURCE_DAQ && key->length == 1 && key->data[0] == 0xA5;
}

static uint16_t request(uint8_t *data, uint16_t length, uint8_t *response) {
    Xcp_PduType pdu = { length, data };
    XcpTl_ResetLastSend();
    Xcp_DispatchCommand(&pdu);
    return XcpTl_GetLastSend(response, 256);
}

static int run_seed(uint8_t length) {
    uint8_t  connect[]     = { XCP_CONNECT, 0 };
    uint8_t  get_seed[]    = { XCP_GET_SEED, 0, XCP_RESOURCE_DAQ };
    uint8_t  unlock[]      = { XCP_UNLOCK, 1, 0xA5 };
    uint8_t  response[256] = { 0 };
    uint8_t *payload       = response + XCP_TRANSPORT_LAYER_BUFFER_OFFSET;
    unsigned offset        = 0;
    unsigned calls_before  = seed_calls;

    seed_length = length;
    for (unsigned index = 0; index < length; ++index) {
        seed[index] = (uint8_t)index;
    }
    Xcp_Init();
    request(connect, sizeof(connect), response);
    while (offset < length) {
        unsigned remaining = length - offset;
        unsigned chunk     = remaining < 6 ? remaining : 6;
        CHECK(request(get_seed, sizeof(get_seed), response) == XCP_TRANSPORT_LAYER_BUFFER_OFFSET + 2 + chunk);
        CHECK(payload[0] == XCP_PACKET_IDENTIFIER_RES);
        CHECK(payload[1] == remaining);
        CHECK(memcmp(payload + 2, seed + offset, chunk) == 0);
        offset += chunk;
        get_seed[1] = 1;
        get_seed[2] = 0;
    }
    CHECK(seed_calls == calls_before + 1);
    CHECK(request(unlock, sizeof(unlock), response) == XCP_TRANSPORT_LAYER_BUFFER_OFFSET + 2);
    CHECK(payload[0] == XCP_PACKET_IDENTIFIER_RES);
    CHECK((payload[1] & XCP_RESOURCE_DAQ) == 0);
    CHECK(request(get_seed, sizeof(get_seed), response) >= XCP_TRANSPORT_LAYER_BUFFER_OFFSET + 2);
    CHECK(payload[0] == XCP_PACKET_IDENTIFIER_ERR && payload[1] == ERR_SEQUENCE);
    get_seed[1] = 0;
    get_seed[2] = XCP_RESOURCE_DAQ;
    CHECK(request(get_seed, sizeof(get_seed), response) == XCP_TRANSPORT_LAYER_BUFFER_OFFSET + 2);
    CHECK(payload[0] == XCP_PACKET_IDENTIFIER_RES && payload[1] == 0);
    return 0;
}

int main(void) {
    uint8_t       connect[]     = { XCP_CONNECT, 0 };
    uint8_t       get_seed[]    = { XCP_GET_SEED, 1, 0 };
    uint8_t       unlock[]      = { XCP_UNLOCK, 1, 0xA5 };
    uint8_t       response[256] = { 0 };
    uint8_t      *payload       = response + XCP_TRANSPORT_LAYER_BUFFER_OFFSET;
    const uint8_t lengths[]     = { 1, 6, 7, 12, 13, 16, 255 };

    for (unsigned index = 0; index < sizeof(lengths); ++index) {
        CHECK(run_seed(lengths[index]) == 0);
    }
    Xcp_Init();
    request(connect, sizeof(connect), response);
    request(get_seed, sizeof(get_seed), response);
    CHECK(payload[0] == XCP_PACKET_IDENTIFIER_ERR && payload[1] == ERR_SEQUENCE);

    get_seed[1] = 2;
    request(get_seed, sizeof(get_seed), response);
    CHECK(payload[0] == XCP_PACKET_IDENTIFIER_ERR && payload[1] == ERR_OUT_OF_RANGE);

    seed_length = 16;
    get_seed[1] = 0;
    get_seed[2] = XCP_RESOURCE_DAQ;
    request(get_seed, sizeof(get_seed), response);
    CHECK(payload[0] == XCP_PACKET_IDENTIFIER_RES && payload[1] == 16);
    unsigned calls_before = unlock_calls;
    request(unlock, sizeof(unlock), response);
    CHECK(payload[0] == XCP_PACKET_IDENTIFIER_ERR && payload[1] == ERR_SEQUENCE);
    CHECK(unlock_calls == calls_before);

    seed[6]     = 0xFE;
    get_seed[1] = 1;
    get_seed[2] = 0;
    request(get_seed, sizeof(get_seed), response);
    CHECK(payload[0] == XCP_PACKET_IDENTIFIER_RES && payload[1] == 10 && payload[2] == 6);

    Xcp_Disconnect();
    CHECK(Xcp_GetConnectionState() == XCP_DISCONNECTED);
    request(connect, sizeof(connect), response);
    get_seed[1] = 1;
    get_seed[2] = 0;
    request(get_seed, sizeof(get_seed), response);
    CHECK(payload[0] == XCP_PACKET_IDENTIFIER_ERR && payload[1] == ERR_SEQUENCE);

    seed_available = false;
    get_seed[1]    = 0;
    get_seed[2]    = XCP_RESOURCE_DAQ;
    request(get_seed, sizeof(get_seed), response);
    CHECK(payload[0] == XCP_PACKET_IDENTIFIER_ERR);
    request(unlock, sizeof(unlock), response);
    CHECK(payload[0] == XCP_PACKET_IDENTIFIER_ERR && payload[1] == ERR_SEQUENCE);

    seed_available = true;
    seed_length    = 1;
    request(get_seed, sizeof(get_seed), response);
    CHECK(payload[0] == XCP_PACKET_IDENTIFIER_RES && payload[1] == 1);
    unlock[2] = 0;
    request(unlock, sizeof(unlock), response);
    CHECK(payload[0] == XCP_PACKET_IDENTIFIER_ERR && payload[1] == ERR_ACCESS_LOCKED);
    CHECK(Xcp_GetConnectionState() == XCP_DISCONNECTED);
    return 0;
}
