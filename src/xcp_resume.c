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
 * File: xcp_resume.c
 * Purpose:
 *   RESUME mode and persistent DAQ configuration (ASAM MCD-1 XCP 1.5.0,
 *   sections 4.1.7 and 5.3).
 *
 *   There is no generic persistence mechanism at this level. The target
 *   supplies the non-volatile storage through the Xcp_HookFunction_Persistence_*
 *   hooks (Flash/EEPROM with hardware-specific drivers, or the Flash/EEPROM
 *   emulator flsemu on desktop platforms). The backend stores and returns
 *   opaque record blobs; this module owns the record format, the DAQ
 *   configuration serialization, and the startup restoration.
 *
 *   Record format (version 1, all multi-byte fields little-endian; the
 *   record is internal slave storage, not a wire format):
 *
 *     [0..3]    magic 'X', 'C', 'P', 'V'
 *     [4]       format version (1)
 *     [5]       flags: bit0 = record valid, bit1 = RESUME configuration
 *     [6..7]    Session Configuration ID (uint16)
 *     [8..11]   payload length (uint32)
 *     [12..15]  payload checksum (uint32, zero-extended Xcp_ChecksumType)
 *     [16..]    payload
 *
 *   A stored record is replaced as a whole; CLEAR_DAQ_REQ writes a
 *   tombstone (valid flag cleared) instead of erasing, so backends do not
 *   need erase semantics. Resource unlock state is deliberately not
 *   persisted: the unlock state at power-up may differ from the state at
 *   the time of the storage request.
 *
 *   Payload (per stored DAQ list, in selection order):
 *
 *     uint8   mode (configuration bits only; SELECTED/STARTED/RESUME stripped)
 *     uint16  event channel number
 *     uint8   prescaler (default 1; applied only when PRESCALER is enabled)
 *     uint8   packed mode (default NOT_PACKED; applied only when PACKED_MODE is enabled)
 *     uint8   packed timestamp mode
 *     uint16  packed sample count (default 1)
 *     uint16  ODT count
 *     per ODT:
 *       uint16 ODT entry count
 *       per entry:
 *         Xcp_PointerSizeType address (sizeof() bytes, little-endian)
 *         uint8  address extension (0 when ADDR_EXT is disabled)
 *         uint32 element size
 *         uint8  bit offset (0 when BIT_OFFSET is disabled)
 */

/*!!! START-INCLUDE-SECTION !!!*/
#include "xcp.h"
#include "xcp_util.h"
/*!!! END-INCLUDE-SECTION !!!*/

#if XCP_ENABLE_RESUME_MODE == XCP_ON

    /*
     ** Private Options.
     */

    /* Fallback for hand-written configuration headers; generated configurations
     * receive the option from xcp_config_defaults.json. */
    #ifndef XCP_RESUME_STORAGE_BUFFER_SIZE
        #define XCP_RESUME_STORAGE_BUFFER_SIZE (512)
    #endif
    #if XCP_RESUME_STORAGE_BUFFER_SIZE < 16
        #error XCP_RESUME_STORAGE_BUFFER_SIZE must be at least 16 bytes.
    #endif
    #if (XCP_DAQ_ENABLE_TIMESTAMPING == XCP_ON) && (XCP_MAX_CTO < (4 + XCP_DAQ_TIMESTAMP_SIZE))
        #error XCP_MAX_CTO is too small for EV_RESUME_MODE.
    #elif XCP_MAX_CTO < 4
        #error XCP_MAX_CTO is too small for EV_RESUME_MODE.
    #endif

    /*
     ** Local Constants.
     */
    #define XCP_RESUME_RECORD_VERSION   UINT8(1)
    #define XCP_RESUME_FLAG_VALID       UINT8(0x01)
    #define XCP_RESUME_FLAG_RESUME      UINT8(0x02)
    #define XCP_RESUME_HEADER_SIZE      UINT8(16)
    #define XCP_RESUME_NO_EVENT_CHANNEL UINT16(0xffff)

    /* Bits that describe session state, not list configuration. */
    #define XCP_RESUME_STRIP_MODE_MASK                                                                                             \
        ((uint8_t)(XCP_DAQ_LIST_MODE_SELECTED | XCP_DAQ_LIST_MODE_STARTED | XCP_DAQ_LIST_MODE_RESUME_INTERNAL))

/*
 ** Local Types.
 */
typedef struct tagXcpResume_RuntimeType {
    bool     configurationValid;  /* a valid stored record was loaded at startup */
    bool     resumeConfiguration; /* the stored record is a RESUME configuration */
    bool     transportReady;      /* the physical communication channel is operational */
    bool     transferActive;      /* automatic DAQ/STIM transfer may run */
    bool     startupTransfer;     /* DAQ was started automatically at startup */
    bool     eventPending;
    uint16_t sessionConfigurationId;
} XcpResume_RuntimeType;

typedef struct tagXcpResume_WriterType {
    uint8_t *pos;
    uint8_t *end;
    bool     overflow;
} XcpResume_WriterType;

typedef struct tagXcpResume_StoredEntryType {
    Xcp_PointerSizeType address;
    uint8_t             ext;
    uint32_t            length;
    uint8_t             bitOffset;
} XcpResume_StoredEntryType;

