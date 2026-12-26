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

/*!!! START-INCLUDE-SECTION !!!*/
#include "xcp.h"

#include "xcp_hw.h"
/*!!! END-INCLUDE-SECTION !!!*/

#if defined(XCP_ENABLE_TIME_CORRELATION) && (XCP_ENABLE_TIME_CORRELATION == XCP_ON)
    #include "xcp_timecorr.h"
#endif

#include <inttypes.h> /* for PRIxPTR */

// #include "common/tusb_debug.h"
/*
** Private Options.
*/
#define XCP_ENABLE_STD_COMMANDS     XCP_ON
#define XCP_ENABLE_INTERLEAVED_MODE XCP_OFF

#define XCP_DRIVER_VERSION (10)

/*
 *  Local Constants.
 */
const Xcp_GetIdType Xcp_GetId0 = XCP_SET_ID(XCP_GET_ID_0);
const Xcp_GetIdType Xcp_GetId1 = XCP_SET_ID(XCP_GET_ID_1);

/*
** Local Variables.
*/
XCP_STATIC Xcp_StateType       Xcp_State;
XCP_STATIC Xcp_SendCalloutType Xcp_SendCallout                                       = (Xcp_SendCalloutType)XCP_NULL;
static uint8_t                 Xcp_CtoOutBuffer[XCP_TRANSPORT_LAYER_CTO_BUFFER_SIZE] = { 0 };
static uint8_t                 Xcp_CtoInBuffer[XCP_TRANSPORT_LAYER_CTO_BUFFER_SIZE]  = { 0 };

/*
**  Global Variables.
*/
Xcp_PduType Xcp_CtoIn  = { 0, &Xcp_CtoInBuffer[0] };
Xcp_PduType Xcp_CtoOut = { 0, &Xcp_CtoOutBuffer[0] };

#if XCP_ENABLE_GET_ID_EPK == XCP_ON
extern const char Xcp_EEPROM_Kennung[];
#endif /* XCP_ENABLE_GET_ID_EPK */

#if XCP_ENABLE_DAQ_COMMANDS == XCP_ON
static uint8_t     Xcp_DtoOutBuffer[XCP_TRANSPORT_LAYER_DTO_BUFFER_SIZE] = { 0 };
static Xcp_PduType Xcp_DtoOut                                            = { 0, &Xcp_DtoOutBuffer[0] };
#endif /* XCP_ENABLE_DAQ_COMMANDS */

void Xcp_WriteMemory(void *dest, void *src, uint16_t count);

void Xcp_ReadMemory(void *dest, void *src, uint16_t count);

/*
** Local Macros.
*/
#define XCP_INCREMENT_MTA(i) Xcp_State.mta.address += UINT32((i))

#if XCP_ENABLE_DAQ_COMMANDS == XCP_ON
    #define XCP_ASSERT_DAQ_STOPPED()                                                                                               \
        do {                                                                                                                       \
            if (Xcp_State.daqProcessor.state == XCP_DAQ_STATE_RUNNING) {                                                           \
                Xcp_SendResult(ERR_DAQ_ACTIVE);                                                                                    \
                return;                                                                                                            \
            }                                                                                                                      \
        } while (0)
#else
    #define XCP_ASSERT_DAQ_STOPPED()
#endif /* ENABLE_DAQ_COMMANDS */

#if XCP_ENABLE_PGM_COMMANDS == XCP_ON
    #define XCP_ASSERT_PGM_IDLE()                                                                                                  \
        do {                                                                                                                       \
            if (Xcp_State.pgmProcessor.state == XCP_PGM_ACTIVE) {                                                                  \
                Xcp_SendResult(ERR_PGM_ACTIVE);                                                                                    \
                return;                                                                                                            \
            }                                                                                                                      \
        } while (0)
#else
    #define XCP_ASSERT_PGM_IDLE()
#endif /* ENABLE_PGM_COMMANDS */

#define XCP_ASSERT_PGM_ACTIVE()                                                                                                    \
    do {                                                                                                                           \
        if (Xcp_State.pgmProcessor.state != XCP_PGM_ACTIVE) {                                                                      \
            Xcp_SendResult(ERR_SEQUENCE);                                                                                          \
            return;                                                                                                                \
        }                                                                                                                          \
    } while (0)

#define XCP_ASSERT_UNLOCKED(r)                                                                                                     \
    do {                                                                                                                           \
        if (Xcp_IsProtected((r))) {                                                                                                \
            Xcp_SendResult(ERR_ACCESS_LOCKED);                                                                                     \
            return;                                                                                                                \
        }                                                                                                                          \
    } while (0)

#if XCP_ENABLE_CHECK_MEMORY_ACCESS == XCP_ON
    #define XCP_CHECK_MEMORY_ACCESS(m, l, a, p)                                                                                    \
        do {                                                                                                                       \
            if (!Xcp_HookFunction_CheckMemoryAccess((m), (l), (a), (p))) {                                                         \
                Xcp_SendResult(ERR_ACCESS_DENIED);                                                                                 \
                return;                                                                                                            \
            }                                                                                                                      \
        } while (0)
#else
    #define XCP_CHECK_MEMORY_ACCESS(m, l, a, p)
#endif /* XCP_ENABLE_CHECK_MEMORY_ACCESS */

/*
** Local Function Prototypes.
*/
bool Xcp_MapMemory(Xcp_MtaType *dst, Xcp_MtaType const *src);

XCP_STATIC

void Xcp_Download_Copy(Xcp_PointerSizeType address, uint8_t ext, uint32_t len);

XCP_STATIC

void Xcp_PositiveResponse(void);

XCP_STATIC

void Xcp_ErrorResponse(uint8_t errorCode);

XCP_STATIC

void Xcp_BusyResponse(void);

#if (XCP_ENABLE_SERVICE_REQUEST_API == XCP_ON) || (XCP_ENABLE_EVENT_PACKET_API)

XCP_STATIC

void Xcp_SendSpecialPacket(uint8_t packetType, uint8_t code, uint8_t const * const data, uint8_t dataLength);

#endif

XCP_STATIC bool Xcp_IsProtected(uint8_t resource);

XCP_STATIC

void Xcp_DefaultResourceProtection(void);

#if XCP_ENABLE_SLAVE_BLOCKMODE == XCP_ON
XCP_STATIC bool Xcp_SlaveBlockTransferIsActive(void);

XCP_STATIC

void Xcp_SlaveBlockTransferSetActive(bool onOff);
#endif /* XCP_ENABLE_SLAVE_BLOCKMODE */

XCP_STATIC

void Xcp_SendResult(Xcp_ReturnType result);

XCP_STATIC

void Xcp_CommandNotImplemented_Res(Xcp_PduType const * const pdu);

XCP_STATIC

void Xcp_Connect_Res(Xcp_PduType const * const pdu);

XCP_STATIC

void Xcp_Disconnect_Res(Xcp_PduType const * const pdu);

XCP_STATIC

void Xcp_GetStatus_Res(Xcp_PduType const * const pdu);

XCP_STATIC

void Xcp_Synch_Res(Xcp_PduType const * const pdu);

#if XCP_ENABLE_GET_COMM_MODE_INFO == XCP_ON

XCP_STATIC

void Xcp_GetCommModeInfo_Res(Xcp_PduType const * const pdu);

#endif /* XCP_ENABLE_GET_COMM_MODE_INFO */
#if XCP_ENABLE_GET_ID == XCP_ON

XCP_STATIC

void Xcp_GetId_Res(Xcp_PduType const * const pdu);

#endif /* XCP_ENABLE_GET_ID */
#if XCP_ENABLE_SET_REQUEST == XCP_ON
XCP_STATIC

void Xcp_SetRequest_Res(Xcp_PduType const * const pdu);
#endif /* XCP_ENABLE_SET_REQUEST */
#if XCP_ENABLE_GET_SEED == XCP_ON
XCP_STATIC

void Xcp_GetSeed_Res(Xcp_PduType const * const pdu);
#endif /* XCP_ENABLE_GET_SEED */
#if XCP_ENABLE_UNLOCK == XCP_ON
XCP_STATIC

void Xcp_Unlock_Res(Xcp_PduType const * const pdu);
#endif /* XCP_ENABLE_UNLOCK */
#if XCP_ENABLE_SET_MTA == XCP_ON

XCP_STATIC

void Xcp_SetMta_Res(Xcp_PduType const * const pdu);

#endif /* XCP_ENABLE_SET_MTA */
#if XCP_ENABLE_UPLOAD == XCP_ON

XCP_STATIC

void Xcp_Upload_Res(Xcp_PduType const * const pdu);

#endif
#if XCP_ENABLE_SHORT_UPLOAD == XCP_ON

XCP_STATIC

void Xcp_ShortUpload_Res(Xcp_PduType const * const pdu);

#endif /* XCP_ENABLE_SHORT_UPLOAD */
#if XCP_ENABLE_BUILD_CHECKSUM == XCP_ON

XCP_STATIC

void Xcp_BuildChecksum_Res(Xcp_PduType const * const pdu);

#endif
#if XCP_ENABLE_TRANSPORT_LAYER_CMD == XCP_ON
XCP_STATIC

void Xcp_TransportLayerCmd_Res(Xcp_PduType const * const pdu);
#endif /* XCP_ENABLE_TRANSPORT_LAYER_CMD */
#if XCP_ENABLE_USER_CMD == XCP_ON
XCP_STATIC

void Xcp_UserCmd_Res(Xcp_PduType const * const pdu);
#endif /* XCP_ENABLE_USER_CMD */

#if XCP_ENABLE_CAL_COMMANDS == XCP_ON

XCP_STATIC

void Xcp_Download_Res(Xcp_PduType const * const pdu);

    #if XCP_ENABLE_DOWNLOAD_NEXT == XCP_ON
XCP_STATIC

void Xcp_DownloadNext_Res(Xcp_PduType const * const pdu);
    #endif /* XCP_ENABLE_DOWNLOAD_NEXT */
    #if XCP_ENABLE_DOWNLOAD_MAX == XCP_ON

XCP_STATIC

void Xcp_DownloadMax_Res(Xcp_PduType const * const pdu);

    #endif /* XCP_ENABLE_DOWNLOAD_MAX */
    #if XCP_ENABLE_SHORT_DOWNLOAD == XCP_ON

XCP_STATIC

void Xcp_ShortDownload_Res(Xcp_PduType const * const pdu);

    #endif /* XCP_ENABLE_SHORT_DOWNLOAD */
    #if XCP_ENABLE_MODIFY_BITS == XCP_ON

XCP_STATIC

void Xcp_ModifyBits_Res(Xcp_PduType const * const pdu);

    #endif /* XCP_ENABLE_MODIFY_BITS */

XCP_STATIC

void Xcp_SetCalPage_Res(Xcp_PduType const * const pdu);

XCP_STATIC

void Xcp_GetCalPage_Res(Xcp_PduType const * const pdu);

#endif /* XCP_ENABLE_CAL_COMMANDS */

#if XCP_ENABLE_GET_VERSION == XCP_ON
XCP_STATIC

void Xcp_GetVersion_Res(Xcp_PduType const * const pdu);
#endif /* XCP_ENABLE_GET_VERSION */

#if (XCP_ENABLE_DAQ_COMMANDS == XCP_ON) && (XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON)
XCP_STATIC void Xcp_SetDaqPackedMode_Res(Xcp_PduType const * const pdu);

XCP_STATIC void Xcp_GetDaqPackedMode_Res(Xcp_PduType const * const pdu);
#endif /* XCP_DAQ_ENABLE_PACKED_MODE */

#if XCP_ENABLE_LEVEL1_COMMANDS == XCP_ON
XCP_STATIC

void Xcp_Level1Command_Res(Xcp_PduType const * const pdu);
#endif /* XCP_ENABLE_LEVEL1_COMMANDS */

#if XCP_ENABLE_PAG_COMMANDS == XCP_ON
    #if XCP_ENABLE_GET_PAG_PROCESSOR_INFO == XCP_ON
XCP_STATIC

void Xcp_GetPagProcessorInfo_Res(Xcp_PduType const * const pdu);
    #endif /* XCP_ENABLE_GET_PAG_PROCESSOR_INFO */
    #if XCP_ENABLE_GET_SEGMENT_INFO == XCP_ON
XCP_STATIC

void Xcp_GetSegmentInfo_Res(Xcp_PduType const * const pdu);
    #endif /* XCP_ENABLE_GET_SEGMENT_INFO */
    #if XCP_ENABLE_GET_PAGE_INFO == XCP_ON
XCP_STATIC

void Xcp_GetPageInfo_Res(Xcp_PduType const * const pdu);
    #endif
    #if XCP_ENABLE_SET_SEGMENT_MODE == XCP_ON
XCP_STATIC

void Xcp_SetSegmentMode_Res(Xcp_PduType const * const pdu);
    #endif /* XCP_ENABLE_SET_SEGMENT_MODE */
    #if XCP_ENABLE_GET_SEGMENT_MODE == XCP_ON
XCP_STATIC

void Xcp_GetSegmentMode_Res(Xcp_PduType const * const pdu);
    #endif /* XCP_ENABLE_GET_SEGMENT_MODE */
    #if XCP_ENABLE_COPY_CAL_PAGE
XCP_STATIC void Xcp_CopyCalPage_Res(Xcp_PduType const * const pdu);
    #endif /* XCP_ENABLE_COPY_CAL_PAGE */
#endif     /* XCP_ENABLE_PAG_COMMANDS */

#if XCP_ENABLE_DAQ_COMMANDS == XCP_ON

XCP_STATIC

void Xcp_ClearDaqList_Res(Xcp_PduType const * const pdu);

XCP_STATIC

void Xcp_SetDaqPtr_Res(Xcp_PduType const * const pdu);

XCP_STATIC

void Xcp_WriteDaq_Res(Xcp_PduType const * const pdu);

    #if XCP_ENABLE_SET_DAQ_LIST_MODE == XCP_ON
XCP_STATIC void Xcp_SetDaqListMode_Res(Xcp_PduType const * const pdu);
    #endif /* XCP_ENABLE_SET_DAQ_LIST_MODE */

    #if XCP_ENABLE_GET_DAQ_LIST_MODE == XCP_ON
XCP_STATIC void Xcp_GetDaqListMode_Res(Xcp_PduType const * const pdu);
    #endif /* XCP_ENABLE_GET_DAQ_LIST_MODE */

XCP_STATIC

void Xcp_StartStopDaqList_Res(Xcp_PduType const * const pdu);

XCP_STATIC

void Xcp_StartStopSynch_Res(Xcp_PduType const * const pdu);

    #if XCP_ENABLE_GET_DAQ_CLOCK == XCP_ON

XCP_STATIC

void Xcp_GetDaqClock_Res(Xcp_PduType const * const pdu);

    #endif /* XCP_ENABLE_GET_DAQ_CLOCK */

    #if defined(XCP_ENABLE_TIME_CORRELATION) && (XCP_ENABLE_TIME_CORRELATION == XCP_ON)
XCP_STATIC void Xcp_TimeCorrelationProperties_Res(Xcp_PduType const * const pdu);
    #endif /* XCP_ENABLE_TIME_CORRELATION */

    #if XCP_ENABLE_READ_DAQ == XCP_ON
XCP_STATIC

void Xcp_ReadDaq_Res(Xcp_PduType const * const pdu);
    #endif /* XCP_ENABLE_READ_DAQ */
    #if XCP_ENABLE_GET_DAQ_PROCESSOR_INFO == XCP_ON

XCP_STATIC

void Xcp_GetDaqProcessorInfo_Res(Xcp_PduType const * const pdu);

    #endif /* XCP_ENABLE_GET_DAQ_PROCESSOR_INFO */
    #if XCP_ENABLE_GET_DAQ_RESOLUTION_INFO == XCP_ON

XCP_STATIC

void Xcp_GetDaqResolutionInfo_Res(Xcp_PduType const * const pdu);

    #endif /* XCP_ENABLE_GET_DAQ_RESOLUTION_INFO */
    #if XCP_ENABLE_GET_DAQ_LIST_INFO == XCP_ON

XCP_STATIC

void Xcp_GetDaqListInfo_Res(Xcp_PduType const * const pdu);

    #endif /* XCP_ENABLE_GET_DAQ_LIST_INFO */
    #if XCP_ENABLE_GET_DAQ_EVENT_INFO == XCP_ON

XCP_STATIC

void Xcp_GetDaqEventInfo_Res(Xcp_PduType const * const pdu);

    #endif /* XCP_ENABLE_GET_DAQ_EVENT_INFO */
    #if XCP_ENABLE_FREE_DAQ == XCP_ON

XCP_STATIC

void Xcp_FreeDaq_Res(Xcp_PduType const * const pdu);

    #endif /* XCP_ENABLE_FREE_DAQ */
    #if XCP_ENABLE_ALLOC_DAQ == XCP_ON

XCP_STATIC

