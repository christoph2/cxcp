/*
 * BlueParrot XCP
 *
 * (C) 2007-2026 by Christoph Schueler <github.com/Christoph2,
 *                                      cpu12.gems@googlemail.com>
 *
 * All Rights Reserved
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 * s. FLOSS-EXCEPTION.txt
 */

/*
 * File: xcp.h
 * Purpose:
 *   Central public header for BlueParrot XCP core and transport layers.
 *   This header collects protocol/transport version information, compile-time
 *   feature switches, transport selection, and a large set of constants and
 *   types used by the implementation and by applications.
 *
 */

#if !defined(__CXCP_H)
    #define __CXCP_H

    #define XCP_ON  (1)
    #define XCP_OFF (0)

    #include <assert.h>

    #include "xcp_config.h"

    #if !defined(XCP_ENABLE_GET_DAQ_LIST_MODE)
        #define XCP_ENABLE_GET_DAQ_LIST_MODE XCP_OFF
    #endif /* XCP_ENABLE_GET_DAQ_LIST_MODE */
    #if !defined(XCP_ENABLE_SET_DAQ_LIST_MODE)
        #define XCP_ENABLE_SET_DAQ_LIST_MODE XCP_OFF
    #endif /* XCP_ENABLE_SET_DAQ_LIST_MODE */

    #if !defined(XCP_TRANSPORT_LAYER)
        #error "XCP_TRANSPORT_LAYER must be defined."
    #endif

    /*!!! START-INCLUDE-SECTION !!!*/
    #include "xcp_log.h"
    #include "xcp_macros.h"
    #include "xcp_types.h"
    #include "xcp_util.h"
/*!!! END-INCLUDE-SECTION !!!*/

    #define XCP_PROTOCOL_VERSION_MAJOR (1)
    #define XCP_PROTOCOL_VERSION_MINOR (4)

    #define XCP_TRANSPORT_LAYER_VERSION_MAJOR (1)
    #define XCP_TRANSPORT_LAYER_VERSION_MINOR (4)

    #define XCP_ON_CAN      (1)
    #define XCP_ON_CANFD    (2)
    #define XCP_ON_FLEXRAY  (3)
    #define XCP_ON_USB      (4)
    #define XCP_ON_ETHERNET (5)
    #define XCP_ON_SXI      (6)

    #if !defined(XCP_MAX_CTO)
        #define XCP_MAX_CTO (8)
    #endif
    #if !defined(XCP_MAX_DTO)
        #define XCP_MAX_DTO (8)
    #endif
    #define XCP_ON_BTH (128) /* XCP on Bluetooth -- non-standard. */

    #if ((XCP_TRANSPORT_LAYER == XCP_ON_ETHERNET) || (XCP_TRANSPORT_LAYER == XCP_ON_BTH)) && !defined(XCP_BUILD_TESTS)
    // #if XCP_ENABLE_ADDRESS_MAPPER != XCP_ON
    //     #error Network transports require XCP_ENABLE_ADDRESS_MAPPER and a restrictive address-mapper hook.
    // #endif
    // #if XCP_ENABLE_CHECK_MEMORY_ACCESS != XCP_ON
    // #error Network transports require XCP_ENABLE_CHECK_MEMORY_ACCESS and a restrictive access-check hook.
    // #endif

    #endif

    #define XCP_DAQ_CONFIG_TYPE_STATIC  (0)
    #define XCP_DAQ_CONFIG_TYPE_DYNAMIC (1)
    #define XCP_DAQ_CONFIG_TYPE_NONE    (3)

    /*
     **  XCPonSXI Header Formats.
     */
    #define XCP_ON_SXI_HEADER_LEN_BYTE      (1)
    #define XCP_ON_SXI_HEADER_LEN_WORD      (2)
    #define XCP_ON_SXI_HEADER_LEN_CTR_BYTE  (3)
    #define XCP_ON_SXI_HEADER_LEN_CTR_WORD  (4)
    #define XCP_ON_SXI_HEADER_LEN_FILL_BYTE (5)
    #define XCP_ON_SXI_HEADER_LEN_FILL_WORD (6)

    /*
     ** XCPonSXI Checksum Variants.
     */
    #define XCP_ON_SXI_NO_CHECKSUM   (0)
    #define XCP_ON_SXI_CHECKSUM_BYTE (1)
    #define XCP_ON_SXI_CHECKSUM_WORD (2)

    /*
     ** XCPonSXI Framing.
     */
    #if !defined(XCP_ON_SXI_ESC_SYNC_CHAR)
        #define XCP_ON_SXI_ESC_SYNC_CHAR (0x01)
    #endif
    #if !defined(XCP_ON_SXI_ESC_ESC_CHAR)
        #define XCP_ON_SXI_ESC_ESC_CHAR (0x00)
    #endif

    /*
     ** XCP on Ethernet related.
     */
    #define XCP_ON_ETHERNET_DRIVER_ETHERNET (1)
    #define XCP_ON_ETHERNET_DRIVER_WIFI     (2)

    #if defined(XCP_ON_ETHERNET_ARDUINO_DRIVER) && defined(XCP_ON_ETHERNET_DRIVER)
        #if XCP_ON_ETHERNET_ARDUINO_DRIVER != XCP_ON_ETHERNET_DRIVER
            #error "Conflicting Ethernet driver configuration."
        #endif
    #elif defined(XCP_ON_ETHERNET_ARDUINO_DRIVER)
        #define XCP_ON_ETHERNET_DRIVER XCP_ON_ETHERNET_ARDUINO_DRIVER
    #elif !defined(XCP_ON_ETHERNET_DRIVER)
        #define XCP_ON_ETHERNET_DRIVER XCP_ON_ETHERNET_DRIVER_WIFI
    #endif

    #define XCP_ON_ETHERNET_USE_UDP (0)
    #define XCP_ON_ETHERNET_USE_TCP (1)

    #if !defined(XCP_ON_ETHERNET_PROTOCOL)
        #define XCP_ON_ETHERNET_PROTOCOL XCP_ON_ETHERNET_USE_UDP
    #endif /* * XCP_ON_ETHERNET_PROTOCOL */

    #if XCP_ENABLE_EXTERN_C_GUARDS == XCP_ON
        #if defined(__cplusplus)