typedef struct tagXcpResume_StoredOdtType {
    uint16_t numOdtEntries;
    uint16_t firstEntry; /* index into the flat entry snapshot */
} XcpResume_StoredOdtType;

typedef struct tagXcpResume_StoredListType {
    uint8_t  mode;
    uint16_t eventChannelNumber;
    uint8_t  prescaler;
    uint8_t  packedMode;
    uint8_t  packedTsMode;
    uint16_t packedSampleCount;
    uint16_t numOdts;
    uint16_t firstOdt; /* index into the flat ODT snapshot */
} XcpResume_StoredListType;

/*
 ** Local Variables.
 */
XCP_STATIC XcpResume_RuntimeType XcpResume_Runtime = { 0 };

/* The record buffer doubles as serialization workspace; the payload lives
 * behind the header so the record can be completed without overlap. */
XCP_STATIC uint8_t XcpResume_StorageBuffer[XCP_RESUME_STORAGE_BUFFER_SIZE];

/* Snapshots of the parsed stored configuration. The DAQ entity pool already
 * bounds the real configuration size; the snapshots scale with it. */
XCP_STATIC XcpResume_StoredListType  XcpResume_StoredLists[XCP_DAQ_MAX_DYNAMIC_ENTITIES];
XCP_STATIC XcpResume_StoredOdtType   XcpResume_StoredOdts[XCP_DAQ_MAX_DYNAMIC_ENTITIES];
XCP_STATIC XcpResume_StoredEntryType XcpResume_StoredEntries[XCP_DAQ_MAX_DYNAMIC_ENTITIES];
XCP_STATIC uint16_t                  XcpResume_StoredListCount  = UINT16(0);
XCP_STATIC uint16_t                  XcpResume_StoredOdtCount   = UINT16(0);
XCP_STATIC uint16_t                  XcpResume_StoredEntryCount = UINT16(0);

/*
 ** Local Function Prototypes.
 */
XCP_STATIC void XcpResumeWriter_Init(XcpResume_WriterType *writer, uint8_t *buffer, uint32_t capacity);

XCP_STATIC void XcpResumeWriter_WriteU8(XcpResume_WriterType *writer, uint8_t value);

XCP_STATIC void XcpResumeWriter_WriteU16(XcpResume_WriterType *writer, uint16_t value);

XCP_STATIC void XcpResumeWriter_WriteU32(XcpResume_WriterType *writer, uint32_t value);

XCP_STATIC void XcpResumeWriter_WritePointer(XcpResume_WriterType *writer, Xcp_PointerSizeType value);

XCP_STATIC bool XcpResume_ReadU8(uint8_t const **pos, uint8_t const *end, uint8_t *value);

XCP_STATIC bool XcpResume_ReadU16(uint8_t const **pos, uint8_t const *end, uint16_t *value);

XCP_STATIC bool XcpResume_ReadU32(uint8_t const **pos, uint8_t const *end, uint32_t *value);

XCP_STATIC bool XcpResume_ReadPointer(uint8_t const **pos, uint8_t const *end, Xcp_PointerSizeType *value);

XCP_STATIC uint32_t XcpResume_SerializePayload(uint8_t *buffer, uint32_t capacity);

XCP_STATIC bool XcpResume_WriteRecord(uint16_t sessionConfigurationId, bool resume, uint32_t payloadLength);

XCP_STATIC bool XcpResume_ParsePayload(uint8_t const *payload, uint32_t payloadLength);

XCP_STATIC bool XcpResume_RestoreSnapshot(void);

/*
 ** Local Functions.
 */
XCP_STATIC void XcpResumeWriter_Init(XcpResume_WriterType *writer, uint8_t *buffer, uint32_t capacity) {
    writer->pos      = buffer;
    writer->end      = buffer + capacity;
    writer->overflow = (bool)XCP_FALSE;
}

XCP_STATIC void XcpResumeWriter_WriteU8(XcpResume_WriterType *writer, uint8_t value) {
    if ((writer->pos >= writer->end) || (writer->end == XCP_NULL) || (writer->pos == XCP_NULL)) {
        writer->overflow = (bool)XCP_TRUE;
        return;
    }
    *writer->pos = value;
    writer->pos++;
}

XCP_STATIC void XcpResumeWriter_WriteU16(XcpResume_WriterType *writer, uint16_t value) {
    XcpResumeWriter_WriteU8(writer, XCP_LOBYTE(value));
    XcpResumeWriter_WriteU8(writer, XCP_HIBYTE(value));
}

XCP_STATIC void XcpResumeWriter_WriteU32(XcpResume_WriterType *writer, uint32_t value) {
    XcpResumeWriter_WriteU8(writer, (uint8_t)(value & UINT32(0xffu)));
    XcpResumeWriter_WriteU8(writer, (uint8_t)((value >> 8) & UINT32(0xffu)));
    XcpResumeWriter_WriteU8(writer, (uint8_t)((value >> 16) & UINT32(0xffu)));
    XcpResumeWriter_WriteU8(writer, (uint8_t)((value >> 24) & UINT32(0xffu)));
}

XCP_STATIC void XcpResumeWriter_WritePointer(XcpResume_WriterType *writer, Xcp_PointerSizeType value) {
    uint8_t idx;

    for (idx = UINT8(0); idx < (uint8_t)sizeof(Xcp_PointerSizeType); ++idx) {
        XcpResumeWriter_WriteU8(writer, (uint8_t)((value >> (UINT8(8) * idx)) & UINT32(0xffu)));
    }
}