void Xcp_AllocDaq_Res(Xcp_PduType const * const pdu);

    #endif /* XCP_ENABLE_ALLOC_DAQ */
    #if XCP_ENABLE_ALLOC_ODT == XCP_ON

XCP_STATIC

void Xcp_AllocOdt_Res(Xcp_PduType const * const pdu);

    #endif /* XCP_ENABLE_ALLOC_ODT */
    #if XCP_ENABLE_ALLOC_ODT_ENTRY == XCP_ON

XCP_STATIC

void Xcp_AllocOdtEntry_Res(Xcp_PduType const * const pdu);

    #endif /* XCP_ENABLE_ALLOC_ODT_ENTRY */
    #if XCP_ENABLE_WRITE_DAQ_MULTIPLE == XCP_ON
XCP_STATIC

void Xcp_WriteDaqMultiple_Res(Xcp_PduType const * const pdu);
    #endif /* XCP_ENABLE_WRITE_DAQ_MULTIPLE */
#endif     /* XCP_ENABLE_DAQ_COMMANDS */

#if XCP_ENABLE_PGM_COMMANDS == XCP_ON

XCP_STATIC

void Xcp_ProgramStart_Res(Xcp_PduType const * const pdu);

XCP_STATIC

void Xcp_ProgramClear_Res(Xcp_PduType const * const pdu);

XCP_STATIC

void Xcp_Program_Res(Xcp_PduType const * const pdu);

XCP_STATIC

void Xcp_ProgramReset_Res(Xcp_PduType const * const pdu);

    #if XCP_ENABLE_GET_PGM_PROCESSOR_INFO == XCP_ON

XCP_STATIC

void Xcp_GetPgmProcessorInfo_Res(Xcp_PduType const * const pdu);

    #endif /* XCP_ENABLE_GET_PGM_PROCESSOR_INFO */
    #if XCP_ENABLE_GET_SECTOR_INFO == XCP_ON

XCP_STATIC

void Xcp_GetSectorInfo_Res(Xcp_PduType const * const pdu);

    #endif /* XCP_ENABLE_GET_SECTOR_INFO */
    #if XCP_ENABLE_PROGRAM_PREPARE == XCP_ON

XCP_STATIC

void Xcp_ProgramPrepare_Res(Xcp_PduType const * const pdu);

    #endif /* XCP_ENABLE_PROGRAM_PREPARE */
    #if XCP_ENABLE_PROGRAM_FORMAT == XCP_ON
XCP_STATIC

void Xcp_ProgramFormat_Res(Xcp_PduType const * const pdu);
    #endif /* XCP_ENABLE_PROGRAM_FORMAT */
    #if XCP_ENABLE_PROGRAM_NEXT == XCP_ON
XCP_STATIC

void Xcp_ProgramNext_Res(Xcp_PduType const * const pdu);
    #endif /* XCP_ENABLE_PROGRAM_NEXT */
    #if XCP_ENABLE_PROGRAM_MAX == XCP_ON
XCP_STATIC

void Xcp_ProgramMax_Res(Xcp_PduType const * const pdu);
    #endif /* XCP_ENABLE_PROGRAM_MAX */
    #if XCP_ENABLE_PROGRAM_VERIFY == XCP_ON
XCP_STATIC

void Xcp_ProgramVerify_Res(Xcp_PduType const * const pdu);
    #endif /* XCP_ENABLE_PROGRAM_VERIFY */
#endif     /* XCP_ENABLE_PGM_COMMANDS */

/*
** Big, fat jump table.
*/

XCP_STATIC const Xcp_ServerCommandType Xcp_ServerCommands[] = {
/* lint -save -e632      Assignment to strong type 'Xcp_ServerCommandType'
 * considered harmless in this context. */
#if XCP_ENABLE_STD_COMMANDS == XCP_ON
    Xcp_Connect_Res,
    Xcp_Disconnect_Res,
    Xcp_GetStatus_Res,
    Xcp_Synch_Res,
    #if XCP_ENABLE_GET_COMM_MODE_INFO == XCP_ON
    Xcp_GetCommModeInfo_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_GET_ID == XCP_ON
    Xcp_GetId_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_SET_REQUEST == XCP_ON
    Xcp_SetRequest_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_GET_SEED == XCP_ON
    Xcp_GetSeed_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_UNLOCK == XCP_ON
    Xcp_Unlock_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_SET_MTA == XCP_ON
    Xcp_SetMta_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_UPLOAD == XCP_ON
    Xcp_Upload_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_SHORT_UPLOAD == XCP_ON
    Xcp_ShortUpload_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_BUILD_CHECKSUM == XCP_ON
    Xcp_BuildChecksum_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_TRANSPORT_LAYER_CMD == XCP_ON
    Xcp_TransportLayerCmd_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_USER_CMD == XCP_ON
    Xcp_UserCmd_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
#else
    Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res,
    Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res,
    Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res,
    Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res,
#endif

#if XCP_ENABLE_CAL_COMMANDS == XCP_ON
    Xcp_Download_Res,
    #if XCP_ENABLE_DOWNLOAD_NEXT == XCP_ON
    Xcp_DownloadNext_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_DOWNLOAD_MAX == XCP_ON
    Xcp_DownloadMax_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_SHORT_DOWNLOAD == XCP_ON
    Xcp_ShortDownload_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_MODIFY_BITS == XCP_ON
    Xcp_ModifyBits_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
#else
    Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res,
    Xcp_CommandNotImplemented_Res,
#endif

#if XCP_ENABLE_PAG_COMMANDS == XCP_ON
    Xcp_SetCalPage_Res,
    Xcp_GetCalPage_Res,
    #if XCP_ENABLE_GET_PAG_PROCESSOR_INFO == XCP_ON
    Xcp_GetPagProcessorInfo_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_GET_SEGMENT_INFO == XCP_ON
    Xcp_GetSegmentInfo_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_GET_PAGE_INFO == XCP_ON
    Xcp_GetPageInfo_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_SET_SEGMENT_MODE == XCP_ON
    Xcp_SetSegmentMode_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_GET_SEGMENT_MODE == XCP_ON
    Xcp_GetSegmentMode_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_COPY_CAL_PAGE == XCP_ON
    Xcp_CopyCalPage_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
#else
    Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res,
    Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res,
#endif

#if XCP_ENABLE_DAQ_COMMANDS == XCP_ON
    Xcp_ClearDaqList_Res,
    Xcp_SetDaqPtr_Res,
    Xcp_WriteDaq_Res,
    #if XCP_ENABLE_SET_DAQ_LIST_MODE == XCP_ON
    Xcp_SetDaqListMode_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_GET_DAQ_LIST_MODE == XCP_ON
    Xcp_GetDaqListMode_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    Xcp_StartStopDaqList_Res,
    Xcp_StartStopSynch_Res,
    #if XCP_ENABLE_GET_DAQ_CLOCK == XCP_ON
    Xcp_GetDaqClock_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_READ_DAQ == XCP_ON
    Xcp_ReadDaq_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_GET_DAQ_PROCESSOR_INFO == XCP_ON
    Xcp_GetDaqProcessorInfo_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_GET_DAQ_RESOLUTION_INFO == XCP_ON
    Xcp_GetDaqResolutionInfo_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_GET_DAQ_LIST_INFO == XCP_ON
    Xcp_GetDaqListInfo_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_GET_DAQ_EVENT_INFO == XCP_ON
    Xcp_GetDaqEventInfo_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_FREE_DAQ == XCP_ON
    Xcp_FreeDaq_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_ALLOC_DAQ == XCP_ON
    Xcp_AllocDaq_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_ALLOC_ODT == XCP_ON
    Xcp_AllocOdt_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_ALLOC_ODT_ENTRY == XCP_ON
    Xcp_AllocOdtEntry_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
#else
    Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res,
    Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res,
    Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res,
    Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res,
    Xcp_CommandNotImplemented_Res,
#endif

#if XCP_ENABLE_PGM_COMMANDS == XCP_ON
    Xcp_ProgramStart_Res,
    Xcp_ProgramClear_Res,
    Xcp_Program_Res,
    Xcp_ProgramReset_Res,
    #if XCP_ENABLE_GET_PGM_PROCESSOR_INFO == XCP_ON
    Xcp_GetPgmProcessorInfo_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_GET_SECTOR_INFO == XCP_ON
    Xcp_GetSectorInfo_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_PROGRAM_PREPARE == XCP_ON
    Xcp_ProgramPrepare_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_PROGRAM_FORMAT == XCP_ON
    Xcp_ProgramFormat_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_PROGRAM_NEXT == XCP_ON
    Xcp_ProgramNext_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_PROGRAM_MAX == XCP_ON
    Xcp_ProgramMax_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
    #if XCP_ENABLE_PROGRAM_VERIFY == XCP_ON
    Xcp_ProgramVerify_Res,
    #else
    Xcp_CommandNotImplemented_Res,
    #endif
#else
    Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res,
    Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res,
    Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res, Xcp_CommandNotImplemented_Res,
#endif
#if (XCP_ENABLE_DAQ_COMMANDS == XCP_ON) && (XCP_ENABLE_WRITE_DAQ_MULTIPLE == XCP_ON)
    Xcp_WriteDaqMultiple_Res,
#else
    Xcp_CommandNotImplemented_Res,
#endif
#if defined(XCP_ENABLE_TIME_CORRELATION) && (XCP_ENABLE_TIME_CORRELATION == XCP_ON)
    Xcp_TimeCorrelationProperties_Res,
#else
    Xcp_CommandNotImplemented_Res,
#endif
    Xcp_CommandNotImplemented_Res, /* 0xC5 */
    Xcp_CommandNotImplemented_Res, /* 0xC4 */
    Xcp_CommandNotImplemented_Res, /* 0xC3 */
    Xcp_CommandNotImplemented_Res, /* 0xC2 */
    Xcp_CommandNotImplemented_Res, /* 0xC1 */
#if XCP_ENABLE_LEVEL1_COMMANDS == XCP_ON
    Xcp_Level1Command_Res, /* 0xC0 */
#else
    Xcp_CommandNotImplemented_Res,
#endif /* XCP_ENABLE_LEVEL1_COMMANDS */
    /* lint -restore */
};

/*
**  Global Functions.
*/
void Xcp_Init(void) {
    XcpHw_Init();
    XcpUtl_MemSet(&Xcp_State, UINT8(0), (uint32_t)sizeof(Xcp_StateType));
    Xcp_State.busy = (bool)XCP_FALSE;

    Xcp_DefaultResourceProtection();

#if XCP_ENABLE_SLAVE_BLOCKMODE == XCP_ON
    Xcp_State.slaveBlockModeState.blockTransferActive = (bool)XCP_FALSE;
    Xcp_State.slaveBlockModeState.remaining           = UINT8(0);
#endif /* XCP_ENABLE_SLAVE_BLOCKMODE */
#if XCP_ENABLE_MASTER_BLOCKMODE == XCP_ON
    Xcp_State.masterBlockModeState.blockTransferActive = (bool)XCP_FALSE;
    Xcp_State.masterBlockModeState.remaining           = UINT8(0);
#endif /* XCP_ENABLE_MASTER_BLOCKMODE */
#if XCP_ENABLE_DAQ_COMMANDS == XCP_ON
    XcpDaq_Init();
#endif /* XCP_ENABLE_DAQ_COMMANDS */
#if XCP_ENABLE_PGM_COMMANDS == XCP_ON
    Xcp_State.pgmProcessor.state = XCP_PGM_STATE_UNINIT;
#endif /* ENABLE_PGM_COMMANDS */
#if XCP_TRANSPORT_LAYER_COUNTER_SIZE != 0
    Xcp_State.counter = (uint16_t)0;
#endif /* XCP_TRANSPORT_LAYER_COUNTER_SIZE */

#if XCP_ENABLE_STATISTICS == XCP_ON
    Xcp_State.statistics.crosBusy     = UINT32(0);
    Xcp_State.statistics.crosSend     = UINT32(0);
    Xcp_State.statistics.ctosReceived = UINT32(0);
#endif /* XCP_ENABLE_STATISTICS */
    XcpTl_Init();

#if XCP_ENABLE_RESUME_MODE == XCP_ON
    /* Startup state selection: RESUME only when a stored configuration
     * intended for RESUME mode exists (STATE-002/003). */
    XcpResume_Init();
    XcpSm_Init(XcpResume_IsResumeMode());
#else
    XcpSm_Init((bool)XCP_FALSE);
#endif /* XCP_ENABLE_RESUME_MODE */

#if defined(XCP_ENABLE_TIME_CORRELATION) && (XCP_ENABLE_TIME_CORRELATION == XCP_ON)
    XcpTimecorr_Init();
#endif /* XCP_ENABLE_TIME_CORRELATION */

#if (XCP_ENABLE_BUILD_CHECKSUM == XCP_ON) && (XCP_CHECKSUM_CHUNKED_CALCULATION == XCP_ON)
    Xcp_ChecksumInit();
#endif /* XCP_ENABLE_BUILD_CHECKSUM */
}

XCP_STATIC

void Xcp_DefaultResourceProtection(void) {
#if XCP_ENABLE_RESOURCE_PROTECTION == XCP_ON
    Xcp_State.resourceProtection = UINT8(0);
    Xcp_State.seedRequested      = UINT8(0);
    Xcp_State.seedLength         = UINT8(0);
    Xcp_State.seedOffset         = UINT8(0);
    #if (XCP_PROTECT_CAL == XCP_ON) || (XCP_PROTECT_PAG == XCP_ON)
    Xcp_State.resourceProtection |= XCP_RESOURCE_CAL_PAG;
    #endif /* XCP_PROTECT_CAL */
    #if XCP_PROTECT_DAQ == XCP_ON
    Xcp_State.resourceProtection |= XCP_RESOURCE_DAQ;
    #endif /* XCP_PROTECT_DAQ */
    #if XCP_PROTECT_STIM == XCP_ON
    Xcp_State.resourceProtection |= XCP_RESOURCE_STIM;
    #endif /* XCP_PROTECT_STIM */
    #if XCP_PROTECT_PGM == XCP_ON
    Xcp_State.resourceProtection |= XCP_RESOURCE_PGM;
    #endif /* XCP_PROTECT_PGM */
#endif     /* XCP_ENABLE_RESOURCE_PROTECTION */
}

void Xcp_Disconnect(void) {
    (void)XcpSm_Dispatch(XCP_SM_EVENT_DISCONNECT, XCP_SM_SEVERITY_INFORMATION);
    Xcp_State.connected = (bool)XCP_FALSE;
    XcpTl_ReleaseConnection();
    Xcp_DefaultResourceProtection();
#if XCP_ENABLE_RESUME_MODE == XCP_ON
    XcpResume_StopTransfer();
#endif
#if XCP_ENABLE_DAQ_COMMANDS == XCP_ON
    XcpDaq_Init();
#endif /* XCP_ENABLE_DAQ_COMMANDS */
}

void Xcp_MainFunction(void) {
#if XCP_ENABLE_SLAVE_BLOCKMODE == XCP_ON
    if (Xcp_SlaveBlockTransferIsActive()) {
        Xcp_UploadSingleBlock();
    }
#endif /* XCP_ENABLE_SLAVE_BLOCKMODE */

#if (XCP_ENABLE_BUILD_CHECKSUM == XCP_ON) && (XCP_CHECKSUM_CHUNKED_CALCULATION == XCP_ON)
    Xcp_ChecksumMainFunction();
#endif
    /* (XCP_ENABLE_BUILD_CHECKSUM) && (XCP_CHECKSUM_CHUNKED_CALCULATION ==                                                      \
         XCP_ON) */
    // XcpHw_Sleep(XCP_MAIN_FUNCTION_PERIOD);
}

void Xcp_SetMta(Xcp_MtaType mta) {
    Xcp_State.mta = mta;
}

XCP_STATIC bool Xcp_CalculateChecksumFromMta(Xcp_MtaType mta, uint32_t length, Xcp_ChecksumType *checksum) {
    uint8_t chunk[XCP_CHECKSUM_CHUNK_SIZE];
    bool    isFirstCall = XCP_TRUE;

    *checksum = (Xcp_ChecksumType)0;
    while (length > 0UL) {
        Xcp_MtaType mapped        = { 0 };
        uint32_t    currentLength = XCP_MIN(length, UINT32(XCP_CHECKSUM_CHUNK_SIZE));

#if XCP_ENABLE_CHECK_MEMORY_ACCESS == XCP_ON
        if (!Xcp_HookFunction_CheckMemoryAccess(mta, currentLength, XCP_MEM_ACCESS_READ, (bool)XCP_FALSE)) {
            return XCP_FALSE;
        }
#endif
        if (!Xcp_MapMemory(&mapped, &mta)) {
            return XCP_FALSE;
        }
        XcpUtl_MemCopy(chunk, (void const *)mapped.address, currentLength);
        *checksum   = Xcp_CalculateChecksum(chunk, currentLength, *checksum, isFirstCall);
        isFirstCall = XCP_FALSE;
        mta.address += currentLength;
        length -= currentLength;
    }
    return XCP_TRUE;
}