extern "C" {

        #endif /* __cplusplus */
    #endif     /* XCP_EXTERN_C_GUARDS */

    #if XCP_ENABLE_DEBUG_OUTPUT == XCP_ON

        #if defined(PICO_RP2040)

    extern int cdc_debug_printf(const char *fmt, ...);
            #define CFG_TUSB_DEBUG_PRINTF cdc_debug_printf
            #include "tusb.h"
        #endif

    #endif

    /*
     ** Configuration checks.
     */

    /* Check for unsupported features. */
    #if XCP_ENABLE_STIM == XCP_ON
        #error STIM not supported yet.
    #endif /* XCP_ENABLE_STIM */

    #if XCP_DAQ_ENABLE_ALTERNATING == XCP_ON
        #error XCP_DAQ_ENABLE_ALTERNATING not supported yet.
    #endif /* XCP_DAQ_ENABLE_ALTERNATING */

    #if XCP_DAQ_ENABLE_PRIORITIZATION == XCP_ON
        #error DAQ priorization not supported yet.
    #endif /* XCP_DAQ_ENABLE_PRIORITIZATION */

    #if XCP_DAQ_ENABLE_BIT_OFFSET == XCP_ON
        #error DAQ doesnt support bit-offsets yet.
    #endif /* XCP_DAQ_ENABLE_BIT_OFFSET */

    #if XCP_DAQ_ENABLE_ADDR_EXT == XCP_ON
        #error "DAQ doesn't support address extension."
    #endif /* XCP_DAQ_ENABLE_ADDR_EXT */

    #if XCP_DAQ_ENABLE_MULTIPLE_DAQ_LISTS_PER_EVENT == XCP_ON
        #error Multiple DAQ lists per event are not supported yet.
    #endif /* XCP_DAQ_ENABLE_MULTIPLE_DAQ_LISTS_PER_EVENT */

    #if XCP_ENABLE_MASTER_BLOCKMODE == XCP_ON
        #if XCP_ENABLE_DOWNLOAD_NEXT == XCP_OFF
            #error Master block-mode requires optional command 'downloadNext'.
        #endif /* XCP_ENABLE_DOWNLOAD_NEXT */
    #endif     /* XCP_ENABLE_MASTER_BLOCKMODE */

    #if XCP_MAX_CTO > 0xff
        #error XCP_MAX_CTO must be <= 255
    #endif

    #if XCP_ENABLE_RESUME_MODE == XCP_ON
        #if XCP_ENABLE_SET_REQUEST == XCP_OFF
            #error XCP_ENABLE_RESUME_MODE requires XCP_ENABLE_SET_REQUEST (SET_REQUEST carries the storage requests).
        #endif /* XCP_ENABLE_SET_REQUEST */
        #if XCP_ENABLE_DAQ_COMMANDS == XCP_OFF
            #error XCP_ENABLE_RESUME_MODE requires XCP_ENABLE_DAQ_COMMANDS (RESUME stores DAQ configurations).
        #endif /* XCP_ENABLE_DAQ_COMMANDS */
        #if XCP_ENABLE_EVENT_PACKET_API == XCP_OFF
            #error XCP_ENABLE_RESUME_MODE requires XCP_ENABLE_EVENT_PACKET_API (EV_RESUME_MODE is mandatory).
        #endif /* XCP_ENABLE_EVENT_PACKET_API */
    #endif     /* XCP_ENABLE_RESUME_MODE */

    #ifdef XCP_TRANSPORT_LAYER_LENGTH_SIZE
        #undef XCP_TRANSPORT_LAYER_LENGTH_SIZE
    #endif /* XCP_TRANSPORT_LAYER_LENGTH_SIZE */

    #ifdef XCP_TRANSPORT_LAYER_COUNTER_SIZE
        #undef XCP_TRANSPORT_LAYER_COUNTER_SIZE
    #endif /* XCP_TRANSPORT_LAYER_COUNTER_SIZE */

    #ifdef XCP_TRANSPORT_LAYER_CHECKSUM_SIZE
        #undef XCP_TRANSPORT_LAYER_CHECKSUM_SIZE
    #endif /* XCP_TRANSPORT_LAYER_CHECKSUM_SIZE */

    #define XCP_DAQ_ENABLE_QUEUING (XCP_ON) /* Private setting for now. */

    #if XCP_TRANSPORT_LAYER == XCP_ON_CAN

        #if !defined(XCP_ON_SXI_BITRATE)
            #define XCP_ON_SXI_BITRATE (38400)
        #endif /* XCP_ON_SXI_BITRATE */

        #if !defined(XCP_ON_SXI_CONFIG)
            #define XCP_ON_SXI_CONFIG (SERIAL_8N1)
        #endif /* XCP_ON_SXI_CONFIG */

        #if (                                                                                                                      \
            (XCP_ENABLE_CAN_GET_SLAVE_ID == XCP_ON) || (XCP_ENABLE_CAN_GET_DAQ_ID == XCP_ON) ||                                    \
            (XCP_ENABLE_CAN_SET_DAQ_ID == XCP_ON)                                                                                  \
        )
            #define XCP_ENABLE_TRANSPORT_LAYER_CMD (XCP_ON)
        #endif

        #if (!defined(XCP_ENABLE_CAN_FD)) || (XCP_ENABLE_CAN_FD == XCP_OFF)
            #ifdef XCP_MAX_CTO
                #undef XCP_MAX_CTO
            #endif /* XCP_MAX_CTO */
            #define XCP_MAX_CTO (8)

            #ifdef XCP_MAX_DTO
                #undef XCP_MAX_DTO
            #endif /* XCP_MAX_DTO */
            #define XCP_MAX_DTO (8)
        #else
            #if (XCP_MAX_CTO < 8) || (XCP_MAX_CTO > 64)
                #error MaxCTO must be in range [8 .. 64]
            #endif

            #if (XCP_MAX_DTO < 8) || (XCP_MAX_DTO > 64)
                #error MaxDTO must be in range [8 .. 64]
            #endif

        #endif

    #endif /* XCP_TRANSPORT_LAYER == XCP_ON_CAN */
    #if XCP_TRANSPORT_LAYER == XCP_ON_SXI
        #if !defined(XCP_ON_SXI_HEADER_FORMAT)
            #error "XCP_ON_SXI_HEADER_FORMAT is not defined."
        #endif

        #if !defined(XCP_ENABLE_LOGGING)
            #define XCP_ENABLE_LOGGING (XCP_OFF)
        #endif /* XCP_ENABLE_LOGGING */

        #if (XCP_ON_SXI_HEADER_FORMAT == XCP_ON_SXI_HEADER_LEN_BYTE)
            #define XCP_TRANSPORT_LAYER_LENGTH_SIZE  (1)
            #define XCP_TRANSPORT_LAYER_COUNTER_SIZE (0)
        #elif (XCP_ON_SXI_HEADER_FORMAT == XCP_ON_SXI_HEADER_LEN_CTR_BYTE)
            #define XCP_TRANSPORT_LAYER_LENGTH_SIZE  (1)
            #define XCP_TRANSPORT_LAYER_COUNTER_SIZE (1)
        #elif (XCP_ON_SXI_HEADER_FORMAT == XCP_ON_SXI_HEADER_LEN_FILL_BYTE)
            #define XCP_TRANSPORT_LAYER_LENGTH_SIZE  (1)
            #define XCP_TRANSPORT_LAYER_COUNTER_SIZE (0)
        #elif (XCP_ON_SXI_HEADER_FORMAT == XCP_ON_SXI_HEADER_LEN_WORD)
            #define XCP_TRANSPORT_LAYER_LENGTH_SIZE  (2)
            #define XCP_TRANSPORT_LAYER_COUNTER_SIZE (0)
        #elif (XCP_ON_SXI_HEADER_FORMAT == XCP_ON_SXI_HEADER_LEN_CTR_WORD)
            #define XCP_TRANSPORT_LAYER_LENGTH_SIZE  (2)
            #define XCP_TRANSPORT_LAYER_COUNTER_SIZE (2)
        #elif (XCP_ON_SXI_HEADER_FORMAT == XCP_ON_SXI_HEADER_LEN_FILL_WORD)
            #define XCP_TRANSPORT_LAYER_LENGTH_SIZE  (2)
            #define XCP_TRANSPORT_LAYER_COUNTER_SIZE (0)
        #else
            #error "Unknown XCP_ON_SXI_HEADER_FORMAT."
        #endif
    #endif /* XCP_TRANSPORT_LAYER == XCP_ON_SXI */

    #if XCP_TRANSPORT_LAYER == XCP_ON_SXI
    /* Already derived per header format above. */
    #elif (XCP_TRANSPORT_LAYER == XCP_ON_ETHERNET) || (XCP_TRANSPORT_LAYER == XCP_ON_BTH)
        #define XCP_TRANSPORT_LAYER_LENGTH_SIZE  (2)
        #define XCP_TRANSPORT_LAYER_COUNTER_SIZE (2)
    #else
    /* For remaining transports (e.g., CAN), length/counter are not used. */
        #define XCP_TRANSPORT_LAYER_LENGTH_SIZE  (0)
        #define XCP_TRANSPORT_LAYER_COUNTER_SIZE (0)
    #endif

    /* Derive transport-layer checksum size centrally: depends on transport.
           For SXI, bind to XCP_ON_SXI_TAIL_CHECKSUM. Others default to 0. */
    #ifdef XCP_TRANSPORT_LAYER_CHECKSUM_SIZE
        #undef XCP_TRANSPORT_LAYER_CHECKSUM_SIZE
    #endif /* XCP_TRANSPORT_LAYER_CHECKSUM_SIZE */

    #if XCP_TRANSPORT_LAYER == XCP_ON_SXI
        #if (XCP_ON_SXI_TAIL_CHECKSUM == XCP_ON_SXI_NO_CHECKSUM)
            #define XCP_TRANSPORT_LAYER_CHECKSUM_SIZE (0)
        #elif (XCP_ON_SXI_TAIL_CHECKSUM == XCP_ON_SXI_CHECKSUM_BYTE)
            #define XCP_TRANSPORT_LAYER_CHECKSUM_SIZE (1)
        #elif (XCP_ON_SXI_TAIL_CHECKSUM == XCP_ON_SXI_CHECKSUM_WORD)
            #define XCP_TRANSPORT_LAYER_CHECKSUM_SIZE (2)
        #else
            #error "Unknown XCP_ON_SXI_TAIL_CHECKSUM value."
        #endif

        #if !defined(XCP_ON_SXI_CUSTOM_INTERFACE)
            #define XCP_ON_SXI_CUSTOM_INTERFACE (XCP_OFF)
        #endif

        #if !defined(XCP_ON_SXI_PORT_NAME)
            #define XCP_ON_SXI_PORT_NAME Serial
        #endif
    #elif (XCP_TRANSPORT_LAYER == XCP_ON_ETHERNET) || (XCP_TRANSPORT_LAYER == XCP_ON_BTH)
        #define XCP_TRANSPORT_LAYER_CHECKSUM_SIZE (0)
    #else
    /* For remaining transports (e.g., CAN), checksum size is not used */
        #define XCP_TRANSPORT_LAYER_CHECKSUM_SIZE (0)
    #endif

    #if (XCP_ENABLE_GET_SEED == XCP_ON) && (XCP_ENABLE_UNLOCK == XCP_ON)
        #define XCP_ENABLE_RESOURCE_PROTECTION (XCP_ON)
    #elif (XCP_ENABLE_GET_SEED == XCP_OFF) && (XCP_ENABLE_UNLOCK == XCP_OFF)
        #define XCP_ENABLE_RESOURCE_PROTECTION (XCP_OFF)
    #elif (XCP_ENABLE_GET_SEED == XCP_ON) && (XCP_ENABLE_UNLOCK == XCP_OFF)
        #error GET_SEED requires UNLOCK
    #elif (XCP_ENABLE_GET_SEED == XCP_OFF) && (XCP_ENABLE_UNLOCK == XCP_ON)
        #error UNLOCK requires GET_SEED
    #endif

    #if XCP_DAQ_CONFIG_TYPE == XCP_DAQ_CONFIG_TYPE_NONE
        #define XCP_DAQ_ENABLE_DYNAMIC_LISTS XCP_OFF
        #define XCP_DAQ_ENABLE_STATIC_LISTS  XCP_OFF
    #elif XCP_DAQ_CONFIG_TYPE == XCP_DAQ_CONFIG_TYPE_DYNAMIC
        #define XCP_DAQ_ENABLE_DYNAMIC_LISTS XCP_ON
        #define XCP_DAQ_ENABLE_STATIC_LISTS  XCP_OFF
    #elif XCP_DAQ_CONFIG_TYPE == XCP_DAQ_CONFIG_TYPE_STATIC
        #define XCP_DAQ_ENABLE_DYNAMIC_LISTS XCP_OFF
        #define XCP_DAQ_ENABLE_STATIC_LISTS  XCP_ON
    #endif /* XCP_DAQ_CONFIG_TYPE */

    #if (XCP_ENABLE_RESUME_MODE == XCP_ON) &&                                                                                      \
        ((XCP_DAQ_ENABLE_DYNAMIC_LISTS != XCP_ON) || (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON))
        #error RESUME mode currently requires dynamic DAQ without predefined lists.
    #endif

    #if XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON
        #define XCP_MIN_DAQ XcpDaq_PredefinedListCount
    #else
        #define XCP_MIN_DAQ ((XcpDaq_ListIntegerType)0)
    #endif /* XCP_DAQ_ENABLE_PREDEFINED_LISTS */

    #if (XCP_ENABLE_DAQ_COMMANDS == XCP_ON) && (XCP_DAQ_CONFIG_TYPE == XCP_DAQ_CONFIG_TYPE_NONE) &&                                \
        (XCP_DAQ_ENABLE_PREDEFINED_LISTS == STD_OFF)
        #error Neither predefined nor configurable lists are enabled.
    #endif

    #if (XCP_ENABLE_DAQ_COMMANDS == XCP_ON) && (XCP_DAQ_MAX_EVENT_CHANNEL < 1)
        #error XCP_DAQ_MAX_EVENT_CHANNEL must be at least 1
    #endif /* XCP_DAQ_MAX_EVENT_CHANNEL */

    #if (XCP_ENABLE_DAQ_COMMANDS == XCP_ON) && (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_OFF)
        #if XCP_ENABLE_FREE_DAQ == XCP_ON
            #undef XCP_ENABLE_FREE_DAQ
            #define XCP_ENABLE_FREE_DAQ XCP_OFF
        #endif /* XCP_ENABLE_FREE_DAQ */

        #if XCP_ENABLE_ALLOC_DAQ == XCP_ON
            #undef XCP_ENABLE_ALLOC_DAQ
            #define XCP_ENABLE_ALLOC_DAQ XCP_OFF
        #endif /* XCP_ENABLE_ALLOC_DAQ */

        #if XCP_ENABLE_ALLOC_ODT == XCP_ON
            #undef XCP_ENABLE_ALLOC_ODT
            #define XCP_ENABLE_ALLOC_ODT XCP_OFF
        #endif /* XCP_ENABLE_ALLOC_ODT */

        #if XCP_ENABLE_ALLOC_ODT_ENTRY == XCP_ON
            #undef XCP_ENABLE_ALLOC_ODT_ENTRY
            #define XCP_ENABLE_ALLOC_ODT_ENTRY XCP_OFF
        #endif /* XCP_ENABLE_ALLOC_ODT_ENTRY */
    #endif

    #if (XCP_ENABLE_WRITE_DAQ_MULTIPLE == XCP_ON) && (XCP_MAX_CTO < 10)
        #error XCP_ENABLE_WRITE_DAQ_MULTIPLE requires XCP_MAX_CTO of at least 10
    #endif

    #define XCP_DAQ_ODT_ENTRY_OFFSET   ((1)) /* Currently fixed (only abs. ODT numbers supported). */
    #define XCP_DAQ_MAX_ODT_ENTRY_SIZE (XCP_MAX_DTO - XCP_DAQ_ODT_ENTRY_OFFSET) /* Max. payload. */

    #if XCP_TRANSPORT_LAYER == XCP_ON_CAN
    #else
        #if XCP_ON_CAN_MAX_DLC_REQUIRED == XCP_ON
            #error XCP_ON_CAN_MAX_DLC_REQUIRED only applies to XCP_ON_CAN
        #endif /* XCP_ON_CAN_MAX_DLC_REQUIRED */
    #endif     /* XCP_TRANSPORT_LAYER == XCP_ON_CAN */

    #if (XCP_TRANSPORT_LAYER_COUNTER_SIZE != 0) && (XCP_TRANSPORT_LAYER_COUNTER_SIZE != 1) &&                                      \
        (XCP_TRANSPORT_LAYER_COUNTER_SIZE != 2)
        #error XCP_TRANSPORT_LAYER_COUNTER_SIZE must be 0, 1, or 2
    #endif

    #if (XCP_TRANSPORT_LAYER_LENGTH_SIZE != 0) && (XCP_TRANSPORT_LAYER_LENGTH_SIZE != 1) && (XCP_TRANSPORT_LAYER_LENGTH_SIZE != 2)
        #error XCP_TRANSPORT_LAYER_LENGTH_SIZE  must be 0, 1, or 2
    #endif

    #define XCP_TRANSPORT_LAYER_BUFFER_OFFSET   (XCP_TRANSPORT_LAYER_COUNTER_SIZE + XCP_TRANSPORT_LAYER_LENGTH_SIZE)
    #define XCP_TRANSPORT_LAYER_CTO_BUFFER_SIZE (XCP_MAX_CTO + XCP_TRANSPORT_LAYER_BUFFER_OFFSET)
    #define XCP_TRANSPORT_LAYER_DTO_BUFFER_SIZE (XCP_MAX_DTO + XCP_TRANSPORT_LAYER_BUFFER_OFFSET)

    #if !defined(XCP_DAQ_ENABLE_WRITE_THROUGH)
        #define XCP_DAQ_ENABLE_WRITE_THROUGH XCP_OFF
    #endif

    #if !defined(XCP_DAQ_ENABLE_RESET_DYN_DAQ_CONFIG_ON_SEQUENCE_ERROR)
        #define XCP_DAQ_ENABLE_RESET_DYN_DAQ_CONFIG_ON_SEQUENCE_ERROR XCP_OFF
    #endif

    #if XCP_DAQ_MAX_DYNAMIC_ENTITIES < 256
        #define XCP_DAQ_ENTITY_TYPE uint8_t
    #elif XCP_DAQ_MAX_DYNAMIC_ENTITIES < 65536
        #define XCP_DAQ_ENTITY_TYPE uint16_t
    #else
        #define XCP_DAQ_ENTITY_TYPE uint32_t
    #endif

    #define XCP_DAQ_LISTS_STOP_ALL       UINT8(0x00)
    #define XCP_DAQ_LISTS_START_SELECTED UINT8(0x01)
    #define XCP_DAQ_LISTS_STOP_SELECTED  UINT8(0x02)

    #define XCP_SET_ID(name) { UINT16(sizeof((name)) - UINT16(1)), (uint8_t const *)(name) }

    #if !defined(XCP_MAX_BS)
        #define XCP_MAX_BS (0)
    #endif /* XCP_MAX_BS */

    #if !defined(XCP_MIN_ST)
        #define XCP_MIN_ST (0)
    #endif /* XCP_MIN_ST */

    #if !defined(XCP_MAX_BS_PGM)
        #define XCP_MAX_BS_PGM (0)
    #endif /* XCP_MAX_BS_PGM */

    #if !defined(XCP_MIN_ST_PGM)
        #define XCP_MIN_ST_PGM (0)
    #endif /* XCP_MIN_ST_PGM */

    #define XCP_DOWNLOAD_PAYLOAD_LENGTH ((XCP_MAX_CTO) - 2)

    /*
     * Packet Identifiers.
     */
    #define XCP_PACKET_IDENTIFIER_RES  UINT8(0xFF)
    #define XCP_PACKET_IDENTIFIER_ERR  UINT8(0xFE)
    #define XCP_PACKET_IDENTIFIER_EV   UINT8(0xFD)
    #define XCP_PACKET_IDENTIFIER_SERV UINT8(0xFC)

    /*
     *  Available Resources.
     */
    #define XCP_RESOURCE_PGM     UINT8(16)
    #define XCP_RESOURCE_STIM    UINT8(8)
    #define XCP_RESOURCE_DAQ     UINT8(4)
    #define XCP_RESOURCE_CAL_PAG UINT8(1)

    /*
     * Comm Mode Basic.
     */
    #define XCP_BYTE_ORDER_INTEL    (0)
    #define XCP_BYTE_ORDER_MOTOROLA (1)

    #define XCP_SLAVE_BLOCK_MODE UINT8(0x40)

    #define XCP_ADDRESS_GRANULARITY_0 UINT8(2)
    #define XCP_ADDRESS_GRANULARITY_1 UINT8(4)

    #define XCP_ADDRESS_GRANULARITY_BYTE  UINT8(0)
    #define XCP_ADDRESS_GRANULARITY_WORD  (XCP_ADDRESS_GRANULARITY_0)
    #define XCP_ADDRESS_GRANULARITY_DWORD (XCP_ADDRESS_GRANULARITY_1)

    #define XCP_OPTIONAL_COMM_MODE UINT8(0x80)

    #define XCP_MASTER_BLOCK_MODE UINT8(1)
    #define XCP_INTERLEAVED_MODE  UINT8(2)

    /*
     * GetID Mode.
     */
    #define XCP_COMPRESSED_ENCRYPTED UINT8(2)
    #define XCP_TRANSFER_MODE        UINT8(1)

    /*
     * Current Session Status.
     */
    #define RESUME        UINT8(0x80)
    #define DAQ_RUNNING   UINT8(0x40)
    #define CLEAR_DAQ_REQ UINT8(0x08)
    #define STORE_DAQ_REQ UINT8(0x04)
    #define STORE_CAL_REQ UINT8(0x01)

    /*
     * SetRequest Mode.
     */
    #define XCP_CLEAR_DAQ_REQ           UINT8(8)
    #define XCP_STORE_DAQ_REQ_RESUME    UINT8(4)
    #define XCP_STORE_DAQ_REQ_NO_RESUME UINT8(2)
    #define XCP_STORE_CAL_REQ           UINT8(1)

    /*
     * SetCalPage Mode.
     */
    #define XCP_SET_CAL_PAGE_ALL UINT8(0x80)
    #define XCP_SET_CAL_PAGE_XCP UINT8(0x02)
    #define XCP_SET_CAL_PAGE_ECU UINT8(0x01)

    /* DAQ List Modes. */
    #define XCP_DAQ_LIST_MODE_ALTERNATING UINT8(0x01)
    #define XCP_DAQ_LIST_MODE_DIRECTION   UINT8(0x02)
    /* Internal-only RESUME flag of a DAQ list. It is never taken from the
     * SET_DAQ_LIST_MODE command; the slave sets it when processing
     * SET_REQUEST(STORE_DAQ_REQ_RESUME) for the selected lists. */
    #define XCP_DAQ_LIST_MODE_RESUME_INTERNAL UINT8(0x04)
    #define XCP_DAQ_LIST_MODE_TIMESTAMP       UINT8(0x10)
    #define XCP_DAQ_LIST_MODE_PID_OFF         UINT8(0x20)
    #define XCP_DAQ_LIST_MODE_SELECTED        UINT8(0x40)
    #define XCP_DAQ_LIST_MODE_STARTED         UINT8(0x80)

    /* DAQ Properties */
    #define XCP_DAQ_PROP_OVERLOAD_EVENT        UINT8(0x80)
    #define XCP_DAQ_PROP_OVERLOAD_MSB          UINT8(0x40)
    #define XCP_DAQ_PROP_PACKED_MODE_SUPPORTED UINT8(0x40) /* XCP 1.4: Packed Mode Supported (Bit 6) */
    #define XCP_DAQ_PROP_PID_OFF_SUPPORTED     UINT8(0x20)
    #define XCP_DAQ_PROP_TIMESTAMP_SUPPORTED   UINT8(0x10)
    #define XCP_DAQ_PROP_BIT_STIM_SUPPORTED    UINT8(0x08)
    #define XCP_DAQ_PROP_RESUME_SUPPORTED      UINT8(0x04)
    #define XCP_DAQ_PROP_PRESCALER_SUPPORTED   UINT8(0x02)
    #define XCP_DAQ_PROP_DAQ_CONFIG_TYPE       UINT8(0x01)

    /* DAQ Key Byte */
    #define XCP_DAQ_KEY_IDENTIFICATION_FIELD_TYPE_1 UINT8(0x80)
    #define XCP_DAQ_KEY_IDENTIFICATION_FIELD_TYPE_0 UINT8(0x40)
    #define XCP_DAQ_KEY_ADDRESS_EXTENSION_DAQ       UINT8(0x20)
    #define XCP_DAQ_KEY_ADDRESS_EXTENSION_ODT       UINT8(0x10)
    #define XCP_DAQ_KEY_OPTIMISATION_TYPE_3         UINT8(0x08)
    #define XCP_DAQ_KEY_OPTIMISATION_TYPE_2         UINT8(0x04)
    #define XCP_DAQ_KEY_OPTIMISATION_TYPE_1         UINT8(0x02)
    #define XCP_DAQ_KEY_OPTIMISATION_TYPE_0         UINT8(0x01)

    /* DAQ Event Channel Properties */
    #define XCP_DAQ_EVENT_CHANNEL_TYPE_DAQ  UINT8(0x04)
    #define XCP_DAQ_EVENT_CHANNEL_TYPE_STIM UINT8(0x08)
    #define XCP_DAQ_EVENT_CHANNEL_PACKED    UINT8(0x10)

    /* DAQ Consistency */
    #define XCP_DAQ_CONSISTENCY_DAQ_LIST      UINT8(0x40)
    #define XCP_DAQ_CONSISTENCY_EVENT_CHANNEL UINT8(0x80)

    /* DAQ Time Units */
    #define XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_1NS   UINT8(0)
    #define XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_10NS  UINT8(1)
    #define XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_100NS UINT8(2)
    #define XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_1US   UINT8(3)
    #define XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_10US  UINT8(4)
    #define XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_100US UINT8(5)
    #define XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_1MS   UINT8(6)
    #define XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_10MS  UINT8(7)
    #define XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_100MS UINT8(8)
    #define XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_1S    UINT8(9)
    #define XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_1PS   UINT8(10)
    #define XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_10PS  UINT8(11)
    #define XCP_DAQ_EVENT_CHANNEL_TIME_UNIT_100PS UINT8(12)

    /* DAQ list properties */
    #define DAQ_LIST_PROPERTY_PACKED      UINT8(0x10) /* XCP 1.4: Packed Mode supported (Bit 4) */
    #define DAQ_LIST_PROPERTY_STIM        UINT8(8)
    #define DAQ_LIST_PROPERTY_DAQ         UINT8(4)
    #define DAQ_LIST_PROPERTY_EVENT_FIXED UINT8(2)
    #define DAQ_LIST_PROPERTY_PREDEFINED  UINT8(1)

    /*
     * DAQ List Mode
     */
    #define DAQ_CURRENT_LIST_MODE_RESUME    UINT8(0x80)
    #define DAQ_CURRENT_LIST_MODE_RUNNING   UINT8(0x40)
    #define DAQ_CURRENT_LIST_MODE_PID_OFF   UINT8(0x20)
    #define DAQ_CURRENT_LIST_MODE_TIMESTAMP UINT8(0x10)
    #define DAQ_CURRENT_LIST_MODE_DIRECTION UINT8(0x02)
    #define DAQ_CURRENT_LIST_MODE_SELECTED  UINT8(0x01)

    /*
     * XCP Event Codes
     */
    #define EV_RESUME_MODE        UINT8(0x00)
    #define EV_CLEAR_DAQ          UINT8(0x01)
    #define EV_STORE_DAQ          UINT8(0x02)
    #define EV_STORE_CAL          UINT8(0x03)
    #define EV_CMD_PENDING        UINT8(0x05)
    #define EV_DAQ_OVERLOAD       UINT8(0x06)
    #define EV_SESSION_TERMINATED UINT8(0x07)
    #define EV_TIME_SYNC          UINT8(0x08)
    #define EV_STIM_TIMEOUT       UINT8(0x09)
    #define EV_SLEEP              UINT8(0x0A)
    #define EV_WAKE_UP            UINT8(0x0B)
    #define EV_USER               UINT8(0xFE)
    #define EV_TRANSPORT          UINT8(0xFF)

    /* Function-like Macros for Events. */
    #define XcpEvent_ResumeMode()         Xcp_SendEventPacket(EV_RESUME_MODE, XCP_NULL, UINT8(0))
    #define XcpEvent_ClearDaq()           Xcp_SendEventPacket(EV_CLEAR_DAQ, XCP_NULL, UINT8(0))
    #define XcpEvent_StoreDaq()           Xcp_SendEventPacket(EV_STORE_DAQ, XCP_NULL, UINT8(0))
    #define XcpEvent_StoreCal()           Xcp_SendEventPacket(EV_STORE_CAL, XCP_NULL, UINT8(0))
    #define XcpEvent_CmdPending()         Xcp_SendEventPacket(EV_CMD_PENDING, XCP_NULL, UINT8(0))
    #define XcpEvent_DaqOverload()        Xcp_SendEventPacket(EV_DAQ_OVERLOAD, XCP_NULL, UINT8(0))
    #define XcpEvent_SessionTerminated()  Xcp_SendEventPacket(EV_SESSION_TERMINATED, XCP_NULL, UINT8(0))
    #define XcpEvent_TimeSync()           Xcp_SendEventPacket(EV_TIME_SYNC, XCP_NULL, UINT8(0))
    #define XcpEvent_StimTimeout()        Xcp_SendEventPacket(EV_STIM_TIMEOUT, XCP_NULL, UINT8(0))
    #define XcpEvent_Sleep()              Xcp_SendEventPacket(EV_SLEEP, XCP_NULL, UINT8(0))
    #define XcpEvent_WakeUp()             Xcp_SendEventPacket(EV_WAKE_UP, XCP_NULL, UINT8(0))
    #define XcpEvent_User(data, len)      Xcp_SendEventPacket(EV_USER, (data), (len))
    #define XcpEvent_Transport(data, len) Xcp_SendEventPacket(EV_TRANSPORT, (data), (len))

    /*
     * XCP Service Request Codes
     */
    #define SERV_RESET UINT8(0x00)
    #define SERV_TEXT  UINT8(0x01)

    /* Function-like Macros for Service Requests. */
    #define XcpService_Reset()            Xcp_SendServiceRequestPacket(SERV_RESET, XCP_NULL, UINT8(0))
    #define XcpService_Text(txt, txt_len) Xcp_SendServiceRequestPacket(SERV_TEXT, (txt), (txt_len))

    #define XCP_DAQ_PREDEFINDED_LIST_COUNT (sizeof(XcpDaq_PredefinedLists) / sizeof(XcpDaq_PredefinedLists[0]))

    /* DAQ Implementation Macros */
    // #define XCP_DAQ_DEFINE_ODT_ENTRY(meas) { { /*(uint32_t)*/ &(meas) }, sizeof((meas)) }
    #define XCP_DAQ_PREDEFINED_LISTS_BEGIN const XcpDaq_ListConfigurationType XcpDaq_PredefinedLists[] = {
    #define XCP_DAQ_PREDEFINED_LISTS_END                                                                                           \
        }                                                                                                                          \
        ;                                                                                                                          \
        XcpDaq_ListStateType         XcpDaq_PredefinedListsState[XCP_DAQ_PREDEFINDED_LIST_COUNT];                                  \
        const XcpDaq_ListIntegerType XcpDaq_PredefinedListCount = XCP_DAQ_PREDEFINDED_LIST_COUNT;

    #define XCP_DAQ_PREDEFINED_ODTS_BEGIN const XcpDaq_ODTType XcpDaq_PredefinedOdts[] = {
    #define XCP_DAQ_PREDEFINED_ODTS_END                                                                                            \
        }                                                                                                                          \
        ;

    #define XCP_DAQ_PREDEFINED_ODT_ENTRIES_BEGIN const XcpDaq_ODTEntryType XcpDaq_PredefinedOdtEntries[] = {
    #define XCP_DAQ_PREDEFINED_ODT_ENTRIES_END                                                                                     \
        }                                                                                                                          \
        ;

    #define XCP_DAQ_PREDEFINED_MEASUREMENT_VARIABLES_BEGIN XcpDaq_ODTEntryType XcpDaq_PredefinedMeasurementVariables[] = {
    #define XCP_DAQ_PREDEFINED_MEASUREMENT_VARIABLES_END                                                                           \
        }                                                                                                                          \
        ;

    #define XCP_DAQ_DEFINE_ODT_VARIABLE_IDX(idx) { { (idx) }, 0 }

    #define XCP_DAQ_DEFINE_MEASUREMENT_VARIABLE(meas) { { (Xcp_PointerSizeType)(Xcp_PointerSizeType *)&(meas) }, sizeof((meas)) }

    /* DAQ Event Implementation Macros */
    #define XCP_DAQ_BEGIN_EVENTS const XcpDaq_EventType XcpDaq_Events[XCP_DAQ_MAX_EVENT_CHANNEL] = {
    #define XCP_DAQ_END_EVENTS                                                                                                     \
        }                                                                                                                          \
        ;
    #define XCP_DAQ_DEFINE_EVENT(name, props, timebase, cycle)                                                                     \
        {                                                                                                                          \
            (uint8_t const *)(name), sizeof((name)) - 1, (props), (timebase), (cycle),                                             \
        }

    #if (XCP_ENABLE_CAN_SET_DAQ_ID == XCP_ON)
        #define XCP_DAQ_BEGIN_ID_LIST uint32_t Xcp_DaqIDs[] = {
    #else
        #define XCP_DAQ_BEGIN_ID_LIST const uint32_t Xcp_DaqIDs[] = {
    #endif
    #define XCP_DAQ_END_ID_LIST                                                                                                    \
        }                                                                                                                          \
        ;                                                                                                                          \
        const uint16_t Xcp_DaqIDCount = XCP_ARRAY_SIZE(Xcp_DaqIDs);

    /*
     * PAG Processor Properties.
     */
    #define XCP_PAG_PROCESSOR_FREEZE_SUPPORTED UINT8(1)

    /*
     * Page Properties.
     */
    #define XCP_WRITE_ACCESS_WITH_ECU    UINT8(32)
    #define XCP_WRITE_ACCESS_WITHOUT_ECU UINT8(16)
    #define XCP_READ_ACCESS_WITH_ECU     UINT8(8)
    #define XCP_READ_ACCESS_WITHOUT_ECU  UINT8(4)
    #define ECU_ACCESS_WITH_XCP          UINT8(2)
    #define ECU_ACCESS_WITHOUT_XCP       UINT8(1)

    /*
     **  PGM Capabilities.
     */
    #define XCP_PGM_NON_SEQ_PGM_REQUIRED  UINT8(0x80)
    #define XCP_PGM_NON_SEQ_PGM_SUPPORTED UINT8(0x40)
    #define XCP_PGM_ENCRYPTION_REQUIRED   UINT8(0x20)
    #define XCP_PGM_ENCRYPTION_SUPPORTED  UINT8(0x10)
    #define XCP_PGM_COMPRESSION_REQUIRED  UINT8(8)
    #define XCP_PGM_COMPRESSION_SUPPORTED UINT8(4)
    #define XCP_PGM_FUNCTIONAL_MODE       UINT8(2)
    #define XCP_PGM_ABSOLUTE_MODE         UINT8(1)

    /*
     **  XCPonCAN specific function-like macros.
     */
    #define XCP_ON_CAN_IS_EXTENDED_IDENTIFIER(i) (((i) & XCP_ON_CAN_EXT_IDENTIFIER) == XCP_ON_CAN_EXT_IDENTIFIER)
    #define XCP_ON_CAN_STRIP_IDENTIFIER(i)       ((i) & (~XCP_ON_CAN_EXT_IDENTIFIER))

    /*
     ** Synchronization macros.
     */
    #define XCP_HW_LOCK_XCP UINT8(0)
    #define XCP_HW_LOCK_TL  UINT8(1)
    #define XCP_HW_LOCK_DAQ UINT8(2)
    #define XCP_HW_LOCK_HW  UINT8(3)

    #define XCP_HW_LOCK_COUNT UINT8(4)

    #define XCP_ENTER_CRITICAL()     XcpHw_AcquireLock(XCP_HW_LOCK_XCP)
    #define XCP_LEAVE_CRITICAL()     XcpHw_ReleaseLock(XCP_HW_LOCK_XCP)
    #define XCP_HW_ENTER_CRITICAL()  XcpHw_AcquireLock(XCP_HW_LOCK_HW)
    #define XCP_HW_LEAVE_CRITICAL()  XcpHw_ReleaseLock(XCP_HW_LOCK_HW)
    #define XCP_TL_ENTER_CRITICAL()  XcpHw_AcquireLock(XCP_HW_LOCK_TL)
    #define XCP_TL_LEAVE_CRITICAL()  XcpHw_ReleaseLock(XCP_HW_LOCK_TL)
    #define XCP_DAQ_ENTER_CRITICAL() XcpHw_AcquireLock(XCP_HW_LOCK_DAQ)
    #define XCP_DAQ_LEAVE_CRITICAL() XcpHw_ReleaseLock(XCP_HW_LOCK_DAQ)
    #define XCP_STIM_ENTER_CRITICAL()
    #define XCP_STIM_LEAVE_CRITICAL()
    #define XCP_PGM_ENTER_CRITICAL()
    #define XCP_PGM_LEAVE_CRITICAL()
    #define XCP_CAL_ENTER_CRITICAL()
    #define XCP_CAL_LEAVE_CRITICAL()
    #define XCP_PAG_ENTER_CRITICAL()
    #define XCP_PAG_LEAVE_CRITICAL()

    /*
     * Interface defaults.
     */
    #define XCP_ETH_DEFAULT_PORT      (5555)
    #define XCP_SOCKET_CAN_DEFAULT_IF ("vcan0")
    #define XCP_BTH_DEFAULT_NAME      ("BlueParrot XCP")
    #define XCP_BTH_BLE_SERVICE_UUID  ("6E400001-B5A3-F393-E0A9-E50E24DCCA9E")
    #define XCP_BTH_BLE_RX_UUID       ("6E400002-B5A3-F393-E0A9-E50E24DCCA9E")
    #define XCP_BTH_BLE_TX_UUID       ("6E400003-B5A3-F393-E0A9-E50E24DCCA9E")

    #define XCP_ON_BTH_DRIVER_AUTO        (0)
    #define XCP_ON_BTH_DRIVER_ESP32_SPP   (1)
    #define XCP_ON_BTH_DRIVER_ARDUINO_BLE (2)

    #define XCP_ETH_HEADER_SIZE (4)

    #if !defined(XCP_ON_BTH_ARDUINO_DRIVER)
        #define XCP_ON_BTH_ARDUINO_DRIVER XCP_ON_BTH_DRIVER_AUTO
    #endif

    #if !defined(XCP_ON_BTH_DEVICE_NAME)
        #define XCP_ON_BTH_DEVICE_NAME XCP_BTH_DEFAULT_NAME
    #endif

    #if !defined(XCP_ON_BTH_PIN)
        #define XCP_ON_BTH_PIN ("")
    #endif

    #if !defined(XCP_ON_BTH_BLE_SERVICE_UUID)
        #define XCP_ON_BTH_BLE_SERVICE_UUID XCP_BTH_BLE_SERVICE_UUID
    #endif

    #if !defined(XCP_ON_BTH_BLE_RX_UUID)
        #define XCP_ON_BTH_BLE_RX_UUID XCP_BTH_BLE_RX_UUID
    #endif

    #if !defined(XCP_ON_BTH_BLE_TX_UUID)
        #define XCP_ON_BTH_BLE_TX_UUID XCP_BTH_BLE_TX_UUID
    #endif

    /*
     * CAN Interfaces.
     */
    #define XCP_CAN_IF_MKR_ZERO_CAN_SHIELDXCP_CAN_IF_SEED_STUDIO_CAN_SHIELD (0x01)
    #define XCP_CAN_IF_SEED_STUDIO_CAN_FD_SHIELD                            (0x02)
    #define XCP_CAN_IF_MKR_ZERO_CAN_SHIELD                                  (0x03)
    #define XCP_CAN_IF_SPARKFUN_CAN_SHIELD                                  (0x04)

    // Set defaults for MCP25XX CAN controllers.
    #if !defined(XCP_CAN_IF_MCP25XX_PIN_CS)
        #define XCP_CAN_IF_MCP25XX_PIN_CS UINT8(9)
    #endif

    #if !defined(XCP_CAN_IF_MCP25XX_PIN_INT)
        #define XCP_CAN_IF_MCP25XX_PIN_INT UINT8(2)
    #endif

    /*
     ** Bounds-checking macros.
     */

    /**! Comparisions   */
    #define XCP_ASSERT_EQ(lhs, rhs) assert((lhs) == (rhs))
    #define XCP_ASSERT_NE(lhs, rhs) assert((lhs) != (rhs))
    #define XCP_ASSERT_LE(lhs, rhs) assert((lhs) <= (rhs))
    #define XCP_ASSERT_LT(lhs, rhs) assert((lhs) < (rhs))
    #define XCP_ASSERT_BE(lhs, rhs) assert((lhs) >= (rhs))
    #define XCP_ASSERT_BG(lhs, rhs) assert((lhs) > (rhs))

    /**! Check if address `a` is in range [`b` .. `b` + `l`] */
    #define XCP_CHECK_ADDRESS_IN_RANGE(b, l, a) assert((((a) >= (b))) && ((a) < ((b) + (l))))

    /**! Check if address range [`a` -- `a` + `l1`] is contained in range [`b` ..
     * `b` + `l0`] */
    #define XCP_BOUNDS_CHECK(b, l0, a, l1) assert((((a) >= (b))) && ((a) < ((b) + (l0))) && (((a) + (l1)) <= ((b) + (l0))))

    /*
     ** Global Types.
     */

    #if XCP_ENABLE_DAQ_COMMANDS == XCP_ON
    typedef XCP_DAQ_ENTITY_TYPE XcpDaq_ListIntegerType;
    typedef XCP_DAQ_ENTITY_TYPE XcpDaq_ODTIntegerType;
    typedef XCP_DAQ_ENTITY_TYPE XcpDaq_ODTEntryIntegerType;
    #endif /* XCP_ENABLE_DAQ_COMMANDS */

    typedef enum tagXcp_CommandType {
        /*
         ** STD
         */
        /*
         ** Mandatory Commands.
         */
        XCP_CONNECT    = UINT8(0xFF),
        XCP_DISCONNECT = UINT8(0xFE),
        XCP_GET_STATUS = UINT8(0xFD),
        XCP_SYNCH      = UINT8(0xFC),
        /*
         ** Optional Commands.
         */
        XCP_GET_COMM_MODE_INFO = UINT8(0xFB),
        XCP_GET_ID             = UINT8(0xFA),
        XCP_SET_REQUEST        = UINT8(0xF9),
        XCP_GET_SEED           = UINT8(0xF8),
        XCP_UNLOCK             = UINT8(0xF7),
        XCP_SET_MTA            = UINT8(0xF6),
        XCP_UPLOAD             = UINT8(0xF5),
        XCP_SHORT_UPLOAD       = UINT8(0xF4),
        XCP_BUILD_CHECKSUM     = UINT8(0xF3),

        XCP_TRANSPORT_LAYER_CMD = UINT8(0xF2),
        XCP_USER_CMD            = UINT8(0xF1),
        /*
         ** CAL
         */
        /*
         ** Mandatory Commands.
         */
        XCP_DOWNLOAD = UINT8(0xF0),
        /*
         ** Optional Commands.
         */
        XCP_DOWNLOAD_NEXT  = UINT8(0xEF),
        XCP_DOWNLOAD_MAX   = UINT8(0xEE),
        XCP_SHORT_DOWNLOAD = UINT8(0xED),
        XCP_MODIFY_BITS    = UINT8(0xEC),
        /*
         ** PAG
         */
        /*
         ** Mandatory Commands.
         */
        XCP_SET_CAL_PAGE = UINT8(0xEB),
        XCP_GET_CAL_PAGE = UINT8(0xEA),
        /*
         ** Optional Commands.
         */
        XCP_GET_PAG_PROCESSOR_INFO = UINT8(0xE9),
        XCP_GET_SEGMENT_INFO       = UINT8(0xE8),
        XCP_GET_PAGE_INFO          = UINT8(0xE7),
        XCP_SET_SEGMENT_MODE       = UINT8(0xE6),
        XCP_GET_SEGMENT_MODE       = UINT8(0xE5),
        XCP_COPY_CAL_PAGE          = UINT8(0xE4),
        /*
         ** DAQ
         */
        /*
         ** Mandatory Commands.
         */
        XCP_CLEAR_DAQ_LIST      = UINT8(0xE3),
        XCP_SET_DAQ_PTR         = UINT8(0xE2),
        XCP_WRITE_DAQ           = UINT8(0xE1),
        WRITE_DAQ_MULTIPLE      = UINT8(0xC7), /* NEW IN 1.1 */
        XCP_SET_DAQ_LIST_MODE   = UINT8(0xE0),
        XCP_GET_DAQ_LIST_MODE   = UINT8(0xDF),
        XCP_START_STOP_DAQ_LIST = UINT8(0xDE),
        XCP_START_STOP_SYNCH    = UINT8(0xDD),
        /*
         ** Optional Commands.
         */
        XCP_GET_DAQ_CLOCK           = UINT8(0xDC),
        XCP_READ_DAQ                = UINT8(0xDB),
        XCP_GET_DAQ_PROCESSOR_INFO  = UINT8(0xDA),
        XCP_GET_DAQ_RESOLUTION_INFO = UINT8(0xD9),
        XCP_GET_DAQ_LIST_INFO       = UINT8(0xD8),
        XCP_GET_DAQ_EVENT_INFO      = UINT8(0xD7),
        XCP_FREE_DAQ                = UINT8(0xD6),
        XCP_ALLOC_DAQ               = UINT8(0xD5),
        XCP_ALLOC_ODT               = UINT8(0xD4),
        XCP_ALLOC_ODT_ENTRY         = UINT8(0xD3),
        /*
         ** PGM
         */
        /*
         ** Mandatory Commands.
         */
        XCP_PROGRAM_START = UINT8(0xD2),
        XCP_PROGRAM_CLEAR = UINT8(0xD1),
        XCP_PROGRAM       = UINT8(0xD0),
        XCP_PROGRAM_RESET = UINT8(0xCF),
        /*
         ** Optional Commands.
         */
        XCP_GET_PGM_PROCESSOR_INFO = UINT8(0xCE),
        XCP_GET_SECTOR_INFO        = UINT8(0xCD),
        XCP_PROGRAM_PREPARE        = UINT8(0xCC),
        XCP_PROGRAM_FORMAT         = UINT8(0xCB),
        XCP_PROGRAM_NEXT           = UINT8(0xCA),
        XCP_PROGRAM_MAX            = UINT8(0xC9),
        XCP_PROGRAM_VERIFY         = UINT8(0xC8),
        /* NEW IN 1.1 */
        XCP_TIME_CORRELATION_PROPERTIES = UINT8(0xC6),
        /* NEW IN 1.2 / EXTENDED COMMANDS PAGE 1 */
        XCP_LEVEL1_COMMAND = UINT8(0xC0)
    } Xcp_CommandType;

    #if !defined(XCP_ENABLE_LEVEL1_COMMANDS)
        #if (XCP_ENABLE_GET_VERSION == XCP_ON)
            #define XCP_ENABLE_LEVEL1_COMMANDS (XCP_ON)
        #else
            #define XCP_ENABLE_LEVEL1_COMMANDS (XCP_OFF)
        #endif /* XCP_ENABLE_GET_VERSION */
    #endif     /* XCP_ENABLE_LEVEL1_COMMANDS */

    /* If Packed Mode is enabled, Level1 commands must be on too. */
    #if defined(XCP_DAQ_ENABLE_PACKED_MODE) && (XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON)
        #if (XCP_ENABLE_LEVEL1_COMMANDS != XCP_ON)
            #undef XCP_ENABLE_LEVEL1_COMMANDS
            #define XCP_ENABLE_LEVEL1_COMMANDS (XCP_ON)
        #endif
        #if !defined(XCP_DAQ_PACKED_MAX_SAMPLE_COUNT)
            #define XCP_DAQ_PACKED_MAX_SAMPLE_COUNT (8)
        #endif
    #else
        #if !defined(XCP_DAQ_ENABLE_PACKED_MODE)
            #define XCP_DAQ_ENABLE_PACKED_MODE (XCP_OFF)
        #endif
        /* Provide a dummy size so struct compiles even when packed mode is off */
        #if !defined(XCP_DAQ_PACKED_MAX_SAMPLE_COUNT)
            #define XCP_DAQ_PACKED_MAX_SAMPLE_COUNT (1)
        #endif
    #endif

    #define XCP_GET_VERSION (0x00)

    /* XCP 1.4 – Extended (Level-1) Sub-Commands (Byte 1 after 0xC0) */
    #define XCP_SET_DAQ_PACKED_MODE (0x01)
    #define XCP_GET_DAQ_PACKED_MODE (0x02)

    /* XCP 1.4 – DAQ Packed Mode values */
    #define XCP_DAQ_PACKED_MODE_NOT_PACKED      UINT8(0)
    #define XCP_DAQ_PACKED_MODE_ELEMENT_GROUPED UINT8(1)
    #define XCP_DAQ_PACKED_MODE_EVENT_GROUPED   UINT8(2)

    /* XCP 1.4 – DPM_TIMESTAMP_MODE (in SET/GET_DAQ_PACKED_MODE). */
    #define XCP_DAQ_PACKED_TIMESTAMP_LAST_SAMPLE  UINT8(0)
    #define XCP_DAQ_PACKED_TIMESTAMP_FIRST_SAMPLE UINT8(1)

    typedef enum tagXcp_ReturnType {
        ERR_CMD_SYNCH = UINT8(0x00), /* Command processor synchronization. S0 */

        ERR_CMD_BUSY   = UINT8(0x10), /* Command was not executed. S2 */
        ERR_DAQ_ACTIVE = UINT8(0x11), /* Command rejected because DAQ is running. S2 */
        ERR_PGM_ACTIVE = UINT8(0x12), /* Command rejected because PGM is running. S2 */

        ERR_CMD_UNKNOWN  = UINT8(0x20),      /* Unknown command or not implemented optional command. S2 */
        ERR_CMD_SYNTAX   = UINT8(0x21),      /* Command syntax invalid   S2 */
        ERR_OUT_OF_RANGE = UINT8(0x22),      /* Command syntax valid but command
                                                                                               parameter(s) out of range.   S2 */
        ERR_WRITE_PROTECTED   = UINT8(0x23), /* The memory location is write protected. S2 */
        ERR_ACCESS_DENIED     = UINT8(0x24), /* The memory location is not accessible. S2 */
        ERR_ACCESS_LOCKED     = UINT8(0x25), /* Access denied, Seed & Key is required S2 */
        ERR_PAGE_NOT_VALID    = UINT8(0x26), /* Selected page not available    S2 */
        ERR_MODE_NOT_VALID    = UINT8(0x27), /* Selected page mode not available    S2 */
        ERR_SEGMENT_NOT_VALID = UINT8(0x28), /* Selected segment not valid S2 */
        ERR_SEQUENCE          = UINT8(0x29), /* Sequence error          S2 */
        ERR_DAQ_CONFIG        = UINT8(0x2A), /* DAQ configuration not valid        S2 */

        ERR_MEMORY_OVERFLOW = UINT8(0x30), /* Memory overflow error S2 */
        ERR_GENERIC         = UINT8(0x31), /* Generic error.         S2 */
        ERR_VERIFY          = UINT8(0x32), /* The slave internal program verify routine detects
                                                                                                                 an error.   S3 */

        /* NEW IN 1.1 */
        ERR_RESOURCE_TEMPORARY_NOT_ACCESSIBLE = UINT8(0x33), /* Access to the requested resource is temporary not
                                                                                          possible.   S3 */
        ERR_TIMECORR_STATE_CHANGE = UINT8(0x34),             /* State change occurred during time correlation. S3 */
        /* Internal Success Code - not related to XCP spec. */
        ERR_SUCCESS = UINT8(0xff)
    } Xcp_ReturnType;

    /*
     **  Transport Layer Commands / XcpOnCAN
     */
    #define XCP_GET_SLAVE_ID (0xFF)
    #define XCP_GET_DAQ_ID   (0xFE)
    #define XCP_SET_DAQ_ID   (0xFD)

    typedef struct tagXcp_MtaType {
        uint8_t             ext;
        Xcp_PointerSizeType address;
    } Xcp_MtaType;

    #if XCP_ENABLE_DAQ_COMMANDS == XCP_ON
    typedef struct tagXcpDaq_MtaType {
        #if XCP_DAQ_ENABLE_ADDR_EXT == XCP_ON
        uint8_t ext;
        #endif /* XCP_DAQ_ENABLE_ADDR_EXT */
        Xcp_PointerSizeType address;
    } XcpDaq_MtaType;

    typedef enum tagXcpDaq_ProcessorStateType {
        XCP_DAQ_STATE_UNINIT         = 0,
        XCP_DAQ_STATE_CONFIG_INVALID = 1,
        XCP_DAQ_STATE_CONFIG_VALID   = 2,
        XCP_DAQ_STATE_STOPPED        = 3,
        XCP_DAQ_STATE_RUNNING        = 4
    } XcpDaq_ProcessorStateType;

    typedef struct tagXcpDaq_ProcessorType {
        XcpDaq_ProcessorStateType state;
    } XcpDaq_ProcessorType;

    typedef struct tagXcpDaq_PointerType {
        XcpDaq_ListIntegerType     daqList;
        XcpDaq_ODTIntegerType      odt;
        XcpDaq_ODTEntryIntegerType odtEntry;
    } XcpDaq_PointerType;
    #endif /* XCP_ENABLE_DAQ_COMMANDS */

    #if XCP_ENABLE_PGM_COMMANDS == XCP_ON
    typedef enum tagXcpPgm_ProcessorStateType {
        XCP_PGM_STATE_UNINIT = 0,
        XCP_PGM_IDLE         = 1,
        XCP_PGM_ACTIVE       = 2,
    } XcpPgm_ProcessorStateType;

    typedef struct tagXcpPgm_ProcessorType {
        XcpPgm_ProcessorStateType state;
    } XcpPgm_ProcessorType;
    #endif /* ENABLE_PGM_COMMANDS */

    #if (XCP_ENABLE_SLAVE_BLOCKMODE == XCP_ON) || (XCP_ENABLE_MASTER_BLOCKMODE == XCP_ON)
    typedef struct tagXcp_BlockModeStateType {
        bool    blockTransferActive;
        uint8_t remaining;
    } Xcp_BlockModeStateType;
    #endif /* XCP_ENABLE_SLAVE_BLOCKMODE */

    #if XCP_ENABLE_STATISTICS == XCP_ON
    typedef struct tagXcp_StatisticsType {
        uint32_t ctosReceived;
        uint32_t crosSend;
        uint32_t crosBusy;
    } Xcp_StatisticsType;
    #endif /* XCP_ENABLE_STATISTICS */

    typedef struct tagXcp_StateType {
        /* TODO: replace with bitmap. */
        bool connected;
        bool busy;
        bool programming;
    #if XCP_ENABLE_DAQ_COMMANDS == XCP_ON
        XcpDaq_ProcessorType daqProcessor;
        XcpDaq_PointerType   daqPointer;
    #endif /* XCP_ENABLE_DAQ_COMMANDS */
    #if XCP_ENABLE_PGM_COMMANDS == XCP_ON
        XcpPgm_ProcessorType pgmProcessor;
    #endif /* ENABLE_PGM_COMMANDS */
    #if XCP_TRANSPORT_LAYER_COUNTER_SIZE != 0
        uint16_t counter;
    #endif /* XCP_TRANSPORT_LAYER_COUNTER_SIZE */
        uint8_t mode;
    #if XCP_ENABLE_RESOURCE_PROTECTION == XCP_ON
        uint8_t resourceProtection;
        uint8_t seedRequested;
        uint8_t seedLength;
        uint8_t seedOffset;
        uint8_t seedData[255];
    #endif /* XCP_ENABLE_RESOURCE_PROTECTION */
        Xcp_MtaType mta;
    #if XCP_ENABLE_SLAVE_BLOCKMODE == XCP_ON
        Xcp_BlockModeStateType slaveBlockModeState;
    #endif /* XCP_ENABLE_SLAVE_BLOCKMODE */
    #if XCP_ENABLE_MASTER_BLOCKMODE == XCP_ON
        Xcp_BlockModeStateType masterBlockModeState;
    #endif /* XCP_ENABLE_MASTER_BLOCKMODE */
    #if XCP_ENABLE_STATISTICS == XCP_ON
        Xcp_StatisticsType statistics;
    #endif /* XCP_ENABLE_STATISTICS */
    } Xcp_StateType;

    typedef enum tagXcp_DTOType {
        EVENT_MESSAGE          = 254,
        COMMAND_RETURN_MESSAGE = 255
    } Xcp_DTOType;

    typedef enum tagXcp_ConnectionStateType {
        XCP_DISCONNECTED = 0,
        XCP_CONNECTED    = 1,
        XCP_RESUME       = 2
    } Xcp_ConnectionStateType;

    /*
     ** XCP slave state machine (ASAM MCD-1 XCP 1.5.0, section 4.1.7).
     **
     ** The slave has three operational states: DISCONNECTED, CONNECTED and
     ** RESUME. The initial START node is not a persistent state; the slave
     ** selects its initial operational state at startup (RESUME only when a
     ** stored configuration intended for RESUME mode exists).
     */
    typedef enum tagXcpSm_StateType {
        XCP_SM_DISCONNECTED = 0,
        XCP_SM_CONNECTED    = 1,
        XCP_SM_RESUME       = 2
    } XcpSm_StateType;

    typedef enum tagXcpSm_EventType {
        XCP_SM_EVENT_CONNECT,
        XCP_SM_EVENT_DISCONNECT,
        XCP_SM_EVENT_COMMAND,
        XCP_SM_EVENT_ERROR
    } XcpSm_EventType;

    typedef enum tagXcpSm_SeverityType {
        XCP_SM_SEVERITY_INFORMATION = 0, /* S0: no state change */
        XCP_SM_SEVERITY_WARNING     = 1, /* S1: no state change */
        XCP_SM_SEVERITY_ERROR       = 2, /* S2: no state change */
        XCP_SM_SEVERITY_FATAL       = 3  /* S3: forces DISCONNECTED */
    } XcpSm_SeverityType;

    typedef struct tagXcpSm_TransitionResultType {
        XcpSm_StateType previous;
        XcpSm_StateType current;
        bool            accepted;
        bool            changed;
    } XcpSm_TransitionResultType;

    void XcpSm_Init(bool resumeEnabled);

    XcpSm_StateType XcpSm_GetState(void);

    XcpSm_TransitionResultType XcpSm_Dispatch(XcpSm_EventType event, XcpSm_SeverityType severity);

    typedef enum tagXcp_SlaveAccessType {
        XCP_ACC_PGM = 0x40,
        XCP_ACC_DAQ = 0x02,
        XCP_ACC_CAL = 0x01
    } Xcp_SlaveAccessType;

    typedef struct tagXcp_PDUType {
        uint16_t len;
        uint8_t *data;
    } Xcp_PduType;

    typedef struct tagXcp_GetIdType {
        uint16_t       len;
        uint8_t const *name;
    } Xcp_GetIdType;

    #if XCP_ENABLE_DAQ_COMMANDS == XCP_ON
    typedef struct tagXcpDaq_ODTEntryType {
        XcpDaq_MtaType mta;
        #if XCP_DAQ_ENABLE_BIT_OFFSET == XCP_ON
        uint8_t bitOffset;
        #endif /* XCP_DAQ_ENABLE_BIT_OFFSET */
        uint32_t length;
    } XcpDaq_ODTEntryType;

    typedef struct tagXcpDaq_ODTType {
        XcpDaq_ODTEntryIntegerType numOdtEntries;
        uint16_t                   firstOdtEntry;
    } XcpDaq_ODTType;

    typedef enum tagXcpDaq_DirectionType {
        XCP_DIRECTION_NONE,
        XCP_DIRECTION_DAQ,
        XCP_DIRECTION_STIM,
        XCP_DIRECTION_DAQ_STIM
    } XcpDaq_DirectionType;

    typedef struct tagXcpDaq_MeasurementVariable {
        volatile void *variable;
        uint32_t       length;
    } XcpDaq_MeasurementVariable;

    typedef struct tagXcpDaq_DynamicListType {
        XcpDaq_ODTIntegerType numOdts;
        uint16_t              firstOdt;
        uint8_t               mode;
        #if XCP_DAQ_ENABLE_PRESCALER == XCP_ON
        uint8_t prescaler;
        uint8_t counter;
        #endif /* XCP_DAQ_ENABLE_PRESCALER */
        #if XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON
        uint8_t  packed_mode;         /* 0=NOT_PACKED, 1=ELEMENT_GROUPED, 2=EVENT_GROUPED */
        uint8_t  packed_ts_mode;      /* DPM_TIMESTAMP_MODE: last or first sample          */
        uint16_t packed_sample_count; /* number of samples per packed DTO                  */
        /* Entry-major storage for all ODTs of the current DAQ-list collection. */
        uint8_t  packed_buffer[XCP_MAX_DTO * XCP_DAQ_PACKED_MAX_SAMPLE_COUNT];
        uint16_t packed_fill;              /* required storage size for the current collection */
        uint16_t packed_samples_collected; /* number of complete event samples collected       */
        uint32_t packed_first_timestamp;   /* timestamp of sample zero                          */
        #endif                             /* XCP_DAQ_ENABLE_PACKED_MODE */
    } XcpDaq_DynamicListType;

    typedef struct tagXcpDaq_ListConfigurationType {
        XcpDaq_ODTIntegerType numOdts;
        uint16_t              firstOdt;
    } XcpDaq_ListConfigurationType;

    typedef struct tagXcpDaq_ListStateType {
        uint8_t mode;
        #if XCP_DAQ_ENABLE_PRESCALER == XCP_ON
        uint8_t prescaler;
        uint8_t counter;
        #endif /* XCP_DAQ_ENABLE_PRESCALER */
        #if XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON
        uint8_t  packed_mode;         /* 0=NOT_PACKED, 1=ELEMENT_GROUPED, 2=EVENT_GROUPED */
        uint8_t  packed_ts_mode;      /* DPM_TIMESTAMP_MODE: last or first sample          */
        uint16_t packed_sample_count; /* number of samples per packed DTO                  */
        /* Entry-major storage for all ODTs of the current DAQ-list collection. */
        uint8_t  packed_buffer[XCP_MAX_DTO * XCP_DAQ_PACKED_MAX_SAMPLE_COUNT];
        uint16_t packed_fill;              /* required storage size for the current collection */
        uint16_t packed_samples_collected; /* number of complete event samples collected       */
        uint32_t packed_first_timestamp;   /* timestamp of sample zero                          */
        #endif                             /* XCP_DAQ_ENABLE_PACKED_MODE */
    } XcpDaq_ListStateType;

    typedef enum tagXcpDaq_EntityKindType {
        XCP_ENTITY_UNUSED,
        XCP_ENTITY_DAQ_LIST,
        XCP_ENTITY_ODT,
        XCP_ENTITY_ODT_ENTRY
    } XcpDaq_EntityKindType;

    typedef struct tagXcpDaq_EntityType {
        /*Xcp_DaqEntityKindType*/
        uint8_t kind;

        union {
            XcpDaq_ODTEntryType    odtEntry;
            XcpDaq_ODTType         odt;
            XcpDaq_DynamicListType daqList;
        } entity;
    } XcpDaq_EntityType;

    typedef struct tagXcpDaq_EventType {
        uint8_t const *name;
        uint8_t        nameLen;
        uint8_t        properties;
        uint8_t        timeunit;
        uint8_t        cycle;
        /* unit8_t priority; */
    } XcpDaq_EventType;

    typedef struct tagXcpDaq_MessageType {
        uint8_t        dlc;
        uint8_t const *data;
    } XcpDaq_MessageType;

    #endif /* XCP_ENABLE_DAQ_COMMANDS */

    typedef enum tagXcp_MemoryAccessType {
        XCP_MEM_ACCESS_READ,
        XCP_MEM_ACCESS_WRITE
    } Xcp_MemoryAccessType;

    typedef enum tagXcp_MemoryMappingResultType {
        XCP_MEMORY_MAPPED,
        XCP_MEMORY_NOT_MAPPED,
        XCP_MEMORY_ADDRESS_INVALID
    } Xcp_MemoryMappingResultType;

    typedef void (*Xcp_SendCalloutType)(Xcp_PduType const *pdu);

    typedef void (*Xcp_ServerCommandType)(Xcp_PduType const * const pdu);

    typedef struct tagXcp_1DArrayType {
        uint8_t  length;
        uint8_t *data;
    } Xcp_1DArrayType;

    typedef struct tagXcp_OptionsType {
    #if (XCP_TRANSPORT_LAYER == XCP_ON_ETHERNET)
        bool     ipv6;
        bool     tcp;
        uint16_t port;
    #elif XCP_TRANSPORT_LAYER == XCP_ON_BTH
    char interface2[6];
    #elif (XCP_TRANSPORT_LAYER == XCP_ON_CAN)
    bool fd;
    char can_interf[64];
    #elif XCP_TRANSPORT_LAYER == XCP_ON_SXI
    bool dummy;
    #endif
    } Xcp_OptionsType;

    /*
     ** Global User Functions.
     */
    void Xcp_Init(void);

    void Xcp_MainFunction(void);

    /*
     ** Global Variables.
     */
    extern Xcp_OptionsType     Xcp_Options;
    extern const Xcp_GetIdType Xcp_GetId0;
    extern const Xcp_GetIdType Xcp_GetId1;

    /*
     ** Global Helper Functions.
     */
    void Xcp_DispatchCommand(Xcp_PduType const * const pdu);

    void Xcp_Disconnect(void);

    Xcp_ConnectionStateType Xcp_GetConnectionState(void);

    uint8_t Xcp_GetResourceMask(void);

    void Xcp_SetSendCallout(Xcp_SendCalloutType callout);

    Xcp_MtaType Xcp_GetNonPagedAddress(void const * const ptr);

    void Xcp_SetMta(Xcp_MtaType mta);

    void Xcp_SetBusy(bool enable);

    bool Xcp_IsBusy(void);

    void Xcp_UploadSingleBlock(void);

    Xcp_StateType *Xcp_GetState(void);

    #if XCP_ENABLE_DAQ_COMMANDS == XCP_ON

    /*
     ** DAQ Implementation Functions.
     */
    void XcpDaq_Init(void);

    Xcp_ReturnType XcpDaq_Free(void);

    Xcp_ReturnType XcpDaq_Alloc(XcpDaq_ListIntegerType daqCount);

    Xcp_ReturnType XcpDaq_AllocOdt(XcpDaq_ListIntegerType daqListNumber, XcpDaq_ODTIntegerType odtCount);

    Xcp_ReturnType XcpDaq_AllocOdtEntry(
        XcpDaq_ListIntegerType daqListNumber, XcpDaq_ODTIntegerType odtNumber, XcpDaq_ODTEntryIntegerType odtEntriesCount
    );

    XcpDaq_ListStateType *XcpDaq_GetListState(XcpDaq_ListIntegerType daqListNumber);

    XcpDaq_ListConfigurationType const *XcpDaq_GetListConfiguration(XcpDaq_ListIntegerType daqListNumber);

    XcpDaq_ODTType const *XcpDaq_GetOdt(XcpDaq_ListIntegerType daqListNumber, XcpDaq_ODTIntegerType odtNumber);

    XcpDaq_ODTEntryType *XcpDaq_GetOdtEntry(
        XcpDaq_ListIntegerType daqListNumber, XcpDaq_ODTIntegerType odtNumber, XcpDaq_ODTEntryIntegerType odtEntryNumber
    );

    XcpDaq_ODTEntryType XcpDaq_GetOdtEntryValues(
        XcpDaq_ListIntegerType daqListNumber, XcpDaq_ODTIntegerType odtNumber, XcpDaq_ODTEntryIntegerType odtEntryNumber
    );

    bool XcpDaq_ValidateConfiguration(void);

    bool XcpDaq_ValidateList(XcpDaq_ListIntegerType daqListNumber);

    bool XcpDaq_ValidateOdtEntry(
        XcpDaq_ListIntegerType daqListNumber, XcpDaq_ODTIntegerType odtNumber, XcpDaq_ODTEntryIntegerType odtEntry
    );

    void XcpDaq_AddEventChannel(XcpDaq_ListIntegerType daqListNumber, uint16_t eventChannelNumber);

    void XcpDaq_SetListResume(XcpDaq_ListIntegerType daqListNumber, bool resume);

    void XcpDaq_ClearListSelected(XcpDaq_ListIntegerType daqListNumber);

    bool XcpDaq_GetCurrentListMode(XcpDaq_ListIntegerType daqListNumber, uint8_t *currentMode);

    bool XcpDaq_GetEventChannelForList(XcpDaq_ListIntegerType daqListNumber, uint16_t *eventChannelNumber);

    void XcpDaq_CopyMemory(void *dst, void const *src, uint32_t len);

    XcpDaq_EventType const *XcpDaq_GetEventConfiguration(uint16_t eventChannelNumber);

    void XcpDaq_TriggerEvent(uint8_t eventChannelNumber);

    void XcpDaq_GetProperties(uint8_t *properties);

    XcpDaq_ListIntegerType XcpDaq_GetListCount(void);

    void XcpDaq_SetProcessorState(XcpDaq_ProcessorStateType state);

    void XcpDaq_StartSelectedLists(void);

    void XcpDaq_StopSelectedLists(void);

    void XcpDaq_StopAllLists(void);

    void XcpDaq_StartStopSingleList(XcpDaq_ListIntegerType daqListNumber, uint8_t mode);

    void XcpDaq_StartStopSynch(uint8_t mode);

    bool XcpDaq_GetFirstPid(XcpDaq_ListIntegerType daqListNumber, XcpDaq_ODTIntegerType *firstPID);

    void XcpDaq_SetPointer(
        XcpDaq_ListIntegerType daqListNumber, XcpDaq_ODTIntegerType odtNumber, XcpDaq_ODTEntryIntegerType odtEntryNumber
    );

    void XcpDaq_SetListMode(
        XcpDaq_ListIntegerType daqListNumber, uint8_t mode, uint16_t eventChannelNumber, uint8_t prescaler, uint8_t priority
    );

    void XcpDaq_WriteEntry(uint8_t bitOffset, uint8_t elemSize, uint8_t adddrExt, Xcp_PointerSizeType address);

    void XcpDaq_ReadEntry(uint8_t *bitOffset, uint8_t *elemSize, uint8_t *adddrExt, Xcp_PointerSizeType *address);

        #if XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON
    void XcpDaq_SetPackedMode(XcpDaq_ListIntegerType daqListNumber, uint8_t packedMode, uint8_t tsMode, uint16_t sampleCount);

    void XcpDaq_GetPackedMode(XcpDaq_ListIntegerType daqListNumber, uint8_t *packedMode, uint8_t *tsMode, uint16_t *sampleCount);
        #endif /* XCP_DAQ_ENABLE_PACKED_MODE */

        #if XCP_ENABLE_RESUME_MODE == XCP_ON
    /*
     ** RESUME mode / persistent DAQ configuration (ASAM MCD-1 XCP 1.5.0,
     ** sections 4.1.7 and 5.3).
     **
     ** There is no generic persistence mechanism at this level. The target
     ** (application) supplies the non-volatile storage through the
     ** Xcp_HookFunction_Persistence_* hooks: Flash/EEPROM with the
     ** hardware-specific driver, or the Flash/EEPROM emulator (flsemu) on
     ** desktop platforms. The backend stores and returns opaque record
     ** blobs; the core owns the record format and its validation.
     */
    bool Xcp_HookFunction_Persistence_HasConfiguration(uint16_t *sessionConfigurationId);

    uint32_t Xcp_HookFunction_Persistence_ReadConfiguration(uint8_t *buffer, uint32_t capacity);

    bool Xcp_HookFunction_Persistence_WriteConfiguration(uint8_t const *buffer, uint32_t length);

    /* Inspects a stored record (core record format) for persistence
     * backends: returns true for a valid, non-tombstone record and
     * returns the RESUME flag, the Session Configuration ID, and the
     * total record length. The payload checksum is not verified here;
     * the core validates it at startup. */
    bool XcpResume_InspectRecord(
        uint8_t const *record, uint32_t recordAreaSize, bool *resumeConfiguration, uint16_t *sessionConfigurationId,
        uint32_t *recordLength
    );

    /* Startup: detect and restore a stored configuration; select the
     * initial state (RESUME only for a stored RESUME configuration). */
    void XcpResume_Init(void);

    bool XcpResume_IsResumeMode(void);

    uint16_t XcpResume_GetSessionConfigurationId(void);

    bool XcpResume_IsTransferActive(void);

    bool XcpResume_IsTransferBlocked(void);

    void XcpResume_StopTransfer(void);

    /* The transport (or application) signals that the physical communication
     * channel is operational; automatic transfer must not begin before. */
    void XcpResume_SetTransportReady(bool ready);

    /* SET_REQUEST processing: store or clear the selected DAQ configuration. */
    Xcp_ReturnType XcpResume_StoreDaqConfiguration(uint8_t requestMode, uint16_t sessionConfigurationId);

    /* EV_RESUME_MODE with Session Configuration ID (and timestamp when
     * TIMESTAMP_SUPPORTED is advertised). */
    void XcpResume_SendResumeModeEvent(void);
        #endif /* XCP_ENABLE_RESUME_MODE */

        /*
         **  Predefined DAQ constants.
         */
        #if XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON
    extern const XcpDaq_ODTEntryType          XcpDaq_PredefinedOdtEntries[];
    extern const XcpDaq_ODTType               XcpDaq_PredefinedOdts[];
    extern const XcpDaq_ListConfigurationType XcpDaq_PredefinedLists[];
    extern const XcpDaq_ListIntegerType       XcpDaq_PredefinedListCount;
    extern XcpDaq_ListStateType               XcpDaq_PredefinedListsState[];
    extern XcpDaq_ODTEntryType                XcpDaq_PredefinedMeasurementVariables[];
        #endif /* XCP_DAQ_ENABLE_PREDEFINED_LISTS */

    extern const XcpDaq_EventType XcpDaq_Events[];

    XCP_DAQ_ENTITY_TYPE XcpDaq_GetDynamicDaqEntityCount(void);

        #if XCP_DAQ_ENABLE_QUEUING == XCP_ON

    /*
     ** DAQ Queuing Support.
     */

    typedef struct tagXcpDaq_QueueType {
        uint8_t head;
        uint8_t tail;
        bool    overload;
    } XcpDaq_QueueType;

    void XcpDaq_QueueGetVar(XcpDaq_QueueType *var);

    void XcpDaq_QueueInit(void);

    bool XcpDaq_QueueEmpty(void);

    bool XcpDaq_QueueFull(void);
            #if (XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN)
    bool XcpDaq_QueueDequeue(uint16_t *len, uint8_t *data, uint32_t *can_id);
    bool XcpDaq_QueueEnqueue(uint16_t len, uint8_t const *data, uint32_t can_id);
            #else
    bool XcpDaq_QueueDequeue(uint16_t *len, uint8_t *data);

    bool XcpDaq_QueueEnqueue(uint16_t len, uint8_t const *data);
            #endif

        #endif /* XCP_DAQ_ENABLE_QUEUING */

        /*
         ** Debugging / Testing interface.
         */
        #if XCP_BUILD_TYPE == XCP_DEBUG_BUILD

    void XcpDaq_GetCounts(XCP_DAQ_ENTITY_TYPE *entityCount, XCP_DAQ_ENTITY_TYPE *listCount, XCP_DAQ_ENTITY_TYPE *odtCount);

    uint16_t XcpDaq_TotalDynamicEntityCount(void);

    XcpDaq_EntityType *XcpDaq_GetDynamicEntities(void);

    XcpDaq_EntityType *XcpDaq_GetDynamicEntity(uint16_t num);

    uint8_t *XcpDaq_GetDtoBuffer(void);

        #endif  // XCP_BUILD_TYPE

    #endif /* XCP_ENABLE_DAQ_COMMANDS */

    /*
     ** PGM Functions.
     */
    #if XCP_ENABLE_PGM_COMMANDS == XCP_ON

    void XcpPgm_SetProcessorState(XcpPgm_ProcessorStateType state);

    #endif /* ENABLE_PGM_COMMANDS */

    /*
     * Checksum Methods.
     */
    #define XCP_CHECKSUM_METHOD_XCP_ADD_11       (1)
    #define XCP_CHECKSUM_METHOD_XCP_ADD_12       (2)
    #define XCP_CHECKSUM_METHOD_XCP_ADD_14       (3)
    #define XCP_CHECKSUM_METHOD_XCP_ADD_22       (4)
    #define XCP_CHECKSUM_METHOD_XCP_ADD_24       (5)
    #define XCP_CHECKSUM_METHOD_XCP_ADD_44       (6)
    #define XCP_CHECKSUM_METHOD_XCP_CRC_16       (7)
    #define XCP_CHECKSUM_METHOD_XCP_CRC_16_CITT  (8)
    #define XCP_CHECKSUM_METHOD_XCP_CRC_32       (9)
    #define XCP_CHECKSUM_METHOD_XCP_USER_DEFINED (0xff)

    #define XCP_DAQ_TIMESTAMP_UNIT_1NS   (0)
    #define XCP_DAQ_TIMESTAMP_UNIT_10NS  (1)
    #define XCP_DAQ_TIMESTAMP_UNIT_100NS (2)
    #define XCP_DAQ_TIMESTAMP_UNIT_1US   (3)
    #define XCP_DAQ_TIMESTAMP_UNIT_10US  (4)
    #define XCP_DAQ_TIMESTAMP_UNIT_100US (5)
    #define XCP_DAQ_TIMESTAMP_UNIT_1MS   (6)
    #define XCP_DAQ_TIMESTAMP_UNIT_10MS  (7)
    #define XCP_DAQ_TIMESTAMP_UNIT_100MS (8)
    #define XCP_DAQ_TIMESTAMP_UNIT_1S    (9)
    #define XCP_DAQ_TIMESTAMP_UNIT_1PS   (10)
    #define XCP_DAQ_TIMESTAMP_UNIT_10PS  (11)
    #define XCP_DAQ_TIMESTAMP_UNIT_100PS (12)

    #define XCP_DAQ_TIMESTAMP_SIZE_1 (1)
    #define XCP_DAQ_TIMESTAMP_SIZE_2 (2)
    #define XCP_DAQ_TIMESTAMP_SIZE_4 (4)

    /*
     **
     */
    void Xcp_SendCto(void);

    uint8_t *Xcp_GetCtoOutPtr(void);

    #if XCP_ENABLE_DAQ_COMMANDS == XCP_ON

        #if (XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN)
    extern uint32_t Xcp_DtoCanId;
        #endif

    void Xcp_SendDto(void);

    uint8_t *Xcp_GetDtoOutPtr(void);

    void Xcp_SetDtoOutLen(uint16_t len);

    #endif /* XCP_ENABLE_DAQ_COMMANDS */

    void Xcp_SetCtoOutLen(uint16_t len);

    void Xcp_Send8(uint8_t len, uint8_t b0, uint8_t b1, uint8_t b2, uint8_t b3, uint8_t b4, uint8_t b5, uint8_t b6, uint8_t b7);

    #if XCP_ENABLE_EVENT_PACKET_API == XCP_ON

    void Xcp_SendEventPacket(uint8_t eventCode, uint8_t const * const eventInfo, uint8_t eventInfoLength);

    #endif /* XCP_ENABLE_EVENT_PACKET_API */
    #if XCP_ENABLE_SERVICE_REQUEST_API == XCP_ON
    void Xcp_SendServiceRequestPacket(
        uint8_t serviceRequestCode, uint8_t const * const serviceRequest, uint8_t serviceRequestLength
    );
    #endif /* XCP_ENABLE_SERVICE_REQUEST_API */

    /*
     **  Helpers.
     */
    void Xcp_DisplayInfo(void);

    bool Xcp_MapMemory(Xcp_MtaType *dst, Xcp_MtaType const *src);

    void Xcp_CopyMemory(Xcp_MtaType dst, Xcp_MtaType src, uint32_t len);

    uint8_t Xcp_GetByte(Xcp_PduType const * const value, uint8_t offs);

    uint8_t Xcp_GetByteOrder(void);

    uint8_t Xcp_WordByte(uint16_t value, uint8_t index);

    uint8_t Xcp_DWordByte(uint32_t value, uint8_t index);

    uint16_t Xcp_GetWord(Xcp_PduType const * const value, uint8_t offs);

    uint32_t Xcp_GetDWord(Xcp_PduType const * const value, uint8_t offs);

    void Xcp_SetByte(Xcp_PduType const * const pdu, uint8_t offs, uint8_t value);

    void Xcp_SetWord(Xcp_PduType const * const pdu, uint8_t offs, uint16_t value);

    void Xcp_SetDWord(Xcp_PduType const * const pdu, uint8_t offs, uint32_t value);

    /*
     **  Transport Layer Stuff.
     */
    #define XCP_COMM_BUFLEN                                                                                                        \
        ((XCP_MAX(XCP_MAX_CTO, XCP_MAX_DTO)) + XCP_TRANSPORT_LAYER_LENGTH_SIZE + XCP_TRANSPORT_LAYER_COUNTER_SIZE +                \
         XCP_TRANSPORT_LAYER_CHECKSUM_SIZE)

    void XcpTl_Init(void);

    void XcpTl_DeInit(void);

    int16_t XcpTl_FrameAvailable(uint32_t sec, uint32_t usec);

    void XcpTl_RxHandler(void);

    void XcpTl_Send(uint8_t const *buf, uint16_t len);

    void XcpTl_MainFunction(void);

    void XcpTl_SaveConnection(void);

    void XcpTl_ReleaseConnection(void);

    bool XcpTl_VerifyConnection(void);

    void XcpTl_FeedReceiver(uint8_t octet);

    void XcpTl_TransportLayerCmd_Res(Xcp_PduType const * const pdu);

    void XcpTl_PrintConnectionInformation(void);

    /*
     **  Customization Stuff.
     */
    bool Xcp_HookFunction_GetId(uint8_t id_type, uint8_t **result, uint32_t *result_length);

    bool Xcp_HookFunction_GetSeed(uint8_t resource, Xcp_1DArrayType *result);

    bool Xcp_HookFunction_Unlock(uint8_t resource, Xcp_1DArrayType const *key);

    Xcp_MemoryMappingResultType Xcp_HookFunction_AddressMapper(Xcp_MtaType *dst, Xcp_MtaType const *src);

    bool Xcp_HookFunction_CheckMemoryAccess(Xcp_MtaType mta, uint32_t length, Xcp_MemoryAccessType access, bool programming);

    /*
     **  Hardware dependent stuff.
     */
    void XcpHw_Init(void);

    void XcpHw_PosixInit(void);

    void XcpHw_Deinit(void);

    uint32_t XcpHw_GetTimerCounter(void);

    uint32_t XcpHw_GetTimerCounterMS(void);

    void XcpHw_AcquireLock(uint8_t lockIdx);

    void XcpHw_ReleaseLock(uint8_t lockIdx);

    void XcpDaq_TransmitDtos(void);

    extern Xcp_PduType Xcp_CtoIn;
    extern Xcp_PduType Xcp_CtoOut;

    #if XCP_TRANSPORT_LAYER == XCP_ON_SXI
    /*
     ** Serial Port Function Prototypes.
     */
    void     Serial_Init(void);
    void     Serial_DeInit(void);
    uint32_t Serial_Available(void);
    bool     Serial_Read(uint8_t *in_byte);
    void     Serial_WriteByte(uint8_t out_byte);
    void     Serial_WriteBuffer(uint8_t const *out_bytes, uint32_t size);
    void     Serial_MainFunction(void);

    #endif

    #if (XCP_CHECKSUM_METHOD == XCP_CHECKSUM_METHOD_XCP_CRC_16) || (XCP_CHECKSUM_METHOD == XCP_CHECKSUM_METHOD_XCP_CRC_16_CITT)
    typedef uint16_t Xcp_ChecksumType;
    #elif XCP_CHECKSUM_METHOD == XCP_CHECKSUM_METHOD_XCP_CRC_32