XCP_STATIC bool XcpResume_ReadU8(uint8_t const **pos, uint8_t const *end, uint8_t *value) {
    if ((pos == XCP_NULL) || (*pos == XCP_NULL) || (end == XCP_NULL) || (*pos >= end)) {
        return XCP_FALSE;
    }
    *value = **pos;
    (*pos)++;
    return XCP_TRUE;
}

XCP_STATIC bool XcpResume_ReadU16(uint8_t const **pos, uint8_t const *end, uint16_t *value) {
    uint8_t low  = UINT8(0);
    uint8_t high = UINT8(0);

    if (!XcpResume_ReadU8(pos, end, &low) || !XcpResume_ReadU8(pos, end, &high)) {
        return XCP_FALSE;
    }
    *value = (uint16_t)((uint16_t)low | ((uint16_t)high << UINT8(8)));
    return XCP_TRUE;
}

XCP_STATIC bool XcpResume_ReadU32(uint8_t const **pos, uint8_t const *end, uint32_t *value) {
    uint32_t result = UINT32(0);
    uint8_t  idx;

    for (idx = UINT8(0); idx < UINT8(4); ++idx) {
        uint8_t byte = UINT8(0);

        if (!XcpResume_ReadU8(pos, end, &byte)) {
            return XCP_FALSE;
        }
        result |= ((uint32_t)byte) << (UINT8(8) * idx);
    }
    *value = result;
    return XCP_TRUE;
}

XCP_STATIC bool XcpResume_ReadPointer(uint8_t const **pos, uint8_t const *end, Xcp_PointerSizeType *value) {
    Xcp_PointerSizeType result = 0;
    uint8_t             idx;

    for (idx = UINT8(0); idx < (uint8_t)sizeof(Xcp_PointerSizeType); ++idx) {
        uint8_t byte = UINT8(0);

        if (!XcpResume_ReadU8(pos, end, &byte)) {
            return XCP_FALSE;
        }
        result |= ((Xcp_PointerSizeType)byte) << (UINT8(8) * idx);
    }
    *value = result;
    return XCP_TRUE;
}

/*
 * Serializes the DAQ lists selected with START_STOP_DAQ_LIST(Select) into
 * the buffer. Returns the payload length, or 0 when no list is selected,
 * the configuration is incomplete, or it does not fit into the buffer.
 */
XCP_STATIC uint32_t XcpResume_SerializePayload(uint8_t *buffer, uint32_t capacity) {
    XcpResume_WriterType                writer;
    XcpDaq_ListIntegerType              listCount;
    XcpDaq_ListIntegerType              listIdx;
    XcpDaq_ListIntegerType              odtIdx;
    XcpDaq_ODTEntryIntegerType          entryIdx;
    XcpDaq_ListStateType const         *listState;
    XcpDaq_ListConfigurationType const *listConf;
    XcpDaq_ODTType const               *odt;
    XcpDaq_ODTEntryType                 entry;
    uint16_t                            eventChannelNumber;
    uint16_t                            storedLists;
    uint8_t                             prescaler;
    uint8_t                             packedMode;
    uint8_t                             packedTsMode;
    uint16_t                            packedSampleCount;
    bool                                skippedList = (bool)XCP_FALSE;

    storedLists = UINT16(0);
    XcpResumeWriter_Init(&writer, buffer, capacity);
    listCount = XcpDaq_GetListCount();

    for (listIdx = UINT8(0); listIdx < listCount; ++listIdx) {
        listState = XcpDaq_GetListState(listIdx);

        if ((listState == XCP_NULL) || ((listState->mode & XCP_DAQ_LIST_MODE_SELECTED) == UINT8(0))) {
            skippedList = (bool)XCP_TRUE;
            continue; /* Only selected lists form the stored configuration. */
        }
        if (skippedList) {
            return UINT32(0); /* Compaction would change list numbers and DTO PIDs. */
        }
        if (storedLists >= (uint16_t)XCP_DAQ_MAX_DYNAMIC_ENTITIES) {
            return UINT32(0);
        }
        if (!XcpDaq_GetEventChannelForList(listIdx, &eventChannelNumber)) {
            /* A selected list without event channel is an incomplete
             * configuration; refuse to store it. */
            return UINT32(0);
        }

    #if XCP_DAQ_ENABLE_PRESCALER == XCP_ON
        prescaler = listState->prescaler;
    #else
        prescaler = UINT8(1);
    #endif /* XCP_DAQ_ENABLE_PRESCALER */
    #if XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON
        packedMode        = listState->packed_mode;
        packedTsMode      = listState->packed_ts_mode;
        packedSampleCount = listState->packed_sample_count;
    #else
        packedMode        = XCP_DAQ_PACKED_MODE_NOT_PACKED;
        packedTsMode      = UINT8(0);
        packedSampleCount = UINT16(1);
    #endif /* XCP_DAQ_ENABLE_PACKED_MODE */

        XcpResumeWriter_WriteU8(&writer, (uint8_t)(listState->mode & (uint8_t)~XCP_RESUME_STRIP_MODE_MASK));
        XcpResumeWriter_WriteU16(&writer, eventChannelNumber);
        XcpResumeWriter_WriteU8(&writer, prescaler);
        XcpResumeWriter_WriteU8(&writer, packedMode);
        XcpResumeWriter_WriteU8(&writer, packedTsMode);
        XcpResumeWriter_WriteU16(&writer, packedSampleCount);

        listConf = XcpDaq_GetListConfiguration(listIdx);
        if ((listConf == XCP_NULL) || (listConf->numOdts == UINT16(0))) {
            return UINT32(0);
        }
        XcpResumeWriter_WriteU16(&writer, listConf->numOdts);

        for (odtIdx = UINT8(0); odtIdx < listConf->numOdts; ++odtIdx) {
            odt = XcpDaq_GetOdt(listIdx, odtIdx);
            if ((odt == XCP_NULL) || (odt->numOdtEntries == UINT16(0))) {
                return UINT32(0);
            }
            XcpResumeWriter_WriteU16(&writer, odt->numOdtEntries);

            for (entryIdx = UINT8(0); entryIdx < odt->numOdtEntries; ++entryIdx) {
                entry = XcpDaq_GetOdtEntryValues(listIdx, odtIdx, entryIdx);
                XcpResumeWriter_WritePointer(&writer, entry.mta.address);
    #if XCP_DAQ_ENABLE_ADDR_EXT == XCP_ON
                XcpResumeWriter_WriteU8(&writer, entry.mta.ext);
    #else
                XcpResumeWriter_WriteU8(&writer, UINT8(0));
    #endif /* XCP_DAQ_ENABLE_ADDR_EXT */
                XcpResumeWriter_WriteU32(&writer, entry.length);
    #if XCP_DAQ_ENABLE_BIT_OFFSET == XCP_ON
                XcpResumeWriter_WriteU8(&writer, entry.bitOffset);
    #else
                XcpResumeWriter_WriteU8(&writer, UINT8(0));
    #endif /* XCP_DAQ_ENABLE_BIT_OFFSET */
            }
        }
        storedLists++;
    }

    if ((storedLists == UINT16(0)) || writer.overflow) {
        return UINT32(0);
    }
    return (uint32_t)(writer.pos - buffer);
}