Xcp_MtaType Xcp_GetNonPagedAddress(void const * const ptr) {
    Xcp_MtaType mta;

    mta.ext     = (uint8_t)0;
    mta.address = (Xcp_PointerSizeType)ptr;
    return mta;
}

void Xcp_SendCto(void) {
#if XCP_TRANSPORT_LAYER_LENGTH_SIZE != 0
    const uint16_t len = Xcp_CtoOut.len;
#endif /* XCP_TRANSPORT_LAYER_LENGTH_SIZE */

#if XCP_TRANSPORT_LAYER_LENGTH_SIZE == 1
    Xcp_CtoOut.data[0] = XCP_LOBYTE(len);
#elif XCP_TRANSPORT_LAYER_LENGTH_SIZE == 2
    Xcp_CtoOut.data[0] = XCP_LOBYTE(len);
    Xcp_CtoOut.data[1] = XCP_HIBYTE(len);
#endif /* XCP_TRANSPORT_LAYER_LENGTH_SIZE */

#if XCP_TRANSPORT_LAYER_COUNTER_SIZE == 1
    Xcp_CtoOut.data[XCP_TRANSPORT_LAYER_LENGTH_SIZE] = XCP_LOBYTE(Xcp_State.counter);
    Xcp_State.counter++;
#elif XCP_TRANSPORT_LAYER_COUNTER_SIZE == 2
    Xcp_CtoOut.data[XCP_TRANSPORT_LAYER_LENGTH_SIZE]     = XCP_LOBYTE(Xcp_State.counter);
    Xcp_CtoOut.data[XCP_TRANSPORT_LAYER_LENGTH_SIZE + 1] = XCP_HIBYTE(Xcp_State.counter);
    Xcp_State.counter++;
#endif /* XCP_TRANSPORT_LAYER_COUNTER_SIZE */

#if XCP_ENABLE_STATISTICS == XCP_ON
    Xcp_State.statistics.crosSend++;
#endif /* XCP_ENABLE_STATISTICS */

    XcpTl_Send(Xcp_CtoOut.data, Xcp_CtoOut.len + (uint16_t)XCP_TRANSPORT_LAYER_BUFFER_OFFSET);
}

#if XCP_ENABLE_DAQ_COMMANDS == XCP_ON

    #if (XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN)
uint32_t Xcp_DtoCanId = 0;
    #endif

void Xcp_SendDto(void) {
    #if XCP_TRANSPORT_LAYER_LENGTH_SIZE != 0
    const uint16_t len = Xcp_DtoOut.len;
    #endif /* XCP_TRANSPORT_LAYER_LENGTH_SIZE */

    #if XCP_TRANSPORT_LAYER_LENGTH_SIZE == 1
    Xcp_DtoOut.data[0] = XCP_LOBYTE(len);
    #elif XCP_TRANSPORT_LAYER_LENGTH_SIZE == 2
    Xcp_DtoOut.data[0] = XCP_LOBYTE(len);
    Xcp_DtoOut.data[1] = XCP_HIBYTE(len);
    #endif /* XCP_TRANSPORT_LAYER_LENGTH_SIZE */

    #if XCP_TRANSPORT_LAYER_COUNTER_SIZE == 1
    Xcp_DtoOut.data[XCP_TRANSPORT_LAYER_LENGTH_SIZE] = XCP_LOBYTE(Xcp_State.counter);
    Xcp_State.counter++;
    #elif XCP_TRANSPORT_LAYER_COUNTER_SIZE == 2
    Xcp_DtoOut.data[XCP_TRANSPORT_LAYER_LENGTH_SIZE]     = XCP_LOBYTE(Xcp_State.counter);
    Xcp_DtoOut.data[XCP_TRANSPORT_LAYER_LENGTH_SIZE + 1] = XCP_HIBYTE(Xcp_State.counter);
    Xcp_State.counter++;
    #endif /* XCP_TRANSPORT_LAYER_COUNTER_SIZE */

    #if XCP_ENABLE_STATISTICS == XCP_ON
    Xcp_State.statistics.crosSend++;
    #endif /* XCP_ENABLE_STATISTICS */

    XcpTl_Send(Xcp_DtoOut.data, Xcp_DtoOut.len + (uint16_t)XCP_TRANSPORT_LAYER_BUFFER_OFFSET);
}

uint8_t *Xcp_GetDtoOutPtr(void) {
    return &(Xcp_DtoOut.data[XCP_TRANSPORT_LAYER_BUFFER_OFFSET]);
}

void Xcp_SetDtoOutLen(uint16_t len) {
    Xcp_DtoOut.len = len;
}

#endif /* XCP_ENABLE_DAQ_COMMANDS */

uint8_t *Xcp_GetCtoOutPtr(void) {
    return &(Xcp_CtoOut.data[XCP_TRANSPORT_LAYER_BUFFER_OFFSET]);
}

void Xcp_SetCtoOutLen(uint16_t len) {
    Xcp_CtoOut.len = len;
}

void Xcp_Send8(uint8_t len, uint8_t b0, uint8_t b1, uint8_t b2, uint8_t b3, uint8_t b4, uint8_t b5, uint8_t b6, uint8_t b7) {
    uint8_t *dataOut = Xcp_GetCtoOutPtr();

#if XCP_ON_CAN_MAX_DLC_REQUIRED == XCP_ON
    len = XCP_MAX_CTO;
#endif /* XCP_ON_CAN_MAX_DLC_REQUIRED */

    Xcp_SetCtoOutLen(UINT16(len));

    /* MISRA 2004 violation Rule 15.2               */
    /* Controlled fall-through (copy optimization)  */
    switch (len) {
        case 8:
            dataOut[7] = b7;
        /*lint -fallthrough */
        //[[fallthrough]];
        case 7:
            dataOut[6] = b6;
        /*lint -fallthrough */
        //[[fallthrough]];
        case 6:
            dataOut[5] = b5;
        /*lint -fallthrough */
        //[[fallthrough]];
        case 5:
            dataOut[4] = b4;
        /*lint -fallthrough */
        //[[fallthrough]];
        case 4:
            dataOut[3] = b3;
        /*lint -fallthrough */
        //[[fallthrough]];
        case 3:
            dataOut[2] = b2;
        /*lint -fallthrough */
        //[[fallthrough]];
        case 2:
            dataOut[1] = b1;
        /*lint -fallthrough */
        //[[fallthrough]];
        case 1:
            dataOut[0] = b0;
            break;
        default:
            break;
    }

    Xcp_SendCto();
}

#if XCP_ENABLE_SLAVE_BLOCKMODE == XCP_ON
XCP_STATIC bool Xcp_SlaveBlockTransferIsActive(void) {
    return Xcp_State.slaveBlockModeState.blockTransferActive;
}

XCP_STATIC

void Xcp_SlaveBlockTransferSetActive(bool onOff) {
    XCP_ENTER_CRITICAL();
    Xcp_SetBusy(onOff); /* Active slave block-mode also means command processor is
                           busy. */
    Xcp_State.slaveBlockModeState.blockTransferActive = onOff;
    XCP_LEAVE_CRITICAL();
}

void Xcp_UploadSingleBlock(void) {
    uint8_t    *dataOut = XCP_NULL;
    uint8_t     length  = UINT8(0x00);
    Xcp_MtaType dst     = { 0, 0 };

    if (!Xcp_SlaveBlockTransferIsActive()) {
        return;
    }
    dataOut     = Xcp_GetCtoOutPtr();
    dataOut[0]  = (uint8_t)ERR_SUCCESS;
    dst.address = (Xcp_PointerSizeType)(dataOut + 1);
    dst.ext     = (uint8_t)0;

    if (Xcp_State.slaveBlockModeState.remaining <= (XCP_MAX_CTO - 1)) {
        length = Xcp_State.slaveBlockModeState.remaining;

    #if XCP_ON_CAN_MAX_DLC_REQUIRED == XCP_ON
        Xcp_SetCtoOutLen(UINT16(XCP_MAX_CTO));
    #else
        Xcp_SetCtoOutLen(length + UINT16(1));
    #endif /* XCP_ON_CAN_MAX_DLC_REQUIRED */

        // printf("PART BLOCK: %08x LEN% 02x\n", Xcp_State.mta.address, length);
        Xcp_CopyMemory(dst, Xcp_State.mta, (uint32_t)length);
        XCP_INCREMENT_MTA(length);
        Xcp_State.slaveBlockModeState.remaining -= length;
    } else {
        Xcp_SetCtoOutLen(UINT16(XCP_MAX_CTO));
        // printf("FULL BLOCK: %08x\n", Xcp_State.mta.address);
        Xcp_CopyMemory(dst, Xcp_State.mta, (uint32_t)(XCP_MAX_CTO - 1));
        XCP_INCREMENT_MTA((XCP_MAX_CTO - 1));
        Xcp_State.slaveBlockModeState.remaining -= (XCP_MAX_CTO - 1);
    }

    Xcp_SendCto();
    if (Xcp_State.slaveBlockModeState.remaining == UINT8(0)) {
        Xcp_SlaveBlockTransferSetActive((bool)XCP_FALSE);
        // printf("FINISHED.\n");
        // printf("----------------------------------------\n");
    }
}
#endif /* XCP_ENABLE_SLAVE_BLOCKMODE */

XCP_STATIC

void Xcp_Upload(uint8_t len) {
    uint8_t *dataOut = Xcp_GetCtoOutPtr();
#if XCP_ENABLE_SLAVE_BLOCKMODE == XCP_OFF
    Xcp_MtaType dst = { 0 };
    dataOut[0]      = (uint8_t)ERR_SUCCESS;
    dst.address     = (Xcp_PointerSizeType)(dataOut + 1);
    dst.ext         = (uint8_t)0;

    Xcp_CopyMemory(dst, Xcp_State.mta, (uint32_t)len);
    XCP_INCREMENT_MTA(len);
    #if XCP_ON_CAN_MAX_DLC_REQUIRED == XCP_ON
    Xcp_SetCtoOutLen(UINT16(XCP_MAX_CTO));
    #else
    Xcp_SetCtoOutLen(len + UINT16(1));
    #endif /* XCP_ON_CAN_MAX_DLC_REQUIRED */
    Xcp_SendCto();
#else
    Xcp_State.slaveBlockModeState.remaining = len;

    // printf("----------------------------------------\n");
    Xcp_SlaveBlockTransferSetActive((bool)XCP_TRUE);
    Xcp_UploadSingleBlock();
#endif /* XCP_ENABLE_SLAVE_BLOCKMODE */
}

XCP_STATIC uint16_t Xcp_GetCommandMinLength(uint8_t cmd) {
    switch (cmd) {
        case XCP_CONNECT:
            return UINT16(2);
        case XCP_GET_ID:
            return UINT16(2);
        case XCP_SET_REQUEST:
            return UINT16(4);
        case XCP_GET_SEED:
            return UINT16(3);
        case XCP_TRANSPORT_LAYER_CMD:
            return UINT16(2);
        case XCP_SET_MTA:
        case XCP_SHORT_UPLOAD:
        case XCP_BUILD_CHECKSUM:
        case XCP_SHORT_DOWNLOAD:
        case XCP_PROGRAM_CLEAR:
            return UINT16(8);
        case XCP_UPLOAD:
        case XCP_UNLOCK:
        case XCP_DOWNLOAD:
        case XCP_DOWNLOAD_NEXT:
        case XCP_PROGRAM:
            return UINT16(2);
        case XCP_DOWNLOAD_MAX:
            return UINT16(XCP_MAX_CTO);
        case WRITE_DAQ_MULTIPLE:
            return UINT16(2);
        case XCP_MODIFY_BITS:
            return UINT16(6);
        case XCP_SET_CAL_PAGE:
            return UINT16(4);
        case XCP_GET_CAL_PAGE:
        case XCP_GET_SEGMENT_MODE:
        case XCP_SET_SEGMENT_MODE:
            return UINT16(3);
        case XCP_GET_SEGMENT_INFO:
        case XCP_GET_PAGE_INFO:
        case XCP_GET_DAQ_LIST_INFO:
        case XCP_GET_DAQ_EVENT_INFO:
        case XCP_CLEAR_DAQ_LIST:
        case XCP_ALLOC_DAQ:
        case XCP_GET_DAQ_LIST_MODE:
        case XCP_START_STOP_DAQ_LIST:
            return UINT16(4);
        case XCP_COPY_CAL_PAGE:
            return UINT16(5);
        case XCP_SET_DAQ_PTR:
        case XCP_ALLOC_ODT_ENTRY:
            return UINT16(6);
        case XCP_WRITE_DAQ:
        case XCP_SET_DAQ_LIST_MODE:
            return UINT16(8);
        case XCP_ALLOC_ODT:
            return UINT16(5);
        case XCP_START_STOP_SYNCH:
            return UINT16(2);
        case XCP_PROGRAM_PREPARE:
            return UINT16(4);
        case XCP_GET_SECTOR_INFO:
            return UINT16(3);
        case XCP_PROGRAM_FORMAT:
            return UINT16(5);
        case XCP_TIME_CORRELATION_PROPERTIES:
            return UINT16(6);
        case XCP_LEVEL1_COMMAND:
            return UINT16(2);
        default:
            return UINT16(1);
    }
}

XCP_STATIC bool Xcp_IsCtoLengthValid(Xcp_PduType const * const pdu) {
    uint32_t requiredLength = 0;
    uint8_t  cmd            = 0;

    if ((pdu == XCP_NULL) || (pdu->data == XCP_NULL) || (pdu->len == UINT16(0)) || (pdu->len > XCP_MAX_CTO)) {
        return false;
    }

    cmd            = pdu->data[0];
    requiredLength = Xcp_GetCommandMinLength(cmd);
    if (pdu->len < requiredLength) {
        return false;
    }

    switch (cmd) {
        case XCP_UNLOCK:
        case XCP_DOWNLOAD:
        case XCP_DOWNLOAD_NEXT:
        case XCP_PROGRAM:
            requiredLength = UINT32(2) + (uint32_t)pdu->data[1];
#if XCP_ENABLE_MASTER_BLOCKMODE == XCP_ON
            if ((cmd == XCP_DOWNLOAD) || (cmd == XCP_DOWNLOAD_NEXT)) {
                requiredLength = UINT32(2) + XCP_MIN((uint32_t)pdu->data[1], (uint32_t)XCP_DOWNLOAD_PAYLOAD_LENGTH);
            }
#endif
            break;
        case XCP_SHORT_DOWNLOAD:
            requiredLength = UINT32(8) + (uint32_t)pdu->data[1];
            break;
        case WRITE_DAQ_MULTIPLE:
            requiredLength = UINT32(2) + ((uint32_t)pdu->data[1] * UINT32(8));
            if (requiredLength > XCP_MAX_CTO) {
                return false;
            }
            break;
        case XCP_LEVEL1_COMMAND:
            if (pdu->data[1] == XCP_SET_DAQ_PACKED_MODE) {
                requiredLength = UINT32(8);
            } else if (pdu->data[1] == XCP_GET_DAQ_PACKED_MODE) {
                requiredLength = UINT32(4);
            }
            break;
        case XCP_TRANSPORT_LAYER_CMD:
            if (pdu->data[1] == UINT8(0xFA)) {
                requiredLength = UINT32(5);
            }
            break;
        default:
            break;
    }

    return pdu->len >= requiredLength;
}

/**
 * Entry point, needs to be "wired" to CAN-Rx interrupt.
 *
 * @param pdu
 */

void Xcp_DispatchCommand(Xcp_PduType const * const pdu) {
    uint8_t cmd = 0;

    if (!Xcp_IsCtoLengthValid(pdu)) {
        Xcp_ErrorResponse(UINT8(ERR_CMD_SYNTAX));
        return;
    }

    cmd = pdu->data[0];
    // DBG_TRACE("<- ");

    if (XcpSm_GetState() == XCP_SM_CONNECTED) {
        /*DBG_PRINT2("CMD: [%02X]\n\r", cmd); */

        if (Xcp_IsBusy()) {
            Xcp_BusyResponse();
            return;
        } else {
#if XCP_ENABLE_STATISTICS == XCP_ON
            Xcp_State.statistics.ctosReceived++;
#endif /* XCP_ENABLE_STATISTICS */
            if (cmd < 0xc0) {
                Xcp_CommandNotImplemented_Res(pdu);
            } else {
                Xcp_ServerCommands[UINT8(0xff) - cmd](pdu);
            }
        }
    } else {
        /* DISCONNECTED or RESUME: the slave ignores all ordinary commands
         * except CONNECT (STATE-004/007). Transport-specific exceptions
         * (e.g. GET_SLAVE_ID on XCP on CAN/Ethernet) belong to the
         * transport boundary, not to this dispatcher. */
#if XCP_ENABLE_STATISTICS == XCP_ON
        Xcp_State.statistics.ctosReceived++;
#endif /* XCP_ENABLE_STATISTICS */
        if (pdu->data[0] == UINT8(XCP_CONNECT)) {
            Xcp_Connect_Res(pdu);
        } else {
        }
    }
#if defined(_MSC_VER)
    fflush(stdout);
#endif
}