typedef uint32_t Xcp_ChecksumType;
    #elif XCP_CHECKSUM_METHOD == XCP_CHECKSUM_METHOD_XCP_ADD_11
typedef uint8_t Xcp_ChecksumType;
    #elif (XCP_CHECKSUM_METHOD == XCP_CHECKSUM_METHOD_XCP_ADD_12) || (XCP_CHECKSUM_METHOD == XCP_CHECKSUM_METHOD_XCP_ADD_22)
typedef uint16_t Xcp_ChecksumType;
    #elif (XCP_CHECKSUM_METHOD == XCP_CHECKSUM_METHOD_XCP_ADD_14) || (XCP_CHECKSUM_METHOD == XCP_CHECKSUM_METHOD_XCP_ADD_24) ||    \
        (XCP_CHECKSUM_METHOD == XCP_CHECKSUM_METHOD_XCP_ADD_44)
typedef uint32_t Xcp_ChecksumType;
    #endif /* XCP_CHECKSUM_METHOD */

    void Xcp_ChecksumInit(void);

    Xcp_ChecksumType Xcp_CalculateChecksum(uint8_t const *ptr, uint32_t length, Xcp_ChecksumType startValue, bool isFirstCall);

    void Xcp_ChecksumMainFunction(void);

    void Xcp_SendChecksumPositiveResponse(Xcp_ChecksumType checksum);

    void Xcp_SendChecksumOutOfRangeResponse(void);

    void Xcp_StartChecksumCalculation(Xcp_MtaType mta, uint32_t size);

    #if XCP_ENABLE_EXTERN_C_GUARDS == XCP_ON
        #if defined(__cplusplus)
}
        #endif /* __cplusplus */
    #endif     /* XCP_EXTERN_C_GUARDS */

    /* Include time correlation module after all XCP types are defined */
    #if defined(XCP_ENABLE_TIME_CORRELATION) && (XCP_ENABLE_TIME_CORRELATION == XCP_ON)
        #include "xcp_timecorr.h"
    #endif

#endif /* __CXCP_H */