/*
 * Builds a complete record in XcpResume_StorageBuffer and hands it to the
 * persistence backend. The payload must already sit behind the header
 * area. A zero payloadLength writes a tombstone (valid flag cleared).
 */
XCP_STATIC bool XcpResume_WriteRecord(uint16_t sessionConfigurationId, bool resume, uint32_t payloadLength) {
    XcpResume_WriterType writer;
    Xcp_ChecksumType     checksum;

    if ((payloadLength + (uint32_t)XCP_RESUME_HEADER_SIZE) > (uint32_t)sizeof(XcpResume_StorageBuffer)) {
        return XCP_FALSE;
    }

    checksum =
        Xcp_CalculateChecksum(XcpResume_StorageBuffer + XCP_RESUME_HEADER_SIZE, payloadLength, (Xcp_ChecksumType)0, (bool)XCP_TRUE);

    XcpResumeWriter_Init(&writer, XcpResume_StorageBuffer, (uint32_t)XCP_RESUME_HEADER_SIZE);
    XcpResumeWriter_WriteU8(&writer, UINT8('X'));
    XcpResumeWriter_WriteU8(&writer, UINT8('C'));
    XcpResumeWriter_WriteU8(&writer, UINT8('P'));
    XcpResumeWriter_WriteU8(&writer, UINT8('V'));
    XcpResumeWriter_WriteU8(&writer, XCP_RESUME_RECORD_VERSION);
    XcpResumeWriter_WriteU8(
        &writer, (uint8_t)(XCP_RESUME_FLAG_VALID | ((resume == (bool)XCP_TRUE) ? XCP_RESUME_FLAG_RESUME : UINT8(0)))
    );
    XcpResumeWriter_WriteU16(&writer, sessionConfigurationId);
    XcpResumeWriter_WriteU32(&writer, payloadLength);
    XcpResumeWriter_WriteU32(&writer, (uint32_t)checksum);
    if (writer.overflow) {
        return XCP_FALSE;
    }

    return Xcp_HookFunction_Persistence_WriteConfiguration(
        XcpResume_StorageBuffer, (uint32_t)XCP_RESUME_HEADER_SIZE + payloadLength
    );
}

/*
 * Parses and validates the stored payload into the snapshots.
 */