void Xcp_SetSendCallout(Xcp_SendCalloutType callout) {
    Xcp_SendCallout = callout;
}

/*
**
** Global Helper Functions.
**
** Note: These functions are only useful for unit-testing and debugging.
**
*/
Xcp_ConnectionStateType Xcp_GetConnectionState(void) {
    Xcp_ConnectionStateType connectionState;

    switch (XcpSm_GetState()) {
        case XCP_SM_CONNECTED:
            connectionState = XCP_CONNECTED;
            break;
        case XCP_SM_RESUME:
            connectionState = XCP_RESUME;
            break;
        case XCP_SM_DISCONNECTED:
        default:
            connectionState = XCP_DISCONNECTED;
            break;
    }
    return connectionState;
}

uint8_t Xcp_GetResourceMask(void) {
    uint8_t resource = UINT8(0x00);

#if XCP_ENABLE_PGM_COMMANDS == XCP_ON
    resource |= XCP_RESOURCE_PGM;
#endif /* XCP_ENABLE_PGM_COMMANDS */
#if XCP_ENABLE_DAQ_COMMANDS == XCP_ON
    resource |= XCP_RESOURCE_DAQ;
#endif /* XCP_ENABLE_DAQ_COMMANDS */
#if (XCP_ENABLE_CAL_COMMANDS == XCP_ON) || (XCP_ENABLE_PAG_COMMANDS == XCP_ON)
    resource |= XCP_RESOURCE_CAL_PAG;
#endif
#if XCP_ENABLE_STIM == XCP_ON
    resource |= XCP_RESOURCE_STIM;
#endif /* XCP_ENABLE_STIM */

    return resource;
}

/*
**
** Local Functions.
**
*/
XCP_STATIC

void Xcp_CommandNotImplemented_Res(Xcp_PduType const * const pdu) {
    DBG_TRACE("Command not implemented [%02X].\n\r", pdu->data[0]);
    Xcp_ErrorResponse(UINT8(ERR_CMD_UNKNOWN));
}

#if XCP_ENABLE_LEVEL1_COMMANDS == XCP_ON
XCP_STATIC

void Xcp_Level1Command_Res(Xcp_PduType const * const pdu) {
    const uint8_t level1Cmd = pdu->data[1];
    switch (level1Cmd) {
    #if XCP_ENABLE_GET_VERSION == XCP_ON
        case XCP_GET_VERSION:
            Xcp_GetVersion_Res(pdu);
            break;
    #endif /* XCP_ENABLE_GET_VERSION */
    #if (XCP_ENABLE_DAQ_COMMANDS == XCP_ON) && (XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON)
        case XCP_SET_DAQ_PACKED_MODE:
            Xcp_SetDaqPackedMode_Res(pdu);
            break;
        case XCP_GET_DAQ_PACKED_MODE:
            Xcp_GetDaqPackedMode_Res(pdu);
            break;
    #endif /* XCP_DAQ_ENABLE_PACKED_MODE */
        default:
            Xcp_CommandNotImplemented_Res(pdu);
            break;
    }
}
#endif /* XCP_ENABLE_LEVEL1_COMMANDS */

#if XCP_ENABLE_GET_VERSION == XCP_ON
XCP_STATIC

void Xcp_GetVersion_Res(Xcp_PduType const * const pdu) {
    DBG_TRACE("GET_VERSION\n\r");
    Xcp_Send8(
        UINT8(6), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(0), /* Reserved */
        UINT8(XCP_PROTOCOL_VERSION_MAJOR), UINT8(XCP_PROTOCOL_VERSION_MINOR), UINT8(XCP_TRANSPORT_LAYER_VERSION_MAJOR),
        UINT8(XCP_TRANSPORT_LAYER_VERSION_MINOR), UINT8(0), UINT8(0)
    );
}
#endif /* XCP_ENABLE_GET_VERSION */

#if (XCP_ENABLE_DAQ_COMMANDS == XCP_ON) && (XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON)

XCP_STATIC void Xcp_SetDaqPackedMode_Res(Xcp_PduType const * const pdu) {
    const XcpDaq_ListIntegerType daqListNumber = (XcpDaq_ListIntegerType)Xcp_GetWord(pdu, UINT8(2));
    const uint8_t                packedMode    = Xcp_GetByte(pdu, UINT8(4));
    const uint8_t                tsMode        = Xcp_GetByte(pdu, UINT8(5));
    const uint16_t               sampleCount   = Xcp_GetWord(pdu, UINT8(6));

    DBG_TRACE("SET_DAQ_PACKED_MODE [daq: %u mode: %u ts: 0x%02X samples: %u]\n\r", daqListNumber, packedMode, tsMode, sampleCount);

    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);
    XCP_ASSERT_DAQ_STOPPED();

    if (daqListNumber >= XcpDaq_GetListCount()) {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    }
    if (packedMode > XCP_DAQ_PACKED_MODE_EVENT_GROUPED) {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    }
    if (packedMode != XCP_DAQ_PACKED_MODE_NOT_PACKED) {
    #if XCP_DAQ_ENABLE_TIMESTAMPING == XCP_OFF
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    #else
        if ((tsMode > XCP_DAQ_PACKED_TIMESTAMP_FIRST_SAMPLE) || (sampleCount == UINT16(0)) ||
            (sampleCount > UINT16(XCP_DAQ_PACKED_MAX_SAMPLE_COUNT))) {
            Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
            return;
        }
    #endif
    }

    XcpDaq_SetPackedMode(daqListNumber, packedMode, tsMode, sampleCount);
    Xcp_PositiveResponse();
}

XCP_STATIC void Xcp_GetDaqPackedMode_Res(Xcp_PduType const * const pdu) {
    const XcpDaq_ListIntegerType daqListNumber = (XcpDaq_ListIntegerType)Xcp_GetWord(pdu, UINT8(2));
    uint8_t                      packedMode    = UINT8(0);
    uint8_t                      tsMode        = UINT8(0);
    uint16_t                     sampleCount   = UINT16(0);
    uint8_t                     *dataOut       = XCP_NULL;

    DBG_TRACE("GET_DAQ_PACKED_MODE [daq: %u]\n\r", daqListNumber);

    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);

    if (daqListNumber >= XcpDaq_GetListCount()) {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    }

    XcpDaq_GetPackedMode(daqListNumber, &packedMode, &tsMode, &sampleCount);

    /* Response: [0xFF][packed_mode][ts_mode][sample_count] */
    dataOut = Xcp_GetCtoOutPtr();
    Xcp_SetCtoOutLen(UINT16(5));
    dataOut[0] = XCP_PACKET_IDENTIFIER_RES;
    dataOut[1] = packedMode;
    dataOut[2] = tsMode;
    dataOut[3] = Xcp_WordByte(sampleCount, 0);
    dataOut[4] = Xcp_WordByte(sampleCount, 1);
    Xcp_SendCto();
}

#endif /* XCP_DAQ_ENABLE_PACKED_MODE */

XCP_STATIC

void Xcp_Connect_Res(Xcp_PduType const * const pdu) {
    uint8_t resource      = UINT8(0x00);
    uint8_t commModeBasic = UINT8(0x00);

    DBG_TRACE("CONNECT\n\r");

    /* STATE-006: a CONNECT while already connected is acknowledged; the
     * state remains CONNECTED. STATE-008: a CONNECT in RESUME establishes
     * the command session without stopping the automatically restored DTO
     * transfer, therefore no DAQ state is reset on this transition. */
    (void)XcpSm_Dispatch(XCP_SM_EVENT_CONNECT, XCP_SM_SEVERITY_INFORMATION);
    Xcp_State.connected = (bool)XCP_TRUE;

    resource = Xcp_GetResourceMask();

    commModeBasic |= Xcp_GetByteOrder();
    commModeBasic |= XCP_ADDRESS_GRANULARITY;
#if XCP_ENABLE_SLAVE_BLOCKMODE == XCP_ON
    commModeBasic |= XCP_SLAVE_BLOCK_MODE;
#endif /* XCP_ENABLE_SLAVE_BLOCKMODE */
#if XCP_ENABLE_GET_COMM_MODE_INFO
    commModeBasic |= XCP_OPTIONAL_COMM_MODE;
#endif /* XCP_ENABLE_GET_COMM_MODE_INFO */

    XcpTl_SaveConnection();

    Xcp_Send8(
        UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(resource), UINT8(commModeBasic), UINT8(XCP_MAX_CTO),
        Xcp_WordByte(XCP_MAX_DTO, 0), Xcp_WordByte(XCP_MAX_DTO, 1), UINT8(XCP_PROTOCOL_VERSION_MAJOR),
        UINT8(XCP_TRANSPORT_LAYER_VERSION_MAJOR)
    );
    /*DBG_PRINT("MAX-DTO: %04X H: %02X L: %02X\n\r", XCP_MAX_DTO,
     * HIBYTE(XCP_MAX_DTO), LOBYTE(XCP_MAX_DTO)); */
}

XCP_STATIC

void Xcp_Disconnect_Res(Xcp_PduType const * const pdu) {
    DBG_TRACE("DISCONNECT\n\r\n\r");

    XCP_ASSERT_PGM_IDLE();
    Xcp_PositiveResponse();
    /* STATE-009: terminate the session and the active DAQ transfer. The
     * stored non-volatile configuration is a separate concern and must
     * not be erased by disconnecting. */
    Xcp_Disconnect();
}

XCP_STATIC

void Xcp_GetStatus_Res(Xcp_PduType const * const pdu) {
    uint8_t  sessionStatus          = UINT8(0);
    uint16_t sessionConfigurationId = UINT16(0);

    DBG_TRACE("GET_STATUS\n\r");

    if (XcpSm_GetState() == XCP_SM_RESUME) {
        sessionStatus |= RESUME;
    }
#if XCP_ENABLE_DAQ_COMMANDS == XCP_ON
    if (Xcp_State.daqProcessor.state == XCP_DAQ_STATE_RUNNING) {
        sessionStatus |= DAQ_RUNNING;
    }
#endif /* XCP_ENABLE_DAQ_COMMANDS */
#if XCP_ENABLE_RESUME_MODE == XCP_ON
    /* Storage requests are fulfilled within the SET_REQUEST command, so
     * the pending indications are reported only while a request is being
     * processed. */
    sessionConfigurationId = XcpResume_GetSessionConfigurationId();
#endif /* XCP_ENABLE_RESUME_MODE */

    Xcp_Send8(
        UINT8(6), UINT8(XCP_PACKET_IDENTIFIER_RES), sessionStatus, /* Current session status */
#if XCP_ENABLE_RESOURCE_PROTECTION == XCP_ON
        Xcp_State.resourceProtection, /* Current resource protection status */
#else
        UINT8(0x00), /* Everything is unprotected. */
#endif               /* XCP_ENABLE_RESOURCE_PROTECTION */
        UINT8(0x00), /* Reserved */
        Xcp_WordByte(sessionConfigurationId, 0), Xcp_WordByte(sessionConfigurationId, 1), UINT8(0), UINT8(0)
    );
}

XCP_STATIC

void Xcp_Synch_Res(Xcp_PduType const * const pdu) {
    DBG_TRACE("SYNCH\n\r");
    Xcp_ErrorResponse(UINT8(ERR_CMD_SYNCH));
}

#if XCP_ENABLE_SET_REQUEST == XCP_ON

/*
 * SET_REQUEST carries the persistent DAQ configuration requests
 * (STORE_DAQ_REQ_NO_RESUME, STORE_DAQ_REQ_RESUME, CLEAR_DAQ_REQ) and the
 * Session Configuration ID. The master selects the lists to store with
 * START_STOP_DAQ_LIST(Select) beforehand.
 */
XCP_STATIC

void Xcp_SetRequest_Res(Xcp_PduType const * const pdu) {
    #if XCP_ENABLE_RESUME_MODE == XCP_ON
    const uint8_t  mode                   = Xcp_GetByte(pdu, UINT8(1));
    const uint16_t sessionConfigurationId = Xcp_GetWord(pdu, UINT8(2));
    uint8_t        supportedModeMask;
    Xcp_ReturnType result;

    DBG_TRACE("SET_REQUEST [mode: 0x%02x session configuration id: 0x%04x]\n\r", mode, sessionConfigurationId);
    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);

    supportedModeMask = (uint8_t)(XCP_CLEAR_DAQ_REQ | XCP_STORE_DAQ_REQ_NO_RESUME | XCP_STORE_DAQ_REQ_RESUME | XCP_STORE_CAL_REQ);

    /* Exactly one supported request bit must be set; unknown mode bits are
     * rejected (the slave does not silently ignore parts of a request). */
    if (((uint8_t)(mode & (uint8_t)~supportedModeMask) != UINT8(0)) || (mode == UINT8(0)) ||
        ((uint8_t)(mode & (uint8_t)(mode - UINT8(1))) != UINT8(0))) {
        Xcp_ErrorResponse(UINT8(ERR_MODE_NOT_VALID));
        return;
    }

    result = XcpResume_StoreDaqConfiguration(mode, sessionConfigurationId);

    Xcp_SendResult(result);
    #else
    (void)pdu;
    /* Persistent DAQ configuration storage is not implemented. */
    Xcp_ErrorResponse(UINT8(ERR_MODE_NOT_VALID));
    #endif /* XCP_ENABLE_RESUME_MODE */
}

#endif /* XCP_ENABLE_SET_REQUEST */

#if XCP_ENABLE_GET_COMM_MODE_INFO == XCP_ON

XCP_STATIC

void Xcp_GetCommModeInfo_Res(Xcp_PduType const * const pdu) {
    uint8_t commModeOptional = UINT8(0);

    DBG_TRACE("GET_COMM_MODE_INFO\n\r");

    #if XCP_ENABLE_MASTER_BLOCKMODE == XCP_ON
    commModeOptional |= XCP_MASTER_BLOCK_MODE;
    #endif /* XCP_ENABLE_MASTER_BLOCKMODE */

    #if XCP_ENABLE_INTERLEAVED_MODE == XCP_ON
    commModeOptional |= XCP_INTERLEAVED_MODE;
    #endif /* XCP_ENABLE_INTERLEAVED_MODE */

    Xcp_Send8(
        UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(0), /* Reserved */
        commModeOptional, UINT8(0),                           /* Reserved */
        UINT8(XCP_MAX_BS), UINT8(XCP_MIN_ST), UINT8(XCP_QUEUE_SIZE), UINT8(XCP_DRIVER_VERSION)
    );
}

#endif /* XCP_ENABLE_GET_COMM_MODE_INFO */

#if XCP_ENABLE_GET_ID == XCP_ON

XCP_STATIC

void Xcp_GetId_Res(Xcp_PduType const * const pdu) {
    uint8_t               idType       = Xcp_GetByte(pdu, UINT8(1));
    static uint8_t const *response     = XCP_NULL;
    uint32_t              response_len = UINT32(0);
    bool                  valid        = XCP_TRUE;

    DBG_TRACE("GET_ID [type: 0x%02x]\n\r", idType);

    switch (idType) {
        case 0:
            response     = Xcp_GetId0.name;
            response_len = Xcp_GetId0.len;
            break;
        case 1:
            response     = Xcp_GetId1.name;
            response_len = Xcp_GetId1.len;
            break;
    #if XCP_ENABLE_GET_ID_EPK == XCP_ON
        case 5:
            response     = (uint8_t const *)&Xcp_EEPROM_Kennung[0];
            response_len = XcpUtl_StrLen(Xcp_EEPROM_Kennung);
            break;
    #endif /* XCP_ENABLE_GET_ID_EPK */
        default:
    #if XCP_ENABLE_GET_ID_HOOK == XCP_ON
            if (!Xcp_HookFunction_GetId(idType, &response, &response_len)) {
                response_len = 0;
                valid        = XCP_FALSE;
            }
    #else
            response_len = 0;
            valid        = XCP_FALSE;
    #endif /* XCP_ENABLE_GET_ID_HOOK */
            break;
    }
    if (valid) {
        Xcp_SetMta(Xcp_GetNonPagedAddress(response));
    }
    Xcp_Send8(
        UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(0), UINT8(0), UINT8(0), Xcp_DWordByte(response_len, 0),
        Xcp_DWordByte(response_len, 1), Xcp_DWordByte(response_len, 2), Xcp_DWordByte(response_len, 3)
    );
}

#endif /* XCP_ENABLE_GET_ID */

#if XCP_ENABLE_GET_SEED == XCP_ON
XCP_STATIC