XCP_STATIC bool XcpResume_ParsePayload(uint8_t const *payload, uint32_t payloadLength) {
    uint8_t const      *pos;
    uint8_t const      *end;
    uint16_t            numOdts;
    uint16_t            numOdtEntries;
    uint16_t            eventChannelNumber;
    Xcp_PointerSizeType address;
    uint8_t             ext;
    uint8_t             bitOffset;
    uint32_t            length;

    XcpResume_StoredListCount  = UINT16(0);
    XcpResume_StoredOdtCount   = UINT16(0);
    XcpResume_StoredEntryCount = UINT16(0);

    pos = payload;
    end = payload + payloadLength;

    while (pos < end) {
        XcpResume_StoredListType *list;

        if (XcpResume_StoredListCount >= (uint16_t)XCP_DAQ_MAX_DYNAMIC_ENTITIES) {
            return XCP_FALSE;
        }
        list = &XcpResume_StoredLists[XcpResume_StoredListCount];

        if (!XcpResume_ReadU8(&pos, end, &list->mode) || !XcpResume_ReadU16(&pos, end, &eventChannelNumber) ||
            !XcpResume_ReadU8(&pos, end, &list->prescaler) || !XcpResume_ReadU8(&pos, end, &list->packedMode) ||
            !XcpResume_ReadU8(&pos, end, &list->packedTsMode) || !XcpResume_ReadU16(&pos, end, &list->packedSampleCount) ||
            !XcpResume_ReadU16(&pos, end, &numOdts)) {
            return XCP_FALSE;
        }
        if ((numOdts == UINT16(0)) || (numOdts > (uint16_t)XCP_DAQ_MAX_DYNAMIC_ENTITIES) ||
            (eventChannelNumber >= XCP_RESUME_NO_EVENT_CHANNEL) || (eventChannelNumber >= UINT16(XCP_DAQ_MAX_EVENT_CHANNEL)) ||
            ((list->mode & XCP_RESUME_STRIP_MODE_MASK) != UINT8(0))) {
            /* Session-state bits must not survive in a stored configuration. */
            return XCP_FALSE;
        }

        list->eventChannelNumber = eventChannelNumber;
        list->numOdts            = numOdts;
        list->firstOdt           = XcpResume_StoredOdtCount;

        for (;;) {
            XcpResume_StoredOdtType *odt;

            if (XcpResume_StoredOdtCount >= (uint16_t)XCP_DAQ_MAX_DYNAMIC_ENTITIES) {
                return XCP_FALSE;
            }
            odt = &XcpResume_StoredOdts[XcpResume_StoredOdtCount];

            if (!XcpResume_ReadU16(&pos, end, &numOdtEntries)) {
                return XCP_FALSE;
            }
            if ((numOdtEntries == UINT16(0)) || (numOdtEntries > (uint16_t)XCP_DAQ_MAX_DYNAMIC_ENTITIES)) {
                return XCP_FALSE;
            }
            odt->numOdtEntries = numOdtEntries;
            odt->firstEntry    = XcpResume_StoredEntryCount;
            XcpResume_StoredOdtCount++;

            for (;;) {
                XcpResume_StoredEntryType *storedEntry;

                if (XcpResume_StoredEntryCount >= (uint16_t)XCP_DAQ_MAX_DYNAMIC_ENTITIES) {
                    return XCP_FALSE;
                }
                storedEntry = &XcpResume_StoredEntries[XcpResume_StoredEntryCount];

                if (!XcpResume_ReadPointer(&pos, end, &address) || !XcpResume_ReadU8(&pos, end, &ext) ||
                    !XcpResume_ReadU32(&pos, end, &length) || !XcpResume_ReadU8(&pos, end, &bitOffset)) {
                    return XCP_FALSE;
                }
                storedEntry->address   = address;
                storedEntry->ext       = ext;
                storedEntry->length    = length;
                storedEntry->bitOffset = bitOffset;
                XcpResume_StoredEntryCount++;

                if ((XcpResume_StoredEntryCount - odt->firstEntry) >= numOdtEntries) {
                    break;
                }
            }
            if ((XcpResume_StoredOdtCount - list->firstOdt) >= numOdts) {
                break;
            }
        }
        XcpResume_StoredListCount++;
    }

    return (XcpResume_StoredListCount > UINT16(0)) ? XCP_TRUE : XCP_FALSE;
}

/*
 * Rebuilds the dynamic DAQ configuration from the snapshots. The
 * allocation state machine requires the phases
 * (all lists) -> (all ODTs) -> (all entries) -> (list modes).
 */