void Xcp_GetSeed_Res(Xcp_PduType const * const pdu) {
    uint8_t         mode     = Xcp_GetByte(pdu, UINT8(1));
    uint8_t         resource = Xcp_GetByte(pdu, UINT8(2));
    Xcp_1DArrayType seed     = { 0 };
    uint8_t         length   = UINT8(0);
    uint8_t        *dataOut  = Xcp_GetCtoOutPtr();

    DBG_TRACE("GET_SEED [mode: %02x resource: %02x]\n\r", mode, resource);

    XCP_ASSERT_PGM_IDLE();
    if (mode > UINT8(1)) {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    }

    if (mode == UINT8(0)) {
        Xcp_State.seedRequested = UINT8(0);
        Xcp_State.seedLength    = UINT8(0);
        Xcp_State.seedOffset    = UINT8(0);
        switch (resource) {
            case XCP_RESOURCE_PGM:
    #if XCP_ENABLE_PGM_COMMANDS == XCP_OFF
                Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
                return;
    #else
                break;
    #endif /* XCP_ENABLE_PGM_COMMANDS */
            case XCP_RESOURCE_STIM:

    #if XCP_ENABLE_STIM == XCP_OFF
                Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
                return;
    #else
                break;
    #endif /* XCP_ENABLE_STIM */
            case XCP_RESOURCE_DAQ:

    #if XCP_ENABLE_DAQ_COMMANDS == XCP_OFF
                Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
                return;
    #else
                break;
    #endif /* XCP_ENABLE_DAQ_COMMANDS */
            case XCP_RESOURCE_CAL_PAG:

    #if (XCP_ENABLE_CAL_COMMANDS == XCP_OFF) && (XCP_ENABLE_PAG_COMMANDS == XCP_OFF)
                Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
                return;
    #else
                break;
    #endif /* XCP_ENABLE_CAL_COMMANDS */
            default:
                Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
                return;
        }

        if (Xcp_IsProtected(resource)) {
            if (!Xcp_HookFunction_GetSeed(resource, &seed) || (seed.length == UINT8(0)) || (seed.data == XCP_NULL)) {
                Xcp_ErrorResponse(UINT8(ERR_GENERIC));
                return;
            }
            XcpUtl_MemCopy(Xcp_State.seedData, seed.data, (uint32_t)seed.length);
            Xcp_State.seedLength    = seed.length;
            Xcp_State.seedRequested = resource;
        }
    } else {
        if ((Xcp_State.seedRequested == UINT8(0)) || (Xcp_State.seedOffset >= Xcp_State.seedLength)) {
            Xcp_ErrorResponse(UINT8(ERR_SEQUENCE));
            return;
        }
    }
    length = XCP_MIN(XCP_MAX_CTO - UINT16(2), Xcp_State.seedLength - Xcp_State.seedOffset);
    XCP_ASSERT_LE(length, XCP_TRANSPORT_LAYER_CTO_BUFFER_SIZE - 2);
    XcpUtl_MemCopy(dataOut + UINT16(2), Xcp_State.seedData + Xcp_State.seedOffset, (uint32_t)length);
    dataOut[0] = UINT8(ERR_SUCCESS);
    dataOut[1] = Xcp_State.seedLength - Xcp_State.seedOffset;
    Xcp_State.seedOffset += length;
    #if XCP_ON_CAN_MAX_DLC_REQUIRED == XCP_ON
    Xcp_SetCtoOutLen(UINT16(XCP_MAX_CTO));
    #else
    Xcp_SetCtoOutLen(length + UINT16(2));
    #endif /* XCP_ON_CAN_MAX_DLC_REQUIRED */
    Xcp_SendCto();
}
#endif /* XCP_ENABLE_GET_SEED */

#if XCP_ENABLE_UNLOCK == XCP_ON
XCP_STATIC

void Xcp_Unlock_Res(Xcp_PduType const * const pdu) {
    uint8_t         length = Xcp_GetByte(pdu, UINT8(1));
    Xcp_1DArrayType key    = { 0 };

    DBG_TRACE("UNLOCK [length: %u]\n\r", length);

    XCP_ASSERT_PGM_IDLE();
    if ((Xcp_State.seedRequested == UINT8(0)) || (Xcp_State.seedOffset != Xcp_State.seedLength)) {
        Xcp_ErrorResponse(UINT8(ERR_SEQUENCE));
        return;
    }

    key.length = length;
    key.data   = pdu->data + 2;

    if (Xcp_HookFunction_Unlock(Xcp_State.seedRequested, &key)) {
        /* User supplied callout. */
        Xcp_State.resourceProtection &= UINT8(~(Xcp_State.seedRequested)); /* OK, unlock. */
        Xcp_Send8(
            UINT8(2), UINT8(XCP_PACKET_IDENTIFIER_RES), Xcp_State.resourceProtection,
            /* Current resource protection status. */
            UINT8(0), UINT8(0), UINT8(0), UINT8(0), UINT8(0), UINT8(0)
        );
    } else {
        Xcp_ErrorResponse(UINT8(ERR_ACCESS_LOCKED));
        Xcp_Disconnect();
    }
    Xcp_State.seedRequested = UINT8(0x00);
    Xcp_State.seedLength    = UINT8(0);
    Xcp_State.seedOffset    = UINT8(0);
}
#endif /* XCP_ENABLE_UNLOCK */

#if XCP_ENABLE_UPLOAD == XCP_ON

XCP_STATIC

void Xcp_Upload_Res(Xcp_PduType const * const pdu) {
    uint8_t len = Xcp_GetByte(pdu, UINT8(1));

    DBG_TRACE("UPLOAD [len: %u]\n\r", len);

    XCP_ASSERT_PGM_IDLE();
    XCP_CHECK_MEMORY_ACCESS(Xcp_State.mta, len, XCP_MEM_ACCESS_READ, XCP_FALSE);
    #if XCP_ENABLE_SLAVE_BLOCKMODE == XCP_OFF
    if (len > UINT8(XCP_MAX_CTO - 1)) {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    }
    #else

    #endif /* XCP_ENABLE_SLAVE_BLOCKMODE */

    Xcp_Upload(len);
}

#endif /* XCP_ENABLE_UPLOAD */

#if XCP_ENABLE_SHORT_UPLOAD == XCP_ON

XCP_STATIC

void Xcp_ShortUpload_Res(Xcp_PduType const * const pdu) {
    uint8_t     len = Xcp_GetByte(pdu, UINT8(1));
    Xcp_MtaType mta = { 0 };

    DBG_TRACE("SHORT-UPLOAD [len: %u]\n\r", len);

    XCP_ASSERT_PGM_IDLE();
    if (len > UINT8(XCP_MAX_CTO - 1)) {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    }

    mta.ext     = Xcp_GetByte(pdu, UINT8(3));
    mta.address = Xcp_GetDWord(pdu, UINT8(4));
    XCP_CHECK_MEMORY_ACCESS(mta, len, XCP_MEM_ACCESS_READ, (bool)XCP_FALSE);
    Xcp_State.mta = mta;
    Xcp_Upload(len);
}

#endif /* XCP_ENABLE_SHORT_UPLOAD */

#if XCP_ENABLE_SET_MTA == XCP_ON

XCP_STATIC

void Xcp_SetMta_Res(Xcp_PduType const * const pdu) {
    Xcp_State.mta.ext     = Xcp_GetByte(pdu, UINT8(3));
    Xcp_State.mta.address = Xcp_GetDWord(pdu, UINT8(4));

    DBG_TRACE("SET_MTA [address: 0x%" PRIxPTR " ext: 0x%02x]\n\r", (uintptr_t)Xcp_State.mta.address, Xcp_State.mta.ext);

    Xcp_PositiveResponse();
}

#endif /* XCP_ENABLE_SET_MTA */

#if XCP_ENABLE_BUILD_CHECKSUM == XCP_ON

void Xcp_SendChecksumPositiveResponse(Xcp_ChecksumType checksum) {
    Xcp_Send8(
        UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(XCP_CHECKSUM_METHOD), UINT8(0), UINT8(0), Xcp_DWordByte(checksum, 0),
        Xcp_DWordByte(checksum, 1), Xcp_DWordByte(checksum, 2), Xcp_DWordByte(checksum, 3)
    );
}

void Xcp_SendChecksumOutOfRangeResponse(void) {
    Xcp_Send8(
        UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_ERR), UINT8(ERR_OUT_OF_RANGE), UINT8(0), UINT8(0),
        Xcp_DWordByte(XCP_CHECKSUM_MAXIMUM_BLOCK_SIZE, 0), Xcp_DWordByte(XCP_CHECKSUM_MAXIMUM_BLOCK_SIZE, 1),
        Xcp_DWordByte(XCP_CHECKSUM_MAXIMUM_BLOCK_SIZE, 2), Xcp_DWordByte(XCP_CHECKSUM_MAXIMUM_BLOCK_SIZE, 3)
    );
}

XCP_STATIC

void Xcp_BuildChecksum_Res(Xcp_PduType const * const pdu) {
    uint32_t         blockSize = Xcp_GetDWord(pdu, UINT8(4));
    Xcp_ChecksumType checksum  = (Xcp_ChecksumType)0;

    DBG_TRACE("BUILD_CHECKSUM [blocksize: %u]\n\r", blockSize);

    XCP_ASSERT_PGM_IDLE();
    XCP_CHECK_MEMORY_ACCESS(Xcp_State.mta, blockSize, XCP_MEM_ACCESS_READ, (bool)XCP_FALSE);
    #if XCP_CHECKSUM_MAXIMUM_BLOCK_SIZE > 0
    /* We need to range check. */
    if (blockSize > UINT32(XCP_CHECKSUM_MAXIMUM_BLOCK_SIZE)) {
        Xcp_SendChecksumOutOfRangeResponse();
        return;
    }
    #endif

    #if XCP_CHECKSUM_CHUNKED_CALCULATION == XCP_OFF
    if (!Xcp_CalculateChecksumFromMta(Xcp_State.mta, blockSize, &checksum)) {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    }
    Xcp_SendChecksumPositiveResponse(checksum);
    #else
    if (blockSize <= UINT32(XCP_CHECKSUM_CHUNK_SIZE)) {
        if (!Xcp_CalculateChecksumFromMta(Xcp_State.mta, blockSize, &checksum)) {
            Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
            return;
        }
        Xcp_SendChecksumPositiveResponse(checksum);
    } else {
        Xcp_StartChecksumCalculation(Xcp_State.mta, blockSize);
    }
    #endif /* XCP_CHECKSUM_CHUNKED_CALCULATION */
}

#endif /* XCP_ENABLE_BUILD_CHECKSUM */

#if XCP_ENABLE_TRANSPORT_LAYER_CMD
XCP_STATIC void Xcp_TransportLayerCmd_Res(Xcp_PduType const * const pdu) {
    XCP_ASSERT_PGM_IDLE();
    XcpTl_TransportLayerCmd_Res(pdu);
}
#endif /* XCP_ENABLE_TRANSPORT_LAYER_CMD */

#if XCP_ENABLE_USER_CMD
XCP_STATIC void Xcp_UserCmd_Res(Xcp_PduType const * const pdu) {
    XCP_ASSERT_PGM_IDLE();
}
#endif /* XCP_ENABLE_USER_CMD */

/*
**
**  CAL Commands.
**
*/
#if XCP_ENABLE_CAL_COMMANDS == XCP_ON

XCP_STATIC

void Xcp_Download_Res(Xcp_PduType const * const pdu) {
    uint8_t        len   = Xcp_GetByte(pdu, UINT8(1));
    const uint16_t LIMIT = XCP_MAX_BS * XCP_DOWNLOAD_PAYLOAD_LENGTH;
    DBG_TRACE("DOWNLOAD [len: %u]\n\r", len);

    XCP_ASSERT_PGM_IDLE();
    XCP_CHECK_MEMORY_ACCESS(Xcp_State.mta, len, XCP_MEM_ACCESS_WRITE, XCP_FALSE);

    #if XCP_ENABLE_MASTER_BLOCKMODE == XCP_ON
    Xcp_State.masterBlockModeState.blockTransferActive = (bool)XCP_FALSE;
    if (len > LIMIT) {
        Xcp_ErrorResponse(ERR_OUT_OF_RANGE); /* Request exceeds max. block size. */
        return;
    } else if (len > XCP_DOWNLOAD_PAYLOAD_LENGTH) {
        /* OK, regular first-frame transfer. */
        Xcp_State.masterBlockModeState.blockTransferActive = (bool)XCP_TRUE;
        Xcp_State.masterBlockModeState.remaining           = len - XCP_DOWNLOAD_PAYLOAD_LENGTH;
        Xcp_Download_Copy((Xcp_PointerSizeType)(uintptr_t)(pdu->data + 2), UINT8(0), UINT32(XCP_DOWNLOAD_PAYLOAD_LENGTH));
        return;
    }
    #endif /* XCP_ENABLE_MASTER_BLOCKMODE */

    #if XCP_ENABLE_MASTER_BLOCKMODE == XCP_OFF
    if (len > XCP_DOWNLOAD_PAYLOAD_LENGTH) {
        Xcp_ErrorResponse(ERR_OUT_OF_RANGE); /* Request exceeds max. payload size. */
        return;
    }
    #endif
    Xcp_Download_Copy((Xcp_PointerSizeType)(uintptr_t)(pdu->data + 2), UINT8(0), UINT32(len));
    Xcp_PositiveResponse();
}

    #if XCP_ENABLE_DOWNLOAD_NEXT == XCP_ON
        #if XCP_ENABLE_MASTER_BLOCKMODE == XCP_ON
XCP_STATIC

void Xcp_DownloadNext_Res(Xcp_PduType const * const pdu) {
    uint8_t remaining = Xcp_GetByte(pdu, UINT8(1));
    uint8_t len;

    DBG_TRACE("DOWNLOAD_NEXT [remaining: %u]\n\r", remaining);

    XCP_ASSERT_PGM_IDLE();
    if (!Xcp_State.masterBlockModeState.blockTransferActive) {
        Xcp_ErrorResponse(ERR_SEQUENCE); /* Check: Is it really necessary to start a block-mode
                                            transfer with Xcp_Download_Res? */
        return;
    }
    len = XCP_MIN(remaining, XCP_DOWNLOAD_PAYLOAD_LENGTH);
    Xcp_Download_Copy((Xcp_PointerSizeType)(uintptr_t)(pdu->data + 2), UINT8(0), UINT32(len));
    Xcp_State.masterBlockModeState.remaining -= len;
    if (Xcp_State.masterBlockModeState.remaining == UINT8(0)) {
        Xcp_State.masterBlockModeState.blockTransferActive = (bool)XCP_FALSE;
        Xcp_PositiveResponse();
    }
}
        #endif /* XCP_ENABLE_MASTER_BLOCKMODE */
    #endif     /* XCP_ENABLE_DOWNLOAD_NEXT */

    #if XCP_ENABLE_DOWNLOAD_MAX == XCP_ON

XCP_STATIC

void Xcp_DownloadMax_Res(Xcp_PduType const * const pdu) {
    DBG_TRACE("DOWNLOAD_MAX\n\r");

    XCP_ASSERT_PGM_IDLE();
    Xcp_Download_Copy((Xcp_PointerSizeType)(uintptr_t)(pdu->data + 1), UINT8(0), UINT32(XCP_DOWNLOAD_PAYLOAD_LENGTH + 1));
    Xcp_PositiveResponse();
}

    #endif /* XCP_ENABLE_DOWNLOAD_MAX */

    #if XCP_ENABLE_SHORT_DOWNLOAD == XCP_ON

XCP_STATIC

void Xcp_ShortDownload_Res(Xcp_PduType const * const pdu) {
    uint8_t     len     = Xcp_GetByte(pdu, UINT8(1));
    uint8_t     addrExt = Xcp_GetByte(pdu, UINT8(3));
    uint32_t    address = Xcp_GetDWord(pdu, UINT8(4));
    Xcp_MtaType src     = { 0 };
    Xcp_MtaType dst     = { 0 };

    DBG_TRACE("SHORT-DOWNLOAD [len: %u address: 0x%08x ext: 0x%02x]\n\r", len, address, addrExt);
    dst.address = address;
    dst.ext     = addrExt;

    XCP_ASSERT_PGM_IDLE();
    XCP_CHECK_MEMORY_ACCESS(dst, len, XCP_MEM_ACCESS_WRITE, (bool)XCP_FALSE);
    if (len > (XCP_MAX_CTO - UINT8(8))) {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    }

    src.address = (Xcp_PointerSizeType)pdu->data + 8;
    src.ext     = UINT8(0);
    Xcp_CopyMemory(dst, src, (uint32_t)len);

    XCP_INCREMENT_MTA(len);

    Xcp_PositiveResponse();
}

    #endif /* XCP_ENABLE_SHORT_DOWNLOAD */

    #if XCP_ENABLE_MODIFY_BITS == XCP_ON

XCP_STATIC

void Xcp_ModifyBits_Res(Xcp_PduType const * const pdu) {
    uint8_t     shiftValue = Xcp_GetByte(pdu, UINT8(1));
    uint16_t    andMask    = Xcp_GetWord(pdu, UINT8(2));
    uint16_t    xorMask    = Xcp_GetWord(pdu, UINT8(4));
    Xcp_MtaType mappedMta  = { 0 };
    uint16_t    value      = 0u;
    uint16_t    clearMask  = 0u;

    DBG_TRACE(
        "MODIFY-BITS [shiftValue: 0x%02X andMask: 0x%04x ext: xorMask: "
        "0x%04x]\n\r",
        shiftValue, andMask, xorMask
    );
    if (shiftValue >= (uint8_t)(sizeof(value) * 8u)) {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    }
    XCP_CHECK_MEMORY_ACCESS(Xcp_State.mta, 2, XCP_MEM_ACCESS_WRITE, (bool)XCP_FALSE);
    if (!Xcp_MapMemory(&mappedMta, &Xcp_State.mta)) {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    }
    XcpUtl_MemCopy(&value, (void const *)mappedMta.address, sizeof(value));
    clearMask = (uint16_t)((uint32_t)(uint16_t)~andMask << shiftValue);
    value     = (uint16_t)((value & (uint16_t)~clearMask) ^ (uint16_t)((uint32_t)xorMask << shiftValue));
    XcpUtl_MemCopy((void *)mappedMta.address, &value, sizeof(value));

    Xcp_PositiveResponse();
}

    #endif /* XCP_ENABLE_MODIFY_BITS */

XCP_STATIC void Xcp_SetCalPage_Res(Xcp_PduType const * const pdu) {
    uint8_t mode    = Xcp_GetByte(pdu, UINT8(1));
    uint8_t segment = Xcp_GetByte(pdu, UINT8(2));
    uint8_t page    = Xcp_GetByte(pdu, UINT8(3));

    DBG_TRACE("SET_CAL_PAGE [mode: 0x%02X segment: %u page: %u]\n\r", mode, segment, page);

    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_CAL_PAG);

    if (XcpHw_SetCalPage(segment, page, mode)) {
        Xcp_PositiveResponse();
    } else {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
    }
}

XCP_STATIC void Xcp_GetCalPage_Res(Xcp_PduType const * const pdu) {
    uint8_t mode    = Xcp_GetByte(pdu, UINT8(1));
    uint8_t segment = Xcp_GetByte(pdu, UINT8(2));
    uint8_t page    = 0;

    DBG_TRACE("GET_CAL_PAGE [mode: 0x%02X segment: %u]\n\r", mode, segment);

    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_CAL_PAG);

    if (XcpHw_GetCalPage(segment, mode, &page)) {
        Xcp_Send8(UINT8(4), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(0), UINT8(0), UINT8(0), page, UINT8(0), UINT8(0), UINT8(0));
    } else {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
    }
}

#endif /* XCP_ENABLE_CAL_COMMANDS */

#if XCP_ENABLE_PAG_COMMANDS == XCP_ON

    #if XCP_ENABLE_GET_PAG_PROCESSOR_INFO == XCP_ON
XCP_STATIC void Xcp_GetPagProcessorInfo_Res(Xcp_PduType const * const pdu) {
    XcpHw_PagProcessorInfoType info;

    (void)pdu;
    DBG_TRACE("GET_PAG_PROCESSOR_INFO\n\r");

    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_CAL_PAG);

    if (XcpHw_GetPagProcessorInfo(&info)) {
        Xcp_Send8(
            UINT8(3), UINT8(XCP_PACKET_IDENTIFIER_RES), info.maxSegment, info.properties, UINT8(0), UINT8(0), UINT8(0), UINT8(0),
            UINT8(0)
        );
    } else {
        Xcp_ErrorResponse(UINT8(ERR_GENERIC));
    }
}
    #endif

    #if XCP_ENABLE_GET_SEGMENT_INFO == XCP_ON
XCP_STATIC void Xcp_GetSegmentInfo_Res(Xcp_PduType const * const pdu) {
    uint8_t               mode     = Xcp_GetByte(pdu, UINT8(1));
    uint8_t               segment  = Xcp_GetByte(pdu, UINT8(2));
    uint8_t               infoType = Xcp_GetByte(pdu, UINT8(3));
    XcpHw_SegmentInfoType info;

    DBG_TRACE("GET_SEGMENT_INFO [segment: %u mode: %u infoType: %u]\n\r", segment, mode, infoType);

    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_CAL_PAG);

    if (XcpHw_GetSegmentInfo(segment, mode, &info)) {
        switch (mode) {
            case 0: /* Bsic Address Info */
                switch (infoType) {
                    case 0: /* Address */
                        Xcp_Send8(
                            UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(0), UINT8(0), UINT8(0),
                            Xcp_DWordByte(info.address, 0), Xcp_DWordByte(info.address, 1), Xcp_DWordByte(info.address, 2),
                            Xcp_DWordByte(info.address, 3)
                        );
                        break;
                    case 1: /* Length */
                        Xcp_Send8(
                            UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(0), UINT8(0), UINT8(0), Xcp_DWordByte(info.length, 0),
                            Xcp_DWordByte(info.length, 1), Xcp_DWordByte(info.length, 2), Xcp_DWordByte(info.length, 3)
                        );
                        break;
                    default:
                        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
                        break;
                }
                break;
            case 1: /* Standard Info */
                Xcp_Send8(
                    UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_RES), info.numPages, info.addressExtension, info.maxPage,
                    info.compressionMethod, info.encryptionMethod, UINT8(0), UINT8(0)
                );
                break;
            case 2: /* Mapping Info */
                /* For now, we return 0 mapping (1:1). In XCP, 0 mapping means no mapping. */
                Xcp_Send8(
                    UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(0), UINT8(0), UINT8(0), UINT8(0), UINT8(0), UINT8(0), UINT8(0)
                );
                break;
            default:
                Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
                break;
        }
    } else {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
    }
}
    #endif

    #if XCP_ENABLE_GET_PAGE_INFO == XCP_ON
XCP_STATIC void Xcp_GetPageInfo_Res(Xcp_PduType const * const pdu) {
    uint8_t            segment = Xcp_GetByte(pdu, UINT8(2));
    uint8_t            page    = Xcp_GetByte(pdu, UINT8(3));
    XcpHw_PageInfoType info;

    DBG_TRACE("GET_PAGE_INFO [segment: %u page: %u]\n\r", segment, page);

    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_CAL_PAG);

    if (XcpHw_GetPageInfo(segment, page, &info)) {
        Xcp_Send8(
            UINT8(3), UINT8(XCP_PACKET_IDENTIFIER_RES), info.properties, info.initSegment, UINT8(0), UINT8(0), UINT8(0), UINT8(0),
            UINT8(0)
        );
    } else {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
    }
}
    #endif

    #if XCP_ENABLE_SET_SEGMENT_MODE == XCP_ON
XCP_STATIC void Xcp_SetSegmentMode_Res(Xcp_PduType const * const pdu) {
    uint8_t mode    = Xcp_GetByte(pdu, UINT8(1));
    uint8_t segment = Xcp_GetByte(pdu, UINT8(2));

    DBG_TRACE("SET_SEGMENT_MODE [mode: 0x%02X segment: %u]\n\r", mode, segment);

    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_CAL_PAG);

    if (XcpHw_SetSegmentMode(segment, mode)) {
        Xcp_PositiveResponse();
    } else {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
    }
}
    #endif

    #if XCP_ENABLE_GET_SEGMENT_MODE == XCP_ON
XCP_STATIC void Xcp_GetSegmentMode_Res(Xcp_PduType const * const pdu) {
    uint8_t segment = Xcp_GetByte(pdu, UINT8(2));
    uint8_t mode    = 0;

    DBG_TRACE("GET_SEGMENT_MODE [segment: %u]\n\r", segment);

    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_CAL_PAG);

    if (XcpHw_GetSegmentMode(segment, &mode)) {
        Xcp_Send8(UINT8(3), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(0), mode, UINT8(0), UINT8(0), UINT8(0), UINT8(0), UINT8(0));
    } else {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
    }
}
    #endif

    #if XCP_ENABLE_COPY_CAL_PAGE == XCP_ON
XCP_STATIC void Xcp_CopyCalPage_Res(Xcp_PduType const * const pdu) {
    uint8_t srcSegment = Xcp_GetByte(pdu, UINT8(1));
    uint8_t srcPage    = Xcp_GetByte(pdu, UINT8(2));
    uint8_t dstSegment = Xcp_GetByte(pdu, UINT8(3));
    uint8_t dstPage    = Xcp_GetByte(pdu, UINT8(4));

    DBG_TRACE("COPY_CAL_PAGE [src: %u/%u dst: %u/%u]\n\r", srcSegment, srcPage, dstSegment, dstPage);

    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_CAL_PAG);

    if (XcpHw_CopyCalPage(srcSegment, srcPage, dstSegment, dstPage)) {
        Xcp_PositiveResponse();
    } else {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
    }
}
    #endif

#endif /* XCP_ENABLE_PAG_COMMANDS */

/*
**
**  DAQ Commands.
**
*/
#if XCP_ENABLE_DAQ_COMMANDS == XCP_ON

XCP_STATIC void Xcp_ClearDaqList_Res(Xcp_PduType const * const pdu) {
    XcpDaq_ListIntegerType daqListNumber = (XcpDaq_ListIntegerType)0;

    daqListNumber = (XcpDaq_ListIntegerType)Xcp_GetWord(pdu, UINT8(2));

    DBG_TRACE("CLEAR_DAQ_LIST [daq: %u] \n\r", daqListNumber);

    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);
    Xcp_PositiveResponse();
}

XCP_STATIC void Xcp_SetDaqPtr_Res(Xcp_PduType const * const pdu) {
    XcpDaq_ListIntegerType     daqList  = (XcpDaq_ListIntegerType)0;
    XcpDaq_ODTIntegerType      odt      = (XcpDaq_ODTIntegerType)0;
    XcpDaq_ODTEntryIntegerType odtEntry = (XcpDaq_ODTEntryIntegerType)0;

    XCP_ASSERT_DAQ_STOPPED();
    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);
    daqList  = (XcpDaq_ListIntegerType)Xcp_GetWord(pdu, UINT8(2));
    odt      = Xcp_GetByte(pdu, UINT8(4));
    odtEntry = Xcp_GetByte(pdu, UINT8(5));

    /* TODO: Check for Predef. lists only */

    if (!XcpDaq_ValidateOdtEntry(daqList, odt, odtEntry)) {
        /* If the specified list is not available, ERR_OUT_OF_RANGE will be
         * returned. */
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    }

    XcpDaq_SetPointer(daqList, odt, odtEntry);

    DBG_TRACE(
        "SET_DAQ_PTR [daq: %u odt: %u odtEntry: %u]\n\r", Xcp_State.daqPointer.daqList, Xcp_State.daqPointer.odt,
        Xcp_State.daqPointer.odtEntry
    );

    Xcp_PositiveResponse();
}

    #if XCP_ENABLE_READ_DAQ == XCP_ON
XCP_STATIC

void Xcp_ReadDaq_Res(Xcp_PduType const * const pdu) {
    uint8_t             bitOffset;
    uint8_t             elemSize;
    uint8_t             adddrExt;
    Xcp_PointerSizeType address;

    XcpDaq_ReadEntry(&bitOffset, &elemSize, &adddrExt, &address);

    Xcp_Send8(
        UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(bitOffset), UINT8(elemSize), UINT8(adddrExt),
        Xcp_DWordByte((uint32_t)address, 0), Xcp_DWordByte((uint32_t)address, 1), Xcp_DWordByte((uint32_t)address, 2),
        Xcp_DWordByte((uint32_t)address, 3)
    );
}
    #endif /* XCP_ENABLE_READ_DAQ */

XCP_STATIC void Xcp_WriteDaq_Res(Xcp_PduType const * const pdu) {
    const uint8_t  bitOffset = Xcp_GetByte(pdu, UINT8(1));
    const uint8_t  elemSize  = Xcp_GetByte(pdu, UINT8(2));
    const uint8_t  adddrExt  = Xcp_GetByte(pdu, UINT8(3));
    const uint32_t address   = Xcp_GetDWord(pdu, UINT8(4));

    DBG_TRACE(
        "WRITE_DAQ: [address: 0x%" PRIxPTR " ext: 0x%02x size: %u bitOffset: %u]\n\r", (uintptr_t)address, adddrExt, elemSize,
        bitOffset
    );

    XCP_ASSERT_DAQ_STOPPED();
    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);
    #if XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON
    /* WRITE_DAQ is only possible for elements in configurable DAQ lists. */
    if (Xcp_State.daqPointer.daqList < XcpDaq_PredefinedListCount) {
        Xcp_SendResult(ERR_WRITE_PROTECTED);
        return;
    }
    #endif /* XCP_DAQ_ENABLE_PREDEFINED_LISTS */
    XcpDaq_WriteEntry(bitOffset, elemSize, adddrExt, address);
    Xcp_PositiveResponse();
}

    #if XCP_ENABLE_WRITE_DAQ_MULTIPLE == XCP_ON
XCP_STATIC

void Xcp_WriteDaqMultiple_Res(Xcp_PduType const * const pdu) {
    uint8_t  numElements = Xcp_GetByte(pdu, UINT8(1));
    uint8_t  bitOffset   = UINT8(0);
    uint8_t  elemSize    = UINT8(0);
    uint8_t  adddrExt    = UINT8(0);
    uint32_t address     = UINT32(0);
    uint8_t  daq_offset  = UINT8(0);
    uint8_t  idx         = UINT8(0);

    if (((numElements * UINT8(8)) + UINT8(2)) > XCP_MAX_CTO) {
        // To many ODT entries to fit into one XCP frame.
        Xcp_SendResult(ERR_OUT_OF_RANGE);
        return;
    }
    DBG_TRACE("WRITE_DAQ_MULTIPLE [numElements: 0x%08x]\n\r", numElements);
    XCP_ASSERT_DAQ_STOPPED();
    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);
        #if XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON
    /* WRITE_DAQ is only possible for elements in configurable DAQ lists. */
    if (Xcp_State.daqPointer.daqList < XcpDaq_PredefinedListCount) {
        Xcp_SendResult(ERR_WRITE_PROTECTED);
        return;
    }
        #endif /* XCP_DAQ_ENABLE_PREDEFINED_LISTS */
    for (idx = UINT8(0); idx < numElements; ++idx) {
        daq_offset = (idx * UINT8(8)) + UINT8(2);
        bitOffset  = Xcp_GetByte(pdu, daq_offset + UINT8(0));
        elemSize   = Xcp_GetByte(pdu, daq_offset + UINT8(1));
        address    = Xcp_GetDWord(pdu, daq_offset + UINT8(2));
        adddrExt   = Xcp_GetByte(pdu, daq_offset + UINT8(6));
        XcpDaq_WriteEntry(bitOffset, elemSize, adddrExt, address);
    }
    Xcp_PositiveResponse();
}
    #endif /* XCP_ENABLE_WRITE_DAQ_MULTIPLE */

    #if XCP_ENABLE_SET_DAQ_LIST_MODE == XCP_ON
XCP_STATIC void Xcp_SetDaqListMode_Res(Xcp_PduType const * const pdu) {
    const uint8_t                mode               = Xcp_GetByte(pdu, UINT8(1));
    const XcpDaq_ListIntegerType daqListNumber      = (XcpDaq_ListIntegerType)Xcp_GetWord(pdu, UINT8(2));
    const uint16_t               eventChannelNumber = Xcp_GetWord(pdu, UINT8(4));
    const uint8_t                prescaler          = Xcp_GetByte(pdu, UINT8(6));
    const uint8_t                priority           = Xcp_GetByte(pdu, UINT8(7));

    DBG_TRACE(
        "SET_DAQ_LIST_MODE [mode: 0x%02x daq: %03u event: %03u prescaler: "
        "%03u priority: %03u]\n\r",
        mode, daqListNumber, eventChannelNumber, prescaler, priority
    );
    XCP_ASSERT_DAQ_STOPPED();
    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);

    /* Validate DAQ list index against configured lists to avoid config-dependent faults */
    if (daqListNumber >= XcpDaq_GetListCount()) {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    }

        #if XCP_ENABLE_STIM == XCP_OFF
    if ((mode & XCP_DAQ_LIST_MODE_DIRECTION) == XCP_DAQ_LIST_MODE_DIRECTION) {
        Xcp_ErrorResponse(UINT8(ERR_CMD_SYNTAX));
        return;
    }
        #endif /* XCP_ENABLE_STIM */
        /*
        The master is not allowed to set the ALTERNATING flag and the TIMESTAMP flag at
        the same time.
        */
        #if XCP_DAQ_ALTERNATING_SUPPORTED == XCP_OFF
    if ((mode & XCP_DAQ_LIST_MODE_ALTERNATING) == XCP_DAQ_LIST_MODE_ALTERNATING) {
        Xcp_ErrorResponse(UINT8(ERR_CMD_SYNTAX));
        return;
    }
        #endif /* XCP_DAQ_ENABLE_ALTERNATING */
        #if XCP_DAQ_PRIORITIZATION_SUPPORTED == XCP_OFF
            /* Needs to be 0 */

            #if 0  // Ignored for now.
    if (priority > UINT8(0)) {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    }
            #endif

        #endif /* XCP_DAQ_ENABLE_PRIORITIZATION */
        #if XCP_DAQ_PRESCALER_SUPPORTED == XCP_OFF
    /* Needs to be 1 */
    if (prescaler > UINT8(1)) {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    }
        #endif /* XCP_DAQ_ENABLE_PRESCALER */

    XcpDaq_SetListMode(daqListNumber, mode, eventChannelNumber, prescaler, priority);

    Xcp_PositiveResponse();
}
    #endif /* XCP_ENABLE_SET_DAQ_LIST_MODE */

    #if XCP_ENABLE_GET_DAQ_LIST_MODE == XCP_ON