XCP_STATIC bool XcpResume_RestoreSnapshot(void) {
    uint16_t listIdx;
    uint16_t odtIdx;
    uint16_t entryIdx;

    if (XcpDaq_Free() != ERR_SUCCESS) {
        return XCP_FALSE;
    }

    for (listIdx = UINT16(0); listIdx < XcpResume_StoredListCount; ++listIdx) {
        if (XcpDaq_Alloc((XcpDaq_ListIntegerType)UINT8(1)) != ERR_SUCCESS) {
            return XCP_FALSE;
        }
    }

    for (listIdx = UINT16(0); listIdx < XcpResume_StoredListCount; ++listIdx) {
        XcpResume_StoredListType const *list = &XcpResume_StoredLists[listIdx];

        if (XcpDaq_AllocOdt((XcpDaq_ListIntegerType)listIdx, (XcpDaq_ODTIntegerType)list->numOdts) != ERR_SUCCESS) {
            return XCP_FALSE;
        }
    }

    for (listIdx = UINT16(0); listIdx < XcpResume_StoredListCount; ++listIdx) {
        XcpResume_StoredListType const *list = &XcpResume_StoredLists[listIdx];

        for (odtIdx = UINT16(0); odtIdx < list->numOdts; ++odtIdx) {
            XcpResume_StoredOdtType const *odt = &XcpResume_StoredOdts[list->firstOdt + odtIdx];

            if (XcpDaq_AllocOdtEntry(
                    (XcpDaq_ListIntegerType)listIdx, (XcpDaq_ODTIntegerType)odtIdx, (XcpDaq_ODTEntryIntegerType)odt->numOdtEntries
                ) != ERR_SUCCESS) {
                return XCP_FALSE;
            }
            for (entryIdx = UINT16(0); entryIdx < odt->numOdtEntries; ++entryIdx) {
                XcpResume_StoredEntryType const *storedEntry = &XcpResume_StoredEntries[odt->firstEntry + entryIdx];

                XcpDaq_SetPointer(
                    (XcpDaq_ListIntegerType)listIdx, (XcpDaq_ODTIntegerType)odtIdx, (XcpDaq_ODTEntryIntegerType)entryIdx
                );
                XcpDaq_WriteEntry(storedEntry->bitOffset, storedEntry->length, storedEntry->ext, storedEntry->address);
            }
        }
    }

    for (listIdx = UINT16(0); listIdx < XcpResume_StoredListCount; ++listIdx) {
        XcpResume_StoredListType const *list = &XcpResume_StoredLists[listIdx];

        XcpDaq_SetListMode((XcpDaq_ListIntegerType)listIdx, list->mode, list->eventChannelNumber, list->prescaler, UINT8(0));
    #if XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON
        XcpDaq_SetPackedMode((XcpDaq_ListIntegerType)listIdx, list->packedMode, list->packedTsMode, list->packedSampleCount);
    #endif /* XCP_DAQ_ENABLE_PACKED_MODE */

        if (XcpResume_Runtime.resumeConfiguration == (bool)XCP_TRUE) {
            /* RESUME-003/004: restore and automatically start DAQ lists. */
            XcpDaq_SetListResume((XcpDaq_ListIntegerType)listIdx, (bool)XCP_TRUE);
            XcpDaq_StartStopSingleList((XcpDaq_ListIntegerType)listIdx, UINT8(1));
        }
    }

    return XCP_TRUE;
}

/*
 ** Global Functions.
 */

/*
 * Inspects a stored record (core record format) for persistence backends.
 * Returns true for a valid, non-tombstone record; the payload checksum is
 * not verified here (XcpResume_Init validates it at startup).
 */
bool XcpResume_InspectRecord(
    uint8_t const *record, uint32_t recordAreaSize, bool *resumeConfiguration, uint16_t *sessionConfigurationId,
    uint32_t *recordLength
) {
    uint32_t payloadLength;
    uint8_t  flags;

    if ((record == XCP_NULL) || (resumeConfiguration == XCP_NULL) || (sessionConfigurationId == XCP_NULL) ||
        (recordLength == XCP_NULL)) {
        return XCP_FALSE;
    }
    if (recordAreaSize < (uint32_t)XCP_RESUME_HEADER_SIZE) {
        return XCP_FALSE;
    }
    if ((record[0] != UINT8('X')) || (record[1] != UINT8('C')) || (record[2] != UINT8('P')) || (record[3] != UINT8('V')) ||
        (record[4] != XCP_RESUME_RECORD_VERSION)) {
        return XCP_FALSE;
    }

    flags = record[5];
    if ((flags & XCP_RESUME_FLAG_VALID) == UINT8(0)) {
        return XCP_FALSE; /* Tombstone. */
    }

    payloadLength = ((uint32_t)record[8]) | ((uint32_t)record[9] << UINT8(8)) | ((uint32_t)record[10] << UINT8(16)) |
                    ((uint32_t)record[11] << UINT8(24));
    if (payloadLength > recordAreaSize - (uint32_t)XCP_RESUME_HEADER_SIZE) {
        return XCP_FALSE; /* Payload does not fit into the record area. */
    }

    *resumeConfiguration    = ((flags & XCP_RESUME_FLAG_RESUME) != UINT8(0)) ? (bool)XCP_TRUE : (bool)XCP_FALSE;
    *sessionConfigurationId = (uint16_t)((uint16_t)record[6] | ((uint16_t)record[7] << UINT8(8)));
    *recordLength           = (uint32_t)XCP_RESUME_HEADER_SIZE + payloadLength;
    return XCP_TRUE;
}