XCP_STATIC void Xcp_GetDaqListMode_Res(Xcp_PduType const * const pdu) {
    uint8_t                      currentMode   = UINT8(0);
    const XcpDaq_ListIntegerType daqListNumber = (XcpDaq_ListIntegerType)Xcp_GetWord(pdu, UINT8(2));

    DBG_TRACE("GET_DAQ_LIST_MODE\n\r");
    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);

    /* Map the internal list mode to the GET_DAQ_LIST_MODE response bits
     * (RESUME, RUNNING, PID_OFF, TIMESTAMP, DIRECTION, SELECTED). */
    if (!XcpDaq_GetCurrentListMode(daqListNumber, &currentMode)) {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    }

    Xcp_Send8(
        UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_RES), currentMode, UINT8(0), UINT8(0),

        // XCP_LOBYTE(UINT16(XCP_DAQ_MAX_EVENT_CHANNEL)), XCP_HIBYTE(UINT16(XCP_DAQ_MAX_EVENT_CHANNEL)),

        UINT8(0),  // WORD    Current Event Channel Number
        UINT8(0),
        UINT8(1),  // BYTE    Current Prescaler
        UINT8(0)   // BYTE    Current DAQ list Priority
    );
}
    #endif /* XCP_ENABLE_GET_DAQ_LIST_MODE */

XCP_STATIC void Xcp_StartStopDaqList_Res(Xcp_PduType const * const pdu) {
    const uint8_t                mode          = Xcp_GetByte(pdu, UINT8(1));
    XcpDaq_ODTIntegerType        firstPid      = (XcpDaq_ODTIntegerType)0;
    const XcpDaq_ListIntegerType daqListNumber = (XcpDaq_ListIntegerType)Xcp_GetWord(pdu, UINT8(2));

    DBG_TRACE("START_STOP_DAQ_LIST [mode: 0x%02x daq: %03u]\n\r", mode, daqListNumber);
    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);

    if (daqListNumber >= XcpDaq_GetListCount()) {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
        return;
    }

    if (mode > 2) {
        Xcp_ErrorResponse(UINT8(ERR_MODE_NOT_VALID));
        return;
    }

    XcpDaq_StartStopSingleList(daqListNumber, mode);
    XcpDaq_GetFirstPid(daqListNumber, &firstPid);

    Xcp_Send8(UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_RES), firstPid, UINT8(0), UINT8(0), UINT8(0), UINT8(0), UINT8(0), UINT8(0));
}

XCP_STATIC

void Xcp_StartStopSynch_Res(Xcp_PduType const * const pdu) {
    const uint8_t mode = Xcp_GetByte(pdu, UINT8(1));

    DBG_TRACE("START_STOP_SYNCH [mode: 0x%02x]\n\r", mode);
    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);

    if (mode > 3) {
        Xcp_ErrorResponse(UINT8(ERR_MODE_NOT_VALID));
        return;
    }
    if ((mode == 3) || (mode == 2)) {
        XcpDaq_StartStopSynch(2);
    } else {
        XcpDaq_StartStopSynch(mode);
    }

    Xcp_PositiveResponse();
}

    #if XCP_ENABLE_GET_DAQ_PROCESSOR_INFO == XCP_ON

XCP_STATIC

void Xcp_GetDaqProcessorInfo_Res(Xcp_PduType const * const pdu) {
    uint8_t                properties = UINT8(0);
    XcpDaq_ListIntegerType listCount  = (XcpDaq_ListIntegerType)0;

    DBG_TRACE("GET_DAQ_PROCESSOR_INFO\n\r");
    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);

    XcpDaq_GetProperties(&properties);
    listCount = XcpDaq_GetListCount();

    Xcp_Send8(
        UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_RES), properties, Xcp_WordByte(listCount, 0), Xcp_WordByte(listCount, 1),
        Xcp_WordByte(UINT16(XCP_DAQ_MAX_EVENT_CHANNEL), 0), Xcp_WordByte(UINT16(XCP_DAQ_MAX_EVENT_CHANNEL), 1),
        #if XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON
        XcpDaq_PredefinedListCount,
        #else
        UINT8(0),
        #endif /* XCP_DAQ_ENABLE_PREDEFINED_LISTS */
        UINT8(0)
    );
}

    #endif /* XCP_ENABLE_GET_DAQ_PROCESSOR_INFO */

    #if XCP_ENABLE_GET_DAQ_LIST_INFO == XCP_ON

XCP_STATIC

void Xcp_GetDaqListInfo_Res(Xcp_PduType const * const pdu) {
    const XcpDaq_ListIntegerType daqListNumber = (XcpDaq_ListIntegerType)Xcp_GetWord(pdu, UINT8(2));
        #if XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON
    XcpDaq_ListConfigurationType const *listConf = XCP_NULL;
        #endif
    /*    XcpDaq_ListStateType * listState = XCP_NULL;*/
    uint8_t properties = UINT8(0x00);

    DBG_TRACE("GET_DAQ_LIST_INFO [daq: %u] \n\r", daqListNumber);
    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);

    if (daqListNumber >= XcpDaq_GetListCount()) {
        Xcp_ErrorResponse(UINT8(ERR_OUT_OF_RANGE));
    }
        #if XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON
    listConf = XcpDaq_GetListConfiguration(daqListNumber);
        #endif

    properties |= DAQ_LIST_PROPERTY_PREDEFINED;  /* Hardcoded for now. */
    properties |= DAQ_LIST_PROPERTY_EVENT_FIXED; /* "                " */
    properties |= DAQ_LIST_PROPERTY_DAQ;         /* "                " */

        #if XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON
    properties |= DAQ_LIST_PROPERTY_PACKED; /* XCP 1.4: Packed Mode supported */
        #endif                              /* XCP_DAQ_ENABLE_PACKED_MODE */

        #if XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON
    Xcp_Send8(
        UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_RES), properties, listConf->numOdts, 0, /* Hardcoded for now. */
        0,                                                                            /* Hardcoded for now. */
        UINT8(0), UINT8(0), UINT8(0)
    );
        #else
    Xcp_ErrorResponse(UINT8(ERR_CMD_SYNTAX));
        #endif /* XCP_DAQ_ENABLE_PREDEFINED_LISTS */
}

    #endif /* XCP_ENABLE_GET_DAQ_LIST_INFO */

    #if XCP_ENABLE_FREE_DAQ == XCP_ON

XCP_STATIC

void Xcp_FreeDaq_Res(Xcp_PduType const * const pdu) {
    DBG_TRACE("FREE_DAQ\n\r");
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);
    XCP_ASSERT_PGM_IDLE();
    Xcp_SendResult(XcpDaq_Free());
}

    #endif /* XCP_ENABLE_FREE_DAQ */

    #if XCP_ENABLE_ALLOC_DAQ == XCP_ON

XCP_STATIC

void Xcp_AllocDaq_Res(Xcp_PduType const * const pdu) {
    XcpDaq_ListIntegerType daqCount = (XcpDaq_ListIntegerType)0;

    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);
    daqCount = (XcpDaq_ListIntegerType)Xcp_GetWord(pdu, UINT8(2));
    DBG_TRACE("ALLOC_DAQ [count: %u] \n\r", daqCount);
    Xcp_SendResult(XcpDaq_Alloc(daqCount));
}

    #endif

    #if XCP_ENABLE_ALLOC_ODT == XCP_ON

XCP_STATIC

void Xcp_AllocOdt_Res(Xcp_PduType const * const pdu) {
    XcpDaq_ListIntegerType daqListNumber = (XcpDaq_ListIntegerType)0;
    XcpDaq_ODTIntegerType  odtCount      = (XcpDaq_ODTIntegerType)0;

    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);
    daqListNumber = (XcpDaq_ListIntegerType)Xcp_GetWord(pdu, UINT8(2));
    odtCount      = Xcp_GetByte(pdu, UINT8(4));
    DBG_TRACE("ALLOC_ODT [daq: %u count: %u] \n\r", daqListNumber, odtCount);
    Xcp_SendResult(XcpDaq_AllocOdt(daqListNumber, odtCount));
}

    #endif /* XCP_ENABLE_ALLOC_ODT */

    #if XCP_ENABLE_ALLOC_ODT_ENTRY == XCP_ON

XCP_STATIC

void Xcp_AllocOdtEntry_Res(Xcp_PduType const * const pdu) {
    XcpDaq_ListIntegerType     daqListNumber   = (XcpDaq_ListIntegerType)0;
    XcpDaq_ODTIntegerType      odtNumber       = (XcpDaq_ODTIntegerType)0;
    XcpDaq_ODTEntryIntegerType odtEntriesCount = (XcpDaq_ODTEntryIntegerType)0;

    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);
    daqListNumber   = (XcpDaq_ListIntegerType)Xcp_GetWord(pdu, UINT8(2));
    odtNumber       = Xcp_GetByte(pdu, UINT8(4));
    odtEntriesCount = Xcp_GetByte(pdu, UINT8(5));
    DBG_TRACE("ALLOC_ODT_ENTRY: [daq: %u odt: %u count: %u]\n\r", daqListNumber, odtNumber, odtEntriesCount);
    Xcp_SendResult(XcpDaq_AllocOdtEntry(daqListNumber, odtNumber, odtEntriesCount));
}

    #endif /* XCP_ENABLE_ALLOC_ODT_ENTRY */

    #if XCP_ENABLE_GET_DAQ_CLOCK == XCP_ON

XCP_STATIC

void Xcp_GetDaqClock_Res(Xcp_PduType const * const pdu) {
    uint32_t timestamp = UINT32(0);

    XCP_ASSERT_PGM_IDLE();
        #if XCP_DAQ_CLOCK_ACCESS_ALWAYS_SUPPORTED == XCP_OFF
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);
        #endif /* XCP_DAQ_ENABLE_CLOCK_ACCESS_ALWAYS */

    timestamp = XcpHw_GetTimerCounter();
    DBG_TRACE("GET_DAQ_CLOCK [timestamp: %u]\n\r", timestamp);

        #if defined(XCP_ENABLE_TIME_CORRELATION) && (XCP_ENABLE_TIME_CORRELATION == XCP_ON)
    if (XcpTimecorr_GetResponseFmt() >= XCP_TIMECORR_FMT_EXT_1) {
        /* Extended mode: send EV_TIME_SYNC event packet instead of legacy response */
        XcpTimecorr_SendTimeSyncEvent(XCP_TIMECORR_TRIG_HW);
        return;
    }
        #endif /* XCP_ENABLE_TIME_CORRELATION */

    /* Legacy mode response */
    Xcp_Send8(
        UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(0), UINT8(0), UINT8(0), Xcp_DWordByte(timestamp, 0),
        Xcp_DWordByte(timestamp, 1), Xcp_DWordByte(timestamp, 2), Xcp_DWordByte(timestamp, 3)
    );
}

    #endif /* XCP_ENABLE_GET_DAQ_CLOCK */

    #if defined(XCP_ENABLE_TIME_CORRELATION) && (XCP_ENABLE_TIME_CORRELATION == XCP_ON)
XCP_STATIC void Xcp_TimeCorrelationProperties_Res(Xcp_PduType const * const pdu) {
    XcpTimecorr_HandleTimeCorrelationProperties(pdu);
}
    #endif /* XCP_ENABLE_TIME_CORRELATION */

    #if XCP_ENABLE_GET_DAQ_RESOLUTION_INFO == XCP_ON

XCP_STATIC

void Xcp_GetDaqResolutionInfo_Res(Xcp_PduType const * const pdu) {
    DBG_TRACE("GET_DAQ_RESOLUTION_INFO\n\r");
    XCP_ASSERT_PGM_IDLE();
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);

    Xcp_Send8(
        UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(1), /* Granularity for size of ODT entry (DIRECTION = DAQ) */
        UINT8(XCP_DAQ_MAX_ODT_ENTRY_SIZE),                    /* Maximum size of ODT entry (DIRECTION = DAQ) */
        UINT8(1),                                             /* Granularity for size of ODT entry (DIRECTION = STIM) */
        UINT8(XCP_DAQ_MAX_ODT_ENTRY_SIZE),                    /* Maximum size of ODT entry (DIRECTION = STIM) */
        UINT8(0x34),                                          /* Timestamp unit and size */
        UINT8(1),                                             /* Timestamp ticks per unit (WORD) */
        UINT8(0)
    );
}

    #endif /* XCP_ENABLE_GET_DAQ_RESOLUTION_INFO */

    #if XCP_ENABLE_GET_DAQ_EVENT_INFO == XCP_ON

XCP_STATIC

void Xcp_GetDaqEventInfo_Res(Xcp_PduType const * const pdu) {
    uint16_t                eventChannel = Xcp_GetWord(pdu, UINT8(2));
    uint8_t                 nameLen      = UINT8(0);
    XcpDaq_EventType const *event        = XCP_NULL;

    DBG_TRACE("GET_DAQ_EVENT_INFO [eventChannel: %d]\n\r", eventChannel);
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_DAQ);

    if (eventChannel >= UINT8(XCP_DAQ_MAX_EVENT_CHANNEL)) {
        Xcp_SendResult(ERR_OUT_OF_RANGE);
        return;
    }
    event = XcpDaq_GetEventConfiguration(eventChannel);
    if ((event->name == XCP_NULL) || (event->nameLen == UINT8(0))) {
        nameLen = UINT8(0);
    } else {
        nameLen = event->nameLen;
        Xcp_SetMta(Xcp_GetNonPagedAddress(event->name));
    }

    Xcp_Send8(
        UINT8(7), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(event->properties), /* DAQ_EVENT_PROPERTIES */
        UINT8(1),               /* maximum number of DAQ lists in this event channel */
        UINT8(nameLen),         /* EVENT_CHANNEL_NAME_LENGTH in bytes 0 – If not
                                                                 available */
        UINT8(event->cycle),    /* EVENT_CHANNEL_TIME_CYCLE 0 – Not cyclic */
        UINT8(event->timeunit), /* EVENT_CHANNEL_TIME_UNIT don’t care if
                                 Event channel time cycle = 0 */
        UINT8(0),               /* EVENT_CHANNEL_PRIORITY (FF highest) */
        UINT8(0)
    );
}

    #endif /* XCP_ENABLE_GET_DAQ_EVENT_INFO */

#endif /* XCP_ENABLE_DAQ_COMMANDS */

/*
**
** PGM Services.
**
*/
#if XCP_ENABLE_PGM_COMMANDS == XCP_ON

XCP_STATIC

void Xcp_ProgramStart_Res(Xcp_PduType const * const pdu) {
    DBG_TRACE("PROGRAM_START\n\r");
    XCP_ASSERT_UNLOCKED(XCP_RESOURCE_PGM);
    XCP_ASSERT_DAQ_STOPPED();
    XcpPgm_SetProcessorState(XCP_PGM_ACTIVE);

    Xcp_Send8(
        UINT8(7), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(0), /* Reserved */
        UINT8(0),                                             /* COMM_MODE_PGM */
        UINT8(XCP_MAX_CTO),                                   /* MAX_CTO_PGM [BYTES]Maximum CTO size for PGM */
        UINT8(XCP_MAX_BS_PGM),                                /* MAX_BS_PGM */
        UINT8(XCP_MIN_ST_PGM),                                /* MIN_ST_PGM */
        UINT8(0),                                             /* QUEUE_SIZE_PGM */
        UINT8(0)
    );
}

XCP_STATIC