void XcpResume_Init(void) {
    uint16_t         backendSessionId = UINT16(0);
    uint16_t         recordSessionId  = UINT16(0);
    uint32_t         recordLength;
    uint32_t         payloadLength;
    uint32_t         storedChecksum;
    Xcp_ChecksumType checksum;
    uint8_t const   *payload;
    uint8_t          flags;

    XcpUtl_MemSet(&XcpResume_Runtime, UINT8(0), (uint32_t)sizeof(XcpResume_RuntimeType));

    /* Startup state selection: RESUME only when a stored configuration
     * intended for RESUME mode exists (STATE-002/003). */
    if (!Xcp_HookFunction_Persistence_HasConfiguration(&backendSessionId)) {
        return;
    }

    recordLength =
        Xcp_HookFunction_Persistence_ReadConfiguration(XcpResume_StorageBuffer, (uint32_t)sizeof(XcpResume_StorageBuffer));
    if (recordLength < (uint32_t)XCP_RESUME_HEADER_SIZE) {
        return;
    }

    if ((XcpResume_StorageBuffer[0] != UINT8('X')) || (XcpResume_StorageBuffer[1] != UINT8('C')) ||
        (XcpResume_StorageBuffer[2] != UINT8('P')) || (XcpResume_StorageBuffer[3] != UINT8('V')) ||
        (XcpResume_StorageBuffer[4] != XCP_RESUME_RECORD_VERSION)) {
        DBG_TRACE("XcpResume: invalid stored record header\n\r");
        return;
    }

    flags           = XcpResume_StorageBuffer[5];
    recordSessionId = (uint16_t)((uint16_t)XcpResume_StorageBuffer[6] | ((uint16_t)XcpResume_StorageBuffer[7] << UINT8(8)));
    payloadLength   = ((uint32_t)XcpResume_StorageBuffer[8]) | ((uint32_t)XcpResume_StorageBuffer[9] << UINT8(8)) |
                      ((uint32_t)XcpResume_StorageBuffer[10] << UINT8(16)) | ((uint32_t)XcpResume_StorageBuffer[11] << UINT8(24));

    if (((flags & XCP_RESUME_FLAG_VALID) == UINT8(0)) || (recordLength > (uint32_t)sizeof(XcpResume_StorageBuffer)) ||
        (payloadLength != recordLength - (uint32_t)XCP_RESUME_HEADER_SIZE) || (recordSessionId != backendSessionId)) {
        /* Tombstone, truncated record, or backend inconsistency. */
        return;
    }

    checksum =
        Xcp_CalculateChecksum(XcpResume_StorageBuffer + XCP_RESUME_HEADER_SIZE, payloadLength, (Xcp_ChecksumType)0, (bool)XCP_TRUE);
    storedChecksum = ((uint32_t)XcpResume_StorageBuffer[12]) | ((uint32_t)XcpResume_StorageBuffer[13] << UINT8(8)) |
                     ((uint32_t)XcpResume_StorageBuffer[14] << UINT8(16)) | ((uint32_t)XcpResume_StorageBuffer[15] << UINT8(24));
    if ((uint32_t)checksum != storedChecksum) {
        DBG_TRACE("XcpResume: stored record checksum mismatch\n\r");
        return;
    }

    XcpResume_Runtime.configurationValid     = (bool)XCP_TRUE;
    XcpResume_Runtime.sessionConfigurationId = recordSessionId;
    XcpResume_Runtime.resumeConfiguration    = ((flags & XCP_RESUME_FLAG_RESUME) != UINT8(0)) ? (bool)XCP_TRUE : (bool)XCP_FALSE;

    payload = XcpResume_StorageBuffer + XCP_RESUME_HEADER_SIZE;
    if (!XcpResume_ParsePayload(payload, payloadLength) || !XcpResume_RestoreSnapshot()) {
        DBG_TRACE("XcpResume: stored configuration could not be restored\n\r");
        XcpDaq_Init();
        XcpUtl_MemSet(&XcpResume_Runtime, UINT8(0), (uint32_t)sizeof(XcpResume_RuntimeType));
        return;
    }

    if (XcpResume_Runtime.resumeConfiguration == (bool)XCP_TRUE) {
        XcpResume_Runtime.startupTransfer = (bool)XCP_TRUE;
        XcpResume_Runtime.eventPending    = (bool)XCP_TRUE;
        /* Automatic DAQ transfer becomes active once the physical
         * communication channel is operational (RESUME-011). */
        XcpDaq_SetProcessorState(XCP_DAQ_STATE_RUNNING);
    }
}

bool XcpResume_IsResumeMode(void) {
    return (XcpResume_Runtime.configurationValid && XcpResume_Runtime.resumeConfiguration) ? (bool)XCP_TRUE : (bool)XCP_FALSE;
}

uint16_t XcpResume_GetSessionConfigurationId(void) {
    return XcpResume_Runtime.configurationValid ? XcpResume_Runtime.sessionConfigurationId : UINT16(0);
}

bool XcpResume_IsTransferActive(void) {
    return XcpResume_Runtime.transferActive;
}

bool XcpResume_IsTransferBlocked(void) {
    return XcpResume_Runtime.startupTransfer && !XcpResume_Runtime.transportReady;
}

void XcpResume_StopTransfer(void) {
    XcpResume_Runtime.startupTransfer = (bool)XCP_FALSE;
    XcpResume_Runtime.transferActive  = (bool)XCP_FALSE;
    XcpResume_Runtime.eventPending    = (bool)XCP_FALSE;
}

void XcpResume_SetTransportReady(bool ready) {
    XcpResume_Runtime.transportReady = ready;
    XcpResume_Runtime.transferActive =
        ((ready == (bool)XCP_TRUE) && XcpResume_Runtime.startupTransfer) ? (bool)XCP_TRUE : (bool)XCP_FALSE;
    if (XcpResume_Runtime.transferActive && XcpResume_Runtime.eventPending) {
        XcpResume_Runtime.eventPending = (bool)XCP_FALSE;
        XcpResume_SendResumeModeEvent();
    }
}

/*
 * SET_REQUEST processing. requestMode must contain exactly one of
 * XCP_CLEAR_DAQ_REQ, XCP_STORE_DAQ_REQ_NO_RESUME or XCP_STORE_DAQ_REQ_RESUME
 * (validated by the command handler).
 */