void Xcp_ProgramClear_Res(Xcp_PduType const * const pdu) {
    uint8_t  mode       = Xcp_GetByte(pdu, UINT8(1));
    uint32_t clearRange = Xcp_GetDWord(pdu, UINT8(4));

    DBG_TRACE("PROGRAM_CLEAR [mode: %d clearRange: 0x%08x]\n\r", mode, clearRange);
    XCP_ASSERT_PGM_ACTIVE();

    Xcp_PositiveResponse();
}

XCP_STATIC

void Xcp_Program_Res(Xcp_PduType const * const pdu) {
    uint8_t     len = Xcp_GetByte(pdu, UINT8(1));
    Xcp_MtaType src = { 0 };

    DBG_TRACE("PROGRAM [len: %u]\n\r", len);

    XCP_ASSERT_PGM_ACTIVE();
    XCP_CHECK_MEMORY_ACCESS(Xcp_State.mta, len, XCP_MEM_ACCESS_WRITE, (bool)XCP_TRUE);
    src.address = (Xcp_PointerSizeType)pdu->data + 2;
    src.ext     = UINT8(0);
    //    Xcp_CopyMemory(Xcp_State.mta, src, (uint32_t)len);

    XCP_INCREMENT_MTA(len);

    Xcp_PositiveResponse();
}

XCP_STATIC

void Xcp_ProgramReset_Res(Xcp_PduType const * const pdu) {
    DBG_TRACE("PROGRAM_RESET\n\r");
    XCP_ASSERT_PGM_ACTIVE();

    XcpPgm_SetProcessorState(XCP_PGM_IDLE);
    Xcp_PositiveResponse();
}

    #if XCP_ENABLE_GET_PGM_PROCESSOR_INFO == XCP_ON

XCP_STATIC

void Xcp_GetPgmProcessorInfo_Res(Xcp_PduType const * const pdu) {
    DBG_TRACE("GET_PGM_PROCESSOR_INFO\n\r");
    /* XCP_ASSERT_UNLOCKED(XCP_RESOURCE_PGM); */

    Xcp_Send8(
        UINT8(3), UINT8(XCP_PACKET_IDENTIFIER_RES), XCP_PGM_PROPERIES, /* PGM_PROPERTIES */
        XCP_MAX_SECTOR_PGM,                                            /* MAX_SECTOR */
        UINT8(0), UINT8(0), UINT8(0), UINT8(0), UINT8(0)
    );
}

    #endif /* XCP_ENABLE_GET_PGM_PROCESSOR_INFO */

    #if XCP_ENABLE_GET_SECTOR_INFO == XCP_ON

XCP_STATIC

void Xcp_GetSectorInfo_Res(Xcp_PduType const * const pdu) {
    uint8_t mode         = Xcp_GetByte(pdu, UINT8(1));
    uint8_t sectorNumber = Xcp_GetByte(pdu, UINT8(2));

    DBG_TRACE("GET_SECTOR_INFO [sectorNumber: %d mode :%d]\n\r", sectorNumber, mode);

    /* XCP_ASSERT_UNLOCKED(XCP_RESOURCE_PGM); */

    if (sectorNumber >= XCP_MAX_SECTOR_PGM) {
        Xcp_SendResult(ERR_SEGMENT_NOT_VALID);
        return;
    }

    if (mode == UINT8(0)) {
        /* Start-Address */
    } else if (mode == UINT8(1)) {
        /* Length */
    } else {
        Xcp_SendResult(ERR_MODE_NOT_VALID);
        return;
    }

    Xcp_Send8(
        UINT8(8), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(sectorNumber * 2), /* Clear Sequence Number */
        UINT8((sectorNumber * 2) + 1),                                       /* Program Sequence Number */
        UINT8(0),                                                            /* Programming method */
        UINT8(0),                                                            /* SECTOR_INFO - DWORD*/
        UINT8(0), UINT8(0), UINT8(0)
    );
}

    #endif /* XCP_ENABLE_GET_SECTOR_INFO */

    #if XCP_ENABLE_PROGRAM_PREPARE == XCP_ON

XCP_STATIC

void Xcp_ProgramPrepare_Res(Xcp_PduType const * const pdu) {
    uint16_t codeSize = Xcp_GetWord(pdu, UINT8(2));

    DBG_TRACE("PROGRAM_PREPARE [codeSize: %d]\n\r", codeSize);
    XCP_ASSERT_PGM_ACTIVE();

    Xcp_PositiveResponse();
}

    #endif /* XCP_ENABLE_PROGRAM_PREPARE */

    #if XCP_ENABLE_PROGRAM_FORMAT == XCP_ON
XCP_STATIC

void Xcp_ProgramFormat_Res(Xcp_PduType const * const pdu) {
    uint8_t compressionMethod = Xcp_GetByte(pdu, UINT8(1));
    uint8_t encryptionMethod  = Xcp_GetByte(pdu, UINT8(2));
    uint8_t programmingMethod = Xcp_GetByte(pdu, UINT8(3));
    uint8_t accessMethod      = Xcp_GetByte(pdu, UINT8(4));

    DBG_TRACE(
        "PROGRAM_FORMAT [compression: %d encryption: %d programming: %d "
        "access: %d]\n\r",
        compressionMethod, encryptionMethod, programmingMethod, accessMethod
    );
    XCP_ASSERT_PGM_ACTIVE();

    Xcp_PositiveResponse();
}
    #endif /* XCP_ENABLE_PROGRAM_FORMAT */

    #if XCP_ENABLE_PROGRAM_NEXT == XCP_ON
XCP_STATIC

void Xcp_ProgramNext_Res(Xcp_PduType const * const pdu) {
    DBG_TRACE("PROGRAM_NEXT\n\r");
    XCP_ASSERT_PGM_ACTIVE();

    Xcp_PositiveResponse();
}
    #endif /* XCP_ENABLE_PROGRAM_NEXT */

    #if XCP_ENABLE_PROGRAM_MAX == XCP_ON
XCP_STATIC

void Xcp_ProgramMax_Res(Xcp_PduType const * const pdu) {
    DBG_TRACE("PROGRAM_MAX\n\r");
    XCP_ASSERT_PGM_ACTIVE();

    Xcp_PositiveResponse();
}
    #endif /* XCP_ENABLE_PROGRAM_MAX */

    #if XCP_ENABLE_PROGRAM_VERIFY == XCP_ON
XCP_STATIC

void Xcp_ProgramVerify_Res(Xcp_PduType const * const pdu) {
    DBG_TRACE("PROGRAM_VERIFY\n\r");
    XCP_ASSERT_PGM_ACTIVE();

    Xcp_PositiveResponse();
}
    #endif /* XCP_ENABLE_PROGRAM_VERIFY */

#endif /* XCP_ENABLE_PGM_COMMANDS */

/*
**  Helpers.
*/
XCP_STATIC

void Xcp_SendResult(Xcp_ReturnType result) {
    if (result == ERR_SUCCESS) {
        Xcp_PositiveResponse();
    } else {
        Xcp_ErrorResponse(UINT8(result));
    }
}

#if 0
void Xcp_WriteMemory(void *dest, void *src, uint16_t count) {
    XcpUtl_MemCopy(dest, src, UINT32(count));
}
#endif

bool Xcp_MapMemory(Xcp_MtaType *dst, Xcp_MtaType const *src) {
    *dst = *src;
#if XCP_ENABLE_ADDRESS_MAPPER == XCP_ON
    {
        Xcp_MemoryMappingResultType res = Xcp_HookFunction_AddressMapper(dst, src);

        if (res == XCP_MEMORY_MAPPED) {
            return XCP_TRUE;
        }
        if (res == XCP_MEMORY_NOT_MAPPED) {
            return XCP_FALSE;
        }
        return XCP_FALSE;
    }
#else
    return XCP_TRUE;
#endif /* XCP_ENABLE_ADDRESS_MAPPER */
}

#if XCP_REPLACE_STD_COPY_MEMORY == XCP_OFF

void Xcp_CopyMemory(Xcp_MtaType dst, Xcp_MtaType src, uint32_t len) {
    Xcp_MtaType tmpD = { 0 };
    Xcp_MtaType tmpS = { 0 };

    if (!Xcp_MapMemory(&tmpD, &dst) || !Xcp_MapMemory(&tmpS, &src)) {
        return;
    }
    XcpUtl_MemCopy((void *)tmpD.address, (void const *)tmpS.address, len);
}

#endif /* XCP_REPLACE_STD_COPY_MEMORY */

uint8_t Xcp_GetByte(Xcp_PduType const * const pdu, uint8_t offs) {
    return (*(pdu->data + offs));
}

uint8_t Xcp_GetByteOrder(void) {
    const uint16_t one = UINT16(1);
    return (*(const unsigned char *)&one == 1u) ? XCP_BYTE_ORDER_INTEL : XCP_BYTE_ORDER_MOTOROLA;
}

uint8_t Xcp_WordByte(uint16_t value, uint8_t index) {
    return ((const unsigned char *)&value)[index];
}

uint8_t Xcp_DWordByte(uint32_t value, uint8_t index) {
    return ((const unsigned char *)&value)[index];
}

uint16_t Xcp_GetWord(Xcp_PduType const * const pdu, uint8_t offs) {
    uint16_t value;
    XcpUtl_MemCopy(&value, pdu->data + offs, sizeof(value));
    return value;
}

uint32_t Xcp_GetDWord(Xcp_PduType const * const pdu, uint8_t offs) {
    uint32_t value;
    XcpUtl_MemCopy(&value, pdu->data + offs, sizeof(value));
    return value;
}

void Xcp_SetByte(Xcp_PduType const * const pdu, uint8_t offs, uint8_t value) {
    (*(pdu->data + offs)) = value;
}

void Xcp_SetWord(Xcp_PduType const * const pdu, uint8_t offs, uint16_t value) {
    XcpUtl_MemCopy(pdu->data + offs, &value, sizeof(value));
}

void Xcp_SetDWord(Xcp_PduType const * const pdu, uint8_t offs, uint32_t value) {
    XcpUtl_MemCopy(pdu->data + offs, &value, sizeof(value));
}

#if XCP_ENABLE_RESOURCE_PROTECTION == XCP_ON
XCP_STATIC bool Xcp_IsProtected(uint8_t resource) {
    return ((Xcp_State.resourceProtection & resource) == resource);
}
#else

XCP_STATIC bool Xcp_IsProtected(uint8_t resource) {
    return XCP_FALSE;
}

#endif /* XCP_ENABLE_RESOURCE_PROTECTION */

void Xcp_SetBusy(bool enable) {
    XCP_ENTER_CRITICAL();
    Xcp_State.busy = enable;
    XCP_LEAVE_CRITICAL();
}

bool Xcp_IsBusy(void) {
    return Xcp_State.busy;
}

Xcp_StateType *Xcp_GetState(void) {
    Xcp_StateType *tState = XCP_NULL;

    XCP_DAQ_ENTER_CRITICAL();
    tState = &Xcp_State;
    XCP_DAQ_LEAVE_CRITICAL();

    return tState;
}

XCP_STATIC

void Xcp_PositiveResponse(void) {
    Xcp_Send8(UINT8(1), UINT8(XCP_PACKET_IDENTIFIER_RES), UINT8(0), UINT8(0), UINT8(0), UINT8(0), UINT8(0), UINT8(0), UINT8(0));
}

XCP_STATIC

/*
 * Maps an XCP error code to its error severity. Error severity and XCP
 * error codes are different concepts; only severity S3 (fatal) forces a
 * transition into DISCONNECTED (STATE-011).
 */
XcpSm_SeverityType Xcp_GetErrorSeverity(uint8_t errorCode) {
    XcpSm_SeverityType severity;

    switch (errorCode) {
        case UINT8(ERR_VERIFY):
        case UINT8(ERR_RESOURCE_TEMPORARY_NOT_ACCESSIBLE):
        case UINT8(ERR_TIMECORR_STATE_CHANGE):
            severity = XCP_SM_SEVERITY_FATAL;
            break;
        default:
            /* All remaining XCP error codes are S2 (error); S0/S1 do not
             * occur as command error responses. */
            severity = XCP_SM_SEVERITY_ERROR;
            break;
    }
    return severity;
}

XCP_STATIC

void Xcp_ErrorResponse(uint8_t errorCode) {
    Xcp_Send8(
        UINT8(2), UINT8(XCP_PACKET_IDENTIFIER_ERR), UINT8(errorCode), UINT8(0), UINT8(0), UINT8(0), UINT8(0), UINT8(0), UINT8(0)
    );

    /* STATE-010/011: nonfatal severities leave the top-level state
     * unchanged; a fatal error forces DISCONNECTED. The transition is
     * centralized here so individual command handlers never modify the
     * top-level state directly. */
    if (Xcp_GetErrorSeverity(errorCode) == XCP_SM_SEVERITY_FATAL) {
        XcpSm_TransitionResultType result = XcpSm_Dispatch(XCP_SM_EVENT_ERROR, XCP_SM_SEVERITY_FATAL);

        if (result.changed == (bool)XCP_TRUE) {
            Xcp_State.connected = (bool)XCP_FALSE;
            Xcp_Disconnect();
        }
    }
}

XCP_STATIC

void Xcp_BusyResponse(void) {
#if XCP_ENABLE_STATISTICS == XCP_ON
    Xcp_State.statistics.crosBusy++;
#endif /* XCP_ENABLE_STATISTICS */
    Xcp_ErrorResponse(ERR_CMD_BUSY);
}

#if (XCP_ENABLE_SERVICE_REQUEST_API == XCP_ON) || (XCP_ENABLE_EVENT_PACKET_API)

XCP_STATIC

void Xcp_SendSpecialPacket(uint8_t packetType, uint8_t code, uint8_t const * const data, uint8_t dataLength) {
    uint8_t *dataOut     = Xcp_GetCtoOutPtr();
    uint8_t  frameLength = UINT8(0);
    uint8_t  idx         = UINT8(0);

    dataLength = XCP_MIN(XCP_MAX_CTO - 2, dataLength); /* Silently truncate. */

    #if XCP_ON_CAN_MAX_DLC_REQUIRED == XCP_ON
    frameLength = XCP_MAX_CTO;
    #else
    frameLength = dataLength + 2;
    #endif /* XCP_ON_CAN_MAX_DLC_REQUIRED */
    Xcp_SetCtoOutLen(UINT16(frameLength));
    dataOut[0] = packetType;
    dataOut[1] = code;
    if (dataLength) {
        for (idx = UINT8(0); idx < dataLength; ++idx) {
            dataOut[2 + idx] = data[idx];
        }
    }
    Xcp_SendCto();
}

#endif

#if XCP_ENABLE_EVENT_PACKET_API == XCP_ON

void Xcp_SendEventPacket(uint8_t eventCode, uint8_t const * const eventInfo, uint8_t eventInfoLength) {
    Xcp_SendSpecialPacket(XCP_PACKET_IDENTIFIER_EV, eventCode, eventInfo, eventInfoLength);
}

#endif /* XCP_ENABLE_EVENT_PACKET_API */

#if XCP_ENABLE_SERVICE_REQUEST_API == XCP_ON
void Xcp_SendServiceRequestPacket(uint8_t serviceRequestCode, uint8_t const * const serviceRequest, uint8_t serviceRequestLength) {
    Xcp_SendSpecialPacket(XCP_PACKET_IDENTIFIER_SERV, serviceRequestCode, serviceRequest, serviceRequestLength);
}
#endif /* XCP_ENABLE_SERVICE_REQUEST_API */

#if 0
XCP_STATIC Xcp_MemoryMappingResultType Xcp_MapMemory(Xcp_MtaType const *src, Xcp_MtaType *dst) {
    Xcp_MemoryMappingResultType mappingResult;

    /*    FlsEmu_MemoryMapper(tmpAddr); */

    Xcp_MtaType dest;
    printf("addr: %x ext: %d\n", mta->address, mta->ext);
    if ((mta->address >= 0x4000) && (mta->address < 0x5000)) {
        mta->address = (0x00A90000 - 0x4000) + mta->address;
    }
    printf("MAPPED: addr: %x ext: %d\n", mta->address, mta->ext);
}
#endif

XCP_STATIC

void Xcp_Download_Copy(Xcp_PointerSizeType address, uint8_t ext, uint32_t len) {
    Xcp_MtaType src = { 0 };

    src.address = address;
    src.ext     = ext;
    Xcp_CopyMemory(Xcp_State.mta, src, len);
    XCP_INCREMENT_MTA(len);
}

#if XCP_ENABLE_PGM_COMMANDS == XCP_ON

void XcpPgm_SetProcessorState(XcpPgm_ProcessorStateType state) {
    Xcp_StateType *tmpState = { 0 };

    tmpState = Xcp_GetState();
    XCP_PGM_ENTER_CRITICAL();
    tmpState->pgmProcessor.state = state;
    XCP_PGM_LEAVE_CRITICAL();
}

#endif /* ENABLE_PGM_COMMANDS */

#if XCP_ENABLE_DAQ_COMMANDS == XCP_ON

#endif /* XCP_ENABLE_DAQ_COMMANDS */