Xcp_ReturnType XcpResume_StoreDaqConfiguration(uint8_t requestMode, uint16_t sessionConfigurationId) {
    Xcp_ReturnType         result;
    XcpDaq_ListIntegerType listIdx;
    XcpDaq_ListStateType  *listState;
    uint32_t               payloadLength;
    bool                   resume;

    if ((requestMode & XCP_STORE_CAL_REQ) != UINT8(0)) {
        /* CALibration storage is not implemented. */
        return ERR_CMD_UNKNOWN;
    }

    if ((requestMode & XCP_CLEAR_DAQ_REQ) != UINT8(0)) {
        /* Replace the stored configuration with a tombstone; the session
         * configuration ID is reset to 0. Persistent storage and active
         * session state are separate concerns: disconnecting or clearing
         * never erases a configuration implicitly. */
        result = (XcpResume_WriteRecord(UINT16(0), (bool)XCP_FALSE, UINT32(0))) ? ERR_SUCCESS : ERR_GENERIC;
        if (result == ERR_SUCCESS) {
            XcpResume_Runtime.configurationValid     = (bool)XCP_FALSE;
            XcpResume_Runtime.resumeConfiguration    = (bool)XCP_FALSE;
            XcpResume_Runtime.sessionConfigurationId = UINT16(0);
            XcpResume_Runtime.eventPending           = (bool)XCP_FALSE;
        }
        return result;
    }

    resume = ((requestMode & XCP_STORE_DAQ_REQ_RESUME) != UINT8(0)) ? (bool)XCP_TRUE : (bool)XCP_FALSE;

    payloadLength = XcpResume_SerializePayload(
        XcpResume_StorageBuffer + XCP_RESUME_HEADER_SIZE,
        (uint32_t)sizeof(XcpResume_StorageBuffer) - (uint32_t)XCP_RESUME_HEADER_SIZE
    );
    if (payloadLength == UINT32(0)) {
        /* No selected lists, incomplete configuration, or no space. */
        return ERR_SEQUENCE;
    }
    if (!XcpResume_WriteRecord(sessionConfigurationId, resume, payloadLength)) {
        return ERR_GENERIC;
    }

    XcpResume_Runtime.configurationValid     = (bool)XCP_TRUE;
    XcpResume_Runtime.resumeConfiguration    = resume;
    XcpResume_Runtime.sessionConfigurationId = sessionConfigurationId;

    if (resume == (bool)XCP_TRUE) {
        /* RESUME-001: the slave sets the RESUME property for the lists
         * selected with START_STOP_DAQ_LIST(Select). */
        for (listIdx = UINT8(0); listIdx < XcpDaq_GetListCount(); ++listIdx) {
            listState = XcpDaq_GetListState(listIdx);
            if ((listState != XCP_NULL) && ((listState->mode & XCP_DAQ_LIST_MODE_SELECTED) != UINT8(0))) {
                XcpDaq_SetListResume(listIdx, (bool)XCP_TRUE);
            }
        }
    }

    /* The slave clears the SELECTED flag once the request is acknowledged. */
    for (listIdx = UINT8(0); listIdx < XcpDaq_GetListCount(); ++listIdx) {
        listState = XcpDaq_GetListState(listIdx);
        if ((listState != XCP_NULL) && ((listState->mode & XCP_DAQ_LIST_MODE_SELECTED) != UINT8(0))) {
            XcpDaq_ClearListSelected(listIdx);
        }
    }

    return ERR_SUCCESS;
}

void XcpResume_SendResumeModeEvent(void) {
    #if XCP_ENABLE_EVENT_PACKET_API == XCP_ON
        /* RESUME-006/007: packet ID 0xFD, event code EV_RESUME_MODE (0x00),
         * Session Configuration ID, and - when TIMESTAMP_SUPPORTED is advertised
         * (RESUME-008) - the current slave timestamp. */
        #if XCP_DAQ_ENABLE_TIMESTAMPING == XCP_ON
    uint8_t  payload[UINT8(2) + XCP_DAQ_TIMESTAMP_SIZE];
    uint8_t  idx;
    uint32_t timestamp;
        #else
    uint8_t payload[UINT8(2)];
        #endif /* XCP_DAQ_ENABLE_TIMESTAMPING */
    uint8_t pos;

    pos            = UINT8(0);
    payload[pos++] = Xcp_WordByte(XcpResume_Runtime.sessionConfigurationId, UINT8(0));
    payload[pos++] = Xcp_WordByte(XcpResume_Runtime.sessionConfigurationId, UINT8(1));

        #if XCP_DAQ_ENABLE_TIMESTAMPING == XCP_ON
    timestamp = XcpHw_GetTimerCounter();
    for (idx = UINT8(0); idx < XCP_DAQ_TIMESTAMP_SIZE; ++idx) {
            #if XCP_DAQ_TIMESTAMP_SIZE == 1
        payload[pos++] = (uint8_t)timestamp;
            #elif XCP_DAQ_TIMESTAMP_SIZE == 2
        payload[pos++] = Xcp_WordByte((uint16_t)timestamp, idx);
            #else
        payload[pos++] = Xcp_DWordByte(timestamp, idx);
            #endif
    }
        #endif /* XCP_DAQ_ENABLE_TIMESTAMPING */

    Xcp_SendEventPacket(EV_RESUME_MODE, payload, pos);
    #else
        /* Unreachable: the configuration check in xcp.h requires
         * XCP_ENABLE_EVENT_PACKET_API for RESUME mode. */
    #endif /* XCP_ENABLE_EVENT_PACKET_API */
}

#endif /* XCP_ENABLE_RESUME_MODE */
