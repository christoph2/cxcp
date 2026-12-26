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
 *
 * TODO: Cleanup DAQ configuration
 *
 */

#if defined(_WIN32)
    #include <stdio.h>
#endif /* _WIN32 */
#include <inttypes.h>

/*!!! START-INCLUDE-SECTION !!!*/
#include "xcp.h"
#include "xcp_util.h"

/*!!! END-INCLUDE-SECTION !!!*/

/*
** Private Parameters for now.
*/

/*
** Local Types.
*/
typedef struct {
    uint16_t len;
    uint8_t  data[XCP_MAX_DTO];
#if (XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN)
    uint32_t can_id;
#endif /* (XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN) */
} XcpDaq_OdtType;

typedef enum tagXcpDaq_AllocResultType {
    DAQ_ALLOC_OK,
    DAQ_ALLOC_ERR
} XcpDaq_AllocResultType;

typedef enum tagXcpDaq_AllocStateType {
    XCP_ALLOC_IDLE,
    XCP_AFTER_FREE_DAQ,
    XCP_AFTER_ALLOC_DAQ,
    XCP_AFTER_ALLOC_ODT,
    XCP_AFTER_ALLOC_ODT_ENTRY
} XcpDaq_AllocStateType;

typedef enum tagXcpDaq_AllocTransitionType {
    XCP_CALL_FREE_DAQ,
    XCP_CALL_ALLOC_DAQ,
    XCP_CALL_ALLOC_ODT,
    XCP_CALL_ALLOC_ODT_ENTRY
} XcpDaq_AllocTransitionType;

typedef enum tagXcpDaq_ListTransitionType {
    DAQ_LIST_TRANSITION_START,
    DAQ_LIST_TRANSITION_STOP
} XcpDaq_ListTransitionType;

/*
** Local Function-like Macros.
*/
#define XCP_DAQ_MESSAGE_SIZE(msg) UINT16((((msg)->dlc) + sizeof(uint8_t)))

/*
** Local Function Prototypes.
*/
void XcpDaq_PrintDAQDetails(void);

XCP_STATIC void XcpDaq_StartStopLists(XcpDaq_ListTransitionType transition);

XCP_STATIC void XcpDaq_InitMessageQueue(void);
#if XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON
XCP_STATIC bool XcpDaq_AllocValidateTransition(XcpDaq_AllocTransitionType transition);

XCP_STATIC XcpDaq_ListIntegerType XcpDaq_GetDynamicListCount(void);
#endif /* XCP_DAQ_ENABLE_DYNAMIC_LISTS */

#if XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON
XCP_STATIC void XcpDaq_ResetPackedCollection(XcpDaq_ListStateType *listState);
XCP_STATIC bool XcpDaq_StorePackedSample(
    XcpDaq_ListIntegerType daqListNumber, XcpDaq_ListConfigurationType const *listConf, XcpDaq_ListStateType *listState
);
XCP_STATIC bool XcpDaq_SendPackedDtos(
    XcpDaq_ListIntegerType daqListNumber, XcpDaq_ListConfigurationType const *listConf, XcpDaq_ListStateType *listState,
    uint16_t firstPid, uint32_t timestamp, bool insertTimestamp
);
#endif /* XCP_DAQ_ENABLE_PACKED_MODE */

/*
** Local Constants.
*/
#if XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON
XCP_STATIC const uint8_t XcpDaq_AllocTransitionTable[5][4] = {
    /* FREE_DAQ           ALLOC_DAQ             ALLOC_ODT ALLOC_ODT_ENTRY */
    /* ALLOC_IDLE*/ { UINT8(DAQ_ALLOC_OK), UINT8(DAQ_ALLOC_ERR), UINT8(DAQ_ALLOC_ERR), UINT8(DAQ_ALLOC_ERR) },
    /* AFTER_FREE_DAQ  */
    { UINT8(DAQ_ALLOC_OK), UINT8(DAQ_ALLOC_OK),  UINT8(DAQ_ALLOC_ERR), UINT8(DAQ_ALLOC_ERR) },
    /* AFTER_ALLOC_DAQ */
    { UINT8(DAQ_ALLOC_OK), UINT8(DAQ_ALLOC_OK),  UINT8(DAQ_ALLOC_OK),  UINT8(DAQ_ALLOC_ERR) },
    /* AFTER_ALLOC_ODT */
    { UINT8(DAQ_ALLOC_OK), UINT8(DAQ_ALLOC_ERR), UINT8(DAQ_ALLOC_OK),  UINT8(DAQ_ALLOC_OK)  },
    /* AFTER_ALLOC_ODT_ENTRY */
    { UINT8(DAQ_ALLOC_OK), UINT8(DAQ_ALLOC_ERR), UINT8(DAQ_ALLOC_ERR), UINT8(DAQ_ALLOC_OK)  },
};
#endif /* XCP_DAQ_ENABLE_DYNAMIC_LISTS */

/*
** Local Variables.
*/

XCP_STATIC XcpDaq_EntityType XcpDaq_Entities[XCP_DAQ_MAX_DYNAMIC_ENTITIES];

#if XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON
XCP_STATIC XcpDaq_AllocStateType        XcpDaq_AllocState;
XCP_STATIC XcpDaq_ListStateType         XcpDaq_ListState;
XCP_STATIC XcpDaq_ListConfigurationType XcpDaq_ListConfiguration;
XCP_STATIC XCP_DAQ_ENTITY_TYPE          XcpDaq_EntityCount = (XCP_DAQ_ENTITY_TYPE)0;
XCP_STATIC XCP_DAQ_ENTITY_TYPE          XcpDaq_ListCount   = (XCP_DAQ_ENTITY_TYPE)0;
XCP_STATIC XCP_DAQ_ENTITY_TYPE          XcpDaq_OdtCount    = (XCP_DAQ_ENTITY_TYPE)0;
#endif /* XCP_DAQ_ENABLE_DYNAMIC_LISTS */

#if XCP_DAQ_ENABLE_QUEUING == XCP_ON
XCP_STATIC XcpDaq_QueueType XcpDaq_Queue                         = { 0 };
XCP_STATIC XcpDaq_OdtType   XcpDaq_QueueDTOs[XCP_DAQ_QUEUE_SIZE] = { 0 };
#endif /* XCP_DAQ_ENABLE_QUEUING */

#if XCP_DAQ_ENABLE_MULTIPLE_DAQ_LISTS_PER_EVENT == XCP_OFF
XCP_STATIC uint8_t XcpDaq_ListForEvent[XCP_DAQ_MAX_EVENT_CHANNEL];
#else
    #error XCP_DAQ_ENABLE_MULTIPLE_DAQ_LISTS_PER_EVENT option currently not supported
#endif /* XCP_DAQ_ENABLE_MULTIPLE_DAQ_LISTS_PER_EVENT */

/*
**
** Global Variables.
**
*/

/*
**
** Global Functions.
**
*/

/*
** Dynamic DAQ related functions.
*/
#if XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON
Xcp_ReturnType XcpDaq_Free(void) {
    Xcp_ReturnType result = ERR_SUCCESS;

    XcpDaq_EntityCount = (XCP_DAQ_ENTITY_TYPE)0;
    XcpDaq_ListCount   = (XCP_DAQ_ENTITY_TYPE)0;
    XcpDaq_OdtCount    = (XCP_DAQ_ENTITY_TYPE)0;

    #if XCP_DAQ_ENABLE_MULTIPLE_DAQ_LISTS_PER_EVENT == XCP_OFF
    XcpUtl_MemSet(XcpDaq_ListForEvent, UINT8(0), UINT32(sizeof(XcpDaq_ListForEvent[0]) * UINT8(XCP_DAQ_MAX_EVENT_CHANNEL)));
    #endif /* XCP_DAQ_ENABLE_MULTIPLE_DAQ_LISTS_PER_EVENT */

    if (XcpDaq_AllocValidateTransition(XCP_CALL_FREE_DAQ)) {
        XcpUtl_MemSet(
            XcpDaq_Entities, UINT8(0), UINT32(sizeof(XcpDaq_EntityType) * (XCP_DAQ_ENTITY_TYPE)XCP_DAQ_MAX_DYNAMIC_ENTITIES)
        );
        XcpDaq_AllocState = XCP_AFTER_FREE_DAQ;
    } else {
        result = ERR_SEQUENCE; /* Never touched; function always succeeds. */
    }
    return result;
}

Xcp_ReturnType XcpDaq_Alloc(XcpDaq_ListIntegerType daqCount) {
    XCP_DAQ_ENTITY_TYPE idx;
    Xcp_ReturnType      result = ERR_SUCCESS;

    if (!XcpDaq_AllocValidateTransition(XCP_CALL_ALLOC_DAQ)) {
    #if XCP_DAQ_ENABLE_RESET_DYN_DAQ_CONFIG_ON_SEQUENCE_ERROR == XCP_ON
        XcpDaq_Init();
    #endif /* XCP_DAQ_ENABLE_RESET_DYN_DAQ_CONFIG_ON_SEQUENCE_ERROR */
        result = ERR_SEQUENCE;
    } else {
        if ((XcpDaq_EntityCount + daqCount) <= (XCP_DAQ_ENTITY_TYPE)XCP_DAQ_MAX_DYNAMIC_ENTITIES) {
            XcpDaq_AllocState = XCP_AFTER_ALLOC_DAQ;
            for (idx = XcpDaq_EntityCount; idx < (XcpDaq_EntityCount + daqCount); ++idx) {
                XcpDaq_Entities[idx].kind                   = UINT8(XCP_ENTITY_DAQ_LIST);
                XcpDaq_Entities[idx].entity.daqList.numOdts = (XcpDaq_ODTIntegerType)0;
            }
            XcpDaq_ListCount += daqCount;
            XcpDaq_EntityCount += daqCount;
        } else {
            result = ERR_MEMORY_OVERFLOW;
        }
    }
    return result;
}

Xcp_ReturnType XcpDaq_AllocOdt(XcpDaq_ListIntegerType daqListNumber, XcpDaq_ODTIntegerType odtCount) {
    XCP_DAQ_ENTITY_TYPE idx;
    Xcp_ReturnType      result = ERR_SUCCESS;

    if (!XcpDaq_AllocValidateTransition(XCP_CALL_ALLOC_ODT)) {
    #if XCP_DAQ_ENABLE_RESET_DYN_DAQ_CONFIG_ON_SEQUENCE_ERROR == XCP_ON
        XcpDaq_Init();
    #endif /* XCP_DAQ_ENABLE_RESET_DYN_DAQ_CONFIG_ON_SEQUENCE_ERROR */
        result = ERR_SEQUENCE;
    } else {
        if ((XcpDaq_EntityCount + odtCount) <= (XCP_DAQ_ENTITY_TYPE)XCP_DAQ_MAX_DYNAMIC_ENTITIES) {
            XcpDaq_AllocState = XCP_AFTER_ALLOC_ODT;
            for (idx = XcpDaq_EntityCount; idx < (XcpDaq_EntityCount + odtCount); ++idx) {
                XcpDaq_Entities[idx].kind = UINT8(XCP_ENTITY_ODT);
            }
            if (XcpDaq_Entities[daqListNumber].entity.daqList.numOdts == 0) {
                XcpDaq_Entities[daqListNumber].entity.daqList.firstOdt = XcpDaq_EntityCount;
            }
            XcpDaq_Entities[daqListNumber].entity.daqList.numOdts += odtCount;
            XcpDaq_OdtCount += odtCount;
            XcpDaq_EntityCount += odtCount;
        } else {
            result = ERR_MEMORY_OVERFLOW;
        }
    }
    return result;
}

Xcp_ReturnType XcpDaq_AllocOdtEntry(
    XcpDaq_ListIntegerType daqListNumber, XcpDaq_ODTIntegerType odtNumber, XcpDaq_ODTEntryIntegerType odtEntriesCount
) {
    XCP_DAQ_ENTITY_TYPE   idx;
    XcpDaq_ODTIntegerType odt;
    Xcp_ReturnType        result = ERR_SUCCESS;

    if (!XcpDaq_AllocValidateTransition(XCP_CALL_ALLOC_ODT_ENTRY)) {
    #if XCP_DAQ_ENABLE_RESET_DYN_DAQ_CONFIG_ON_SEQUENCE_ERROR == XCP_ON
        XcpDaq_Init();
    #endif /* XCP_DAQ_ENABLE_RESET_DYN_DAQ_CONFIG_ON_SEQUENCE_ERROR */
        result = ERR_SEQUENCE;
    } else {
        if ((XcpDaq_EntityCount + odtEntriesCount) <= (XCP_DAQ_ENTITY_TYPE)XCP_DAQ_MAX_DYNAMIC_ENTITIES) {
            XcpDaq_AllocState = XCP_AFTER_ALLOC_ODT_ENTRY;
            for (idx = XcpDaq_EntityCount; idx < (XcpDaq_EntityCount + odtEntriesCount); ++idx) {
                XcpDaq_Entities[idx].kind = UINT8(XCP_ENTITY_ODT_ENTRY);
            }
            odt = (XcpDaq_ODTIntegerType)(XcpDaq_Entities[daqListNumber].entity.daqList.firstOdt + UINT16(odtNumber));
            XcpDaq_Entities[odt].entity.odt.firstOdtEntry = XcpDaq_EntityCount;
            XcpDaq_Entities[odt].entity.odt.numOdtEntries = odtEntriesCount;
            XcpDaq_EntityCount += (XCP_DAQ_ENTITY_TYPE)odtEntriesCount;
        } else {
            result = ERR_MEMORY_OVERFLOW;
        }
    }
    return result;
}

XCP_STATIC bool XcpDaq_AllocValidateTransition(XcpDaq_AllocTransitionType transition) {
    /* printf("STATE: %u TRANSITION: %u\n", XcpDaq_AllocState, transition); */
    if (XcpDaq_AllocTransitionTable[XcpDaq_AllocState][transition] == UINT8(DAQ_ALLOC_OK)) {
        return (bool)XCP_TRUE;
    } else {
        return (bool)XCP_FALSE;
    }
}

XCP_STATIC XcpDaq_ListIntegerType XcpDaq_GetDynamicListCount(void) {
    return (XcpDaq_ListIntegerType)XcpDaq_ListCount;
}

XCP_DAQ_ENTITY_TYPE XcpDaq_GetDynamicDaqEntityCount(void) {
    return XcpDaq_EntityCount;
}
#endif /* XCP_DAQ_ENABLE_DYNAMIC_LISTS */

void XcpDaq_Init(void) {
#if XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON
    XcpDaq_ListIntegerType idx = 0;
#endif /* XCP_DAQ_ENABLE_PREDEFINED_LISTS */

    XcpDaq_StopAllLists();
    XcpDaq_SetProcessorState(XCP_DAQ_STATE_STOPPED);
    XcpDaq_SetPointer(0, 0, 0);
#if XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON
    for (idx = (XcpDaq_ListIntegerType)0; idx < XcpDaq_PredefinedListCount; ++idx) {
        XcpDaq_PredefinedListsState[idx].mode = UINT8(0);
    #if XCP_DAQ_ENABLE_PRESCALER == XCP_ON
        XcpDaq_PredefinedListsState[idx].prescaler = UINT8(1);
        XcpDaq_PredefinedListsState[idx].counter   = UINT8(0);
    #endif /* XCP_DAQ_ENABLE_PRESCALER */
    }
#endif /* XCP_DAQ_ENABLE_PREDEFINED_LISTS */
    /* Always reset the event-to-list mapping on init if single mapping is used */
#if XCP_DAQ_ENABLE_MULTIPLE_DAQ_LISTS_PER_EVENT == XCP_OFF
    XcpUtl_MemSet(XcpDaq_ListForEvent, UINT8(0), UINT32(sizeof(XcpDaq_ListForEvent[0]) * UINT8(XCP_DAQ_MAX_EVENT_CHANNEL)));
#endif /* XCP_DAQ_ENABLE_MULTIPLE_DAQ_LISTS_PER_EVENT */
#if XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON
    XcpDaq_AllocState = XCP_ALLOC_IDLE;
    (void)XcpDaq_Free();
#endif /* XCP_DAQ_ENABLE_DYNAMIC_LISTS */
#if XCP_DAQ_ENABLE_QUEUING == XCP_ON
    XcpDaq_QueueInit();
#endif
}

XcpDaq_ODTEntryType XcpDaq_GetOdtEntryValues(
    XcpDaq_ListIntegerType daqListNumber, XcpDaq_ODTIntegerType odtNumber, XcpDaq_ODTEntryIntegerType odtEntryNumber
) {
    XcpDaq_ODTEntryType *entry  = XcpDaq_GetOdtEntry(daqListNumber, odtNumber, odtEntryNumber);
    XcpDaq_ODTEntryType  result = { 0 };
#if XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON
    uint32_t index = 0UL;
#endif /* XCP_DAQ_ENABLE_PREDEFINED_LISTS */

    if (entry == XCP_NULL) {
        /* Out-of-range or unavailable entry; return empty result */
        return result;
    }
#if (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_OFF)
    /* Dynamic DAQs only */
    result = *entry;
#elif (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_OFF) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON)
    /* Predefined DAQs only */
    result = *entry;
#elif (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON)
    /* Dynamic and predefined DAQs */
    if (daqListNumber >= XcpDaq_PredefinedListCount) {
        result = *entry;
    } else {
        index  = entry->mta.address;
        result = XcpDaq_PredefinedMeasurementVariables[index];
    }
#endif  // XCP_DAQ_ENABLE_DYNAMIC_LISTS
    return result;
}

XcpDaq_ODTEntryType *XcpDaq_GetOdtEntry(
    XcpDaq_ListIntegerType daqListNumber, XcpDaq_ODTIntegerType odtNumber, XcpDaq_ODTEntryIntegerType odtEntryNumber
) {
    XcpDaq_ODTType const *odt = XCP_NULL;
    XcpDaq_ODTIntegerType idx = 0;

    /* Range checking. */
    if (daqListNumber >= XcpDaq_GetListCount()) {
        return XCP_NULL;
    }
    {
        XcpDaq_ListConfigurationType const *listConf = XcpDaq_GetListConfiguration(daqListNumber);
        if ((listConf == XCP_NULL) || (odtNumber >= listConf->numOdts)) {
            return XCP_NULL;
        }
    }
    odt = XcpDaq_GetOdt(daqListNumber, odtNumber);
    if (odt == XCP_NULL) {
        return XCP_NULL;
    }
    if (odtEntryNumber >= odt->numOdtEntries) {
        return XCP_NULL;
    }
    idx = (XcpDaq_ODTIntegerType)(odt->firstOdtEntry + UINT16(odtEntryNumber));
#if (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_OFF)
    /* Dynamic DAQs only */
    return &XcpDaq_Entities[idx].entity.odtEntry;
#elif (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_OFF) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON)
    /* Predefined DAQs only */
    return (XcpDaq_ODTEntryType *)&XcpDaq_PredefinedMeasurementVariables[XcpDaq_PredefinedOdtEntries[idx].mta.address];
#elif (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON)
    /* Dynamic and predefined DAQs */
    if (daqListNumber >= XcpDaq_PredefinedListCount) {
        return &XcpDaq_Entities[idx].entity.odtEntry;
    } else {
        return (XcpDaq_ODTEntryType *)&XcpDaq_PredefinedMeasurementVariables[XcpDaq_PredefinedOdtEntries[idx].mta.address];
    }
#endif  // XCP_DAQ_ENABLE_DYNAMIC_LISTS
}

XcpDaq_ListConfigurationType const *XcpDaq_GetListConfiguration(XcpDaq_ListIntegerType daqListNumber) {
#if XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON

#endif  // XCP_DAQ_ENABLE_DYNAMIC_LISTS

    // printf("XcpDaq_GetListConfiguration(%u)\n", daqListNumber);
#if (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_OFF)
    /* Dynamic DAQs only */
    XcpDaq_DynamicListType const *dl = &XcpDaq_Entities[daqListNumber].entity.daqList;

    XcpDaq_ListConfiguration.firstOdt = dl->firstOdt;
    XcpDaq_ListConfiguration.numOdts  = dl->numOdts;

    return &XcpDaq_ListConfiguration;
#elif (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_OFF) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON)
    /* Predefined DAQs only */
    return &XcpDaq_PredefinedLists[daqListNumber];
#elif (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON)
    /* Dynamic and predefined DAQs */
    if (daqListNumber >= XcpDaq_PredefinedListCount) {
        XcpDaq_DynamicListType const *dl = &XcpDaq_Entities[daqListNumber].entity.daqList;

        XcpDaq_ListConfiguration.firstOdt = dl->firstOdt;
        XcpDaq_ListConfiguration.numOdts  = dl->numOdts;

        return &XcpDaq_ListConfiguration;
    } else {
        return &XcpDaq_PredefinedLists[daqListNumber];
    }
#endif
}

/*
 * Sync helpers for dynamic DAQ lists.
 *
 * XcpDaq_GetListState() hands out the scratch state XcpDaq_ListState (the
 * predefined lists use their own state array). For dynamic lists the DAQ
 * entity is the per-list storage: the scratch state mirrors the
 * configuration fields from the entity on read, and writers commit the
 * configuration fields back. Runtime fields (prescaler counter, packed
 * collection buffers) stay scratch-only.
 */
#if XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON

XCP_STATIC void XcpDaq_SyncListStateFromEntity(XcpDaq_ListIntegerType daqListNumber) {
    XcpDaq_DynamicListType const *dl;

    #if (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON)
    if (daqListNumber < XcpDaq_PredefinedListCount) {
        return; /* Predefined lists use XcpDaq_PredefinedListsState. */
    }
    #endif /* XCP_DAQ_ENABLE_PREDEFINED_LISTS */

    if (daqListNumber >= XcpDaq_ListCount) {
        return;
    }
    dl                    = &XcpDaq_Entities[daqListNumber].entity.daqList;
    XcpDaq_ListState.mode = dl->mode;
    #if XCP_DAQ_ENABLE_PRESCALER == XCP_ON
    XcpDaq_ListState.prescaler = dl->prescaler;
    #endif /* XCP_DAQ_ENABLE_PRESCALER */
    #if XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON
    XcpDaq_ListState.packed_mode         = dl->packed_mode;
    XcpDaq_ListState.packed_ts_mode      = dl->packed_ts_mode;
    XcpDaq_ListState.packed_sample_count = dl->packed_sample_count;
    #endif /* XCP_DAQ_ENABLE_PACKED_MODE */
}

XCP_STATIC void XcpDaq_CommitListStateToEntity(XcpDaq_ListIntegerType daqListNumber) {
    XcpDaq_DynamicListType *dl;

    #if (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON)
    if (daqListNumber < XcpDaq_PredefinedListCount) {
        return; /* Predefined lists use XcpDaq_PredefinedListsState. */
    }
    #endif /* XCP_DAQ_ENABLE_PREDEFINED_LISTS */

    if (daqListNumber >= XcpDaq_ListCount) {
        return;
    }
    dl       = &XcpDaq_Entities[daqListNumber].entity.daqList;
    dl->mode = XcpDaq_ListState.mode;
    #if XCP_DAQ_ENABLE_PRESCALER == XCP_ON
    dl->prescaler = XcpDaq_ListState.prescaler;
    #endif /* XCP_DAQ_ENABLE_PRESCALER */
    #if XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON
    dl->packed_mode         = XcpDaq_ListState.packed_mode;
    dl->packed_ts_mode      = XcpDaq_ListState.packed_ts_mode;
    dl->packed_sample_count = XcpDaq_ListState.packed_sample_count;
    #endif /* XCP_DAQ_ENABLE_PACKED_MODE */
}

#else /* XCP_DAQ_ENABLE_DYNAMIC_LISTS */

/* Predefined-only configurations keep their state in XcpDaq_PredefinedListsState. */
XCP_STATIC void XcpDaq_SyncListStateFromEntity(XcpDaq_ListIntegerType daqListNumber) {
    (void)daqListNumber;
}

XCP_STATIC void XcpDaq_CommitListStateToEntity(XcpDaq_ListIntegerType daqListNumber) {
    (void)daqListNumber;
}

#endif /* XCP_DAQ_ENABLE_DYNAMIC_LISTS */

XcpDaq_ListStateType *XcpDaq_GetListState(XcpDaq_ListIntegerType daqListNumber) {
#if XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON

#endif /* XCP_DAQ_ENABLE_DYNAMIC_LISTS */

    /* printf("XcpDaq_GetListState() number: %u\n", daqListNumber); */
#if (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_OFF)
    /* Dynamic DAQs only */
    XcpDaq_SyncListStateFromEntity(daqListNumber);
    return &XcpDaq_ListState;

#elif (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_OFF) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON)
    /* Predefined DAQs only */
    return &XcpDaq_PredefinedListsState[daqListNumber];
#elif (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON)
    /* Dynamic and predefined DAQs */
    if (daqListNumber >= XcpDaq_PredefinedListCount) {
        XcpDaq_SyncListStateFromEntity(daqListNumber);

        return &XcpDaq_ListState;
    } else {
        return &XcpDaq_PredefinedListsState[daqListNumber];
    }
#endif
}

void XcpDaq_SetListMode(
    XcpDaq_ListIntegerType daqListNumber, uint8_t mode, uint16_t eventChannelNumber, uint8_t prescaler, uint8_t priority
) {
    XcpDaq_ListStateType *entry = XcpDaq_GetListState(daqListNumber);

    XcpDaq_AddEventChannel(daqListNumber, eventChannelNumber);
    entry->mode = XcpUtl_SetResetBit8(entry->mode, mode, XCP_DAQ_LIST_MODE_TIMESTAMP);
    entry->mode = XcpUtl_SetResetBit8(entry->mode, mode, XCP_DAQ_LIST_MODE_ALTERNATING);
    entry->mode = XcpUtl_SetResetBit8(entry->mode, mode, XCP_DAQ_LIST_MODE_DIRECTION);
    entry->mode = XcpUtl_SetResetBit8(entry->mode, mode, XCP_DAQ_LIST_MODE_PID_OFF);
    entry->mode = XcpUtl_SetResetBit8(entry->mode, mode, XCP_DAQ_LIST_MODE_SELECTED);
    entry->mode = XcpUtl_SetResetBit8(entry->mode, mode, XCP_DAQ_LIST_MODE_STARTED);

#if XCP_DAQ_ENABLE_PRESCALER == XCP_ON
    entry->prescaler = prescaler;
#endif /* XCP_DAQ_ENABLE_PRESCALER */

    XcpDaq_CommitListStateToEntity(daqListNumber);
}

/*
 * Sets or clears the internal RESUME flag of a DAQ list. The flag is never
 * taken from the SET_DAQ_LIST_MODE command; the slave sets it when
 * processing SET_REQUEST(STORE_DAQ_REQ_RESUME) for the selected lists.
 */
void XcpDaq_SetListResume(XcpDaq_ListIntegerType daqListNumber, bool resume) {
    XcpDaq_ListStateType *entry = XcpDaq_GetListState(daqListNumber);

    if (entry == XCP_NULL) {
        return;
    }
    entry->mode = XcpUtl_SetResetBit8(
        entry->mode, (resume == (bool)XCP_TRUE) ? XCP_DAQ_LIST_MODE_RESUME_INTERNAL : UINT8(0), XCP_DAQ_LIST_MODE_RESUME_INTERNAL
    );
    XcpDaq_CommitListStateToEntity(daqListNumber);
}

/* Clears the SELECTED flag of a DAQ list once START_STOP_SYNCH or
 * SET_REQUEST referring to it has been acknowledged. */
void XcpDaq_ClearListSelected(XcpDaq_ListIntegerType daqListNumber) {
    XcpDaq_ListStateType *entry = XcpDaq_GetListState(daqListNumber);

    if (entry == XCP_NULL) {
        return;
    }
    entry->mode &= (uint8_t)~XCP_DAQ_LIST_MODE_SELECTED;
    XcpDaq_CommitListStateToEntity(daqListNumber);
}

/*
 * Maps the internal DAQ list mode to the GET_DAQ_LIST_MODE response bits.
 * The input mode bits (SET_DAQ_LIST_MODE) and the reported current-list-mode
 * bits use different assignments; RESUME, RUNNING and SELECTED must remain
 * distinguishable.
 */
bool XcpDaq_GetCurrentListMode(XcpDaq_ListIntegerType daqListNumber, uint8_t *currentMode) {
    XcpDaq_ListStateType *entry;
    uint8_t               mode = UINT8(0);

    if ((currentMode == XCP_NULL) || (daqListNumber >= XcpDaq_GetListCount())) {
        return XCP_FALSE;
    }
    entry = XcpDaq_GetListState(daqListNumber);
    if ((entry->mode & XCP_DAQ_LIST_MODE_RESUME_INTERNAL) != UINT8(0)) {
        mode |= DAQ_CURRENT_LIST_MODE_RESUME;
    }
    if ((entry->mode & XCP_DAQ_LIST_MODE_STARTED) != UINT8(0)) {
        mode |= DAQ_CURRENT_LIST_MODE_RUNNING;
    }
    if ((entry->mode & XCP_DAQ_LIST_MODE_PID_OFF) != UINT8(0)) {
        mode |= DAQ_CURRENT_LIST_MODE_PID_OFF;
    }
    if ((entry->mode & XCP_DAQ_LIST_MODE_TIMESTAMP) != UINT8(0)) {
        mode |= DAQ_CURRENT_LIST_MODE_TIMESTAMP;
    }
    if ((entry->mode & XCP_DAQ_LIST_MODE_DIRECTION) != UINT8(0)) {
        mode |= DAQ_CURRENT_LIST_MODE_DIRECTION;
    }
    if ((entry->mode & XCP_DAQ_LIST_MODE_SELECTED) != UINT8(0)) {
        mode |= DAQ_CURRENT_LIST_MODE_SELECTED;
    }
    *currentMode = mode;
    return XCP_TRUE;
}

/* Returns the event channel a DAQ list is mapped to (XcpDaq_ListForEvent
 * stores listNumber + 1; 0 means "no list mapped"). */
bool XcpDaq_GetEventChannelForList(XcpDaq_ListIntegerType daqListNumber, uint16_t *eventChannelNumber) {
#if XCP_DAQ_ENABLE_MULTIPLE_DAQ_LISTS_PER_EVENT == XCP_OFF
    uint8_t eventChannel;

    if (eventChannelNumber == XCP_NULL) {
        return XCP_FALSE;
    }
    for (eventChannel = UINT8(0); eventChannel < UINT8(XCP_DAQ_MAX_EVENT_CHANNEL); ++eventChannel) {
        if (XcpDaq_ListForEvent[eventChannel] == (uint8_t)(daqListNumber + UINT8(1))) {
            *eventChannelNumber = (uint16_t)eventChannel;
            return XCP_TRUE;
        }
    }
    return XCP_FALSE;
#else
    (void)daqListNumber;
    (void)eventChannelNumber;
    return XCP_FALSE; /* Multiple lists per event are not supported. */
#endif /* XCP_DAQ_ENABLE_MULTIPLE_DAQ_LISTS_PER_EVENT */
}

void XcpDaq_SetPointer(
    XcpDaq_ListIntegerType daqListNumber, XcpDaq_ODTIntegerType odtNumber, XcpDaq_ODTEntryIntegerType odtEntryNumber
) {
    Xcp_StateType *state = XCP_NULL;

    state                      = Xcp_GetState();
    state->daqPointer.daqList  = daqListNumber;
    state->daqPointer.odt      = odtNumber;
    state->daqPointer.odtEntry = odtEntryNumber;
}

void XcpDaq_WriteEntry(uint8_t bitOffset, uint8_t elemSize, uint8_t adddrExt, Xcp_PointerSizeType address) {
    XcpDaq_ODTEntryType *entry = XCP_NULL;
    Xcp_StateType       *state = XCP_NULL;

    state = Xcp_GetState();
    entry = XcpDaq_GetOdtEntry(state->daqPointer.daqList, state->daqPointer.odt, state->daqPointer.odtEntry);
    if (entry == XCP_NULL) {
        /* Invalid pointer (out of range or unavailable due to configuration). */
        return;
    }

#if XCP_DAQ_BIT_OFFSET_SUPPORTED == XCP_ON
    entry->bitOffset = bitOffset;
#endif /* XCP_DAQ_ENABLE_BIT_OFFSET */
    entry->length      = elemSize;
    entry->mta.address = address;
#if XCP_DAQ_ADDR_EXT_SUPPORTED == XCP_ON
    entry->mta.ext = adddrExt;
#endif /* XCP_DAQ_ENABLE_ADDR_EXT */

    /* Advance ODT entry pointer within one and the same ODT.
     * After writing to the last ODT entry of an ODT, the value
     * of the DAQ pointer is undefined!
     */
    state->daqPointer.odtEntry += (XcpDaq_ODTEntryIntegerType)1;
}

void XcpDaq_ReadEntry(uint8_t *bitOffset, uint8_t *elemSize, uint8_t *adddrExt, Xcp_PointerSizeType *address) {
    XcpDaq_ODTEntryType *entry = XCP_NULL;
    Xcp_StateType       *state = XCP_NULL;

    state = Xcp_GetState();

    entry = XcpDaq_GetOdtEntry(state->daqPointer.daqList, state->daqPointer.odt, state->daqPointer.odtEntry);
    if (entry == XCP_NULL) {
        /* Invalid pointer; return zeroed outputs and do not advance pointer. */
        if (bitOffset) {
            *bitOffset = 0;
        }
        if (elemSize) {
            *elemSize = 0;
        }
        if (adddrExt) {
            *adddrExt = 0;
        }
        if (address) {
            *address = 0;
        }
        return;
    }

#if XCP_DAQ_BIT_OFFSET_SUPPORTED == XCP_ON
    *bitOffset = entry->bitOffset;
#else
    *bitOffset = 0;
#endif /* XCP_DAQ_ENABLE_BIT_OFFSET */
    *elemSize = entry->length;
    *address  = entry->mta.address;
#if XCP_DAQ_ADDR_EXT_SUPPORTED == XCP_ON
    *adddrExt = entry->mta.ext;
#else
    *adddrExt = 0;
#endif /* XCP_DAQ_ENABLE_ADDR_EXT */

    DBG_TRACE(
        "\nXcpDaq_ReadEntry: [address: 0x%" PRIxPTR " ext: 0x%02x size: %u bitOffset: %u]\n\r", (uintptr_t)*address, *adddrExt,
        *elemSize, *bitOffset
    );

    state->daqPointer.odtEntry += (XcpDaq_ODTEntryIntegerType)1;  // s. `XcpDaq_WriteEntry` comment.
}

bool XcpDaq_ValidateConfiguration(void) {
#if (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_OFF)
    /* Dynamic DAQs only */
    return (bool)((XcpDaq_EntityCount > (XCP_DAQ_ENTITY_TYPE)0) && (XcpDaq_ListCount > (XCP_DAQ_ENTITY_TYPE)0) &&
                  (XcpDaq_OdtCount > (XCP_DAQ_ENTITY_TYPE)0));
#elif (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_OFF) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON)
    /* Predefined DAQs only */
    return (bool)XCP_TRUE;
#elif (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON)
    /* Dynamic and predefined DAQs */
    /* Valid if we have any predefined lists or a non-empty dynamic configuration */
    if (XcpDaq_PredefinedListCount > 0U) {
        return (bool)XCP_TRUE;
    }
    return (bool)((XcpDaq_EntityCount > (XCP_DAQ_ENTITY_TYPE)0) && (XcpDaq_ListCount > (XCP_DAQ_ENTITY_TYPE)0) &&
                  (XcpDaq_OdtCount > (XCP_DAQ_ENTITY_TYPE)0));
#endif
}

XcpDaq_ListIntegerType XcpDaq_GetListCount(void) {
#if (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_OFF)
    /* Dynamic DAQs only */
    return XcpDaq_GetDynamicListCount();
#elif (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_OFF) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON)
    /* Predefined DAQs only */
    return XcpDaq_PredefinedListCount;
#elif (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON)
    /* Dynamic and predefined DAQs */
    return XcpDaq_PredefinedListCount + XcpDaq_GetDynamicListCount();
#endif
}

bool XcpDaq_ValidateList(XcpDaq_ListIntegerType daqListNumber) {
    XcpDaq_ListConfigurationType const *daqList = XCP_NULL;
    XcpDaq_ODTType const               *odt     = XCP_NULL;
    bool                                result  = (bool)XCP_TRUE;
    XcpDaq_ODTIntegerType               numOdts = 0;
    uint8_t                             idx     = 0;

    if (daqListNumber > (XcpDaq_GetListCount() - UINT16(1))) {
        result = (bool)XCP_FALSE;
    } else {
        daqList = XcpDaq_GetListConfiguration(daqListNumber);
        numOdts = daqList->numOdts;
        if (numOdts == UINT8(0)) {
            result = (bool)XCP_FALSE;
        } else {
            result = (bool)XCP_FALSE;
            for (idx = UINT8(0); idx < numOdts; ++idx) {
                odt = XcpDaq_GetOdt(daqListNumber, idx);
                if (odt->numOdtEntries != UINT8(0)) {
                    result = (bool)XCP_TRUE;
                    break;
                }
            }
        }
    }
    return result;
}

bool XcpDaq_ValidateOdtEntry(
    XcpDaq_ListIntegerType daqListNumber, XcpDaq_ODTIntegerType odtNumber, XcpDaq_ODTEntryIntegerType odtEntry
) {
    XcpDaq_ListConfigurationType const *daqList = XCP_NULL;
    XcpDaq_ODTType const               *odt     = XCP_NULL;
    bool                                result  = (bool)XCP_TRUE;

    if (daqListNumber > (XcpDaq_GetListCount() - UINT16(1))) {
        result = (bool)XCP_FALSE;
    } else {
        daqList = XcpDaq_GetListConfiguration(daqListNumber);
        if (odtNumber > (daqList->numOdts - (XcpDaq_ODTIntegerType)1)) {
            result = (bool)XCP_FALSE;
        } else {
            odt = XcpDaq_GetOdt(daqListNumber, odtNumber);
            if (odtEntry > (odt->numOdtEntries - (XcpDaq_ODTEntryIntegerType)1)) {
                result = (bool)XCP_FALSE;
            }
        }
    }
    return result;
}

XcpDaq_EventType const *XcpDaq_GetEventConfiguration(uint16_t eventChannelNumber) {
    if (eventChannelNumber >= UINT8(XCP_DAQ_MAX_EVENT_CHANNEL)) {
        return (XcpDaq_EventType const *)XCP_NULL;
    }
    return &XcpDaq_Events[eventChannelNumber];
}

void XcpDaq_AddEventChannel(XcpDaq_ListIntegerType daqListNumber, uint16_t eventChannelNumber) {
#if XCP_DAQ_ENABLE_MULTIPLE_DAQ_LISTS_PER_EVENT == XCP_OFF
    /* Store listNumber + 1 so that 0 can mean "no list mapped"; an unused
     * entry must not alias DAQ list 0. */
    if ((eventChannelNumber < UINT8(XCP_DAQ_MAX_EVENT_CHANNEL)) && (daqListNumber < (XcpDaq_ListIntegerType)UINT8(254))) {
        XcpDaq_ListForEvent[eventChannelNumber] = (uint8_t)(daqListNumber + UINT8(1));
    }
#endif /* XCP_DAQ_ENABLE_MULTIPLE_DAQ_LISTS_PER_EVENT */
}

XCP_STATIC bool XcpDaq_CopyMemoryFromMta(void *dst, XcpDaq_MtaType const *src, uint32_t len) {
    Xcp_MtaType logicalSrc = { 0 };
    Xcp_MtaType mappedSrc  = { 0 };

    logicalSrc.address = src->address;
#if XCP_DAQ_ENABLE_ADDR_EXT == XCP_ON
    logicalSrc.ext = src->ext;
#else
    logicalSrc.ext = UINT8(0);
#endif /* XCP_DAQ_ENABLE_ADDR_EXT */

#if XCP_ENABLE_CHECK_MEMORY_ACCESS == XCP_ON
    if (!Xcp_HookFunction_CheckMemoryAccess(logicalSrc, len, XCP_MEM_ACCESS_READ, (bool)XCP_FALSE)) {
        DBG_TRACE(
            "XcpDaq_CopyMemoryFromMta: read denied at 0x%" PRIxPTR " ext: 0x%02x len: %" PRIu32 "\n\r",
            (uintptr_t)logicalSrc.address, logicalSrc.ext, len
        );
        XcpUtl_MemSet(dst, 0, len);
        return XCP_FALSE;
    }
#endif
    if (Xcp_MapMemory(&mappedSrc, &logicalSrc)) {
        XcpUtl_MemCopy(dst, (void const *)mappedSrc.address, len);
        return XCP_TRUE;
    }

    DBG_TRACE(
        "XcpDaq_CopyMemoryFromMta: invalid mapped address 0x%" PRIxPTR " ext: 0x%02x\n\r", (uintptr_t)logicalSrc.address,
        logicalSrc.ext
    );
    XcpUtl_MemSet(dst, 0, len);
    return XCP_FALSE;
}

/** @brief Triggers acquisition and transmission of DAQ lists.
 *
 *  @param eventChannelNumber   Number of event to trigger.
 */
void XcpDaq_TriggerEvent(uint8_t eventChannelNumber) {
    Xcp_StateType const       *state         = XCP_NULL;
    XcpDaq_ListIntegerType     daqListNumber = 0;
    XcpDaq_ODTIntegerType      odtIdx        = 0;
    XcpDaq_ODTIntegerType      pid           = 0;
    XcpDaq_ODTEntryIntegerType odtEntryIdx   = 0;
    XcpDaq_ODTType const      *odt           = XCP_NULL;
    // XcpDaq_ODTEntryType                *entry             = XCP_NULL;
    XcpDaq_ODTEntryType                 entry;
    XcpDaq_ListConfigurationType const *listConf          = XCP_NULL;
    XcpDaq_ListStateType               *listState         = XCP_NULL;
    uint16_t                            offset            = UINT16(0);
    uint8_t                             data[XCP_MAX_DTO] = { 0 };
#if (XCP_DAQ_ENABLE_TIMESTAMPING == XCP_ON) || (XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON)
    uint32_t timestamp        = UINT32(0);
    bool     insert_timestamp = XCP_FALSE;

    timestamp = XcpHw_GetTimerCounter();
#endif /* XCP_DAQ_ENABLE_TIMESTAMPING || XCP_DAQ_ENABLE_PACKED_MODE */

#if XCP_ENABLE_RESUME_MODE == XCP_ON
    if (XcpResume_IsTransferBlocked()) {
        return;
    }
#endif /* XCP_ENABLE_RESUME_MODE */

    state = Xcp_GetState();
    if (state->daqProcessor.state != XCP_DAQ_STATE_RUNNING) {
        return;
    }
    if (eventChannelNumber >= UINT8(XCP_DAQ_MAX_EVENT_CHANNEL)) {
        return;
    }

#if XCP_DAQ_ENABLE_MULTIPLE_DAQ_LISTS_PER_EVENT == XCP_OFF
    if (XcpDaq_ListForEvent[eventChannelNumber] == UINT8(0)) {
        return; /* No DAQ list is mapped to this event channel. */
    }
    daqListNumber = (XcpDaq_ListIntegerType)(XcpDaq_ListForEvent[eventChannelNumber] - UINT8(1));
#endif /* XCP_DAQ_ENABLE_MULTIPLE_DAQ_LISTS_PER_EVENT */

    /* Ensure DAQ list is started and handle prescaler if configured */
    listState = XcpDaq_GetListState(daqListNumber);
    if ((listState == XCP_NULL) || ((listState->mode & XCP_DAQ_LIST_MODE_STARTED) != XCP_DAQ_LIST_MODE_STARTED)) {
        return;
    }
#if XCP_DAQ_ENABLE_PRESCALER == XCP_ON
    if (listState->prescaler > UINT8(1)) {
        listState->counter++;
        if (listState->counter < listState->prescaler) {
            return; /* Not yet time to send */
        }
        listState->counter = UINT8(0);
    }
#endif /* XCP_DAQ_ENABLE_PRESCALER */

    if (!XcpDaq_GetFirstPid(daqListNumber, &pid)) {
        return;
    }
    listConf = XcpDaq_GetListConfiguration(daqListNumber);
#if XCP_DAQ_ENABLE_TIMESTAMPING == XCP_ON
    if ((listState->mode & XCP_DAQ_LIST_MODE_TIMESTAMP) == XCP_DAQ_LIST_MODE_TIMESTAMP) {
        insert_timestamp = XCP_TRUE;
    }
#endif /* XCP_DAQ_ENABLE_TIMESTAMPING */

#if XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON
    if (listState->packed_mode != XCP_DAQ_PACKED_MODE_NOT_PACKED) {
        XcpDaq_EventType const *eventConfig = XcpDaq_GetEventConfiguration(eventChannelNumber);

    #if XCP_DAQ_ENABLE_TIMESTAMPING == XCP_OFF
        XcpDaq_ResetPackedCollection(listState);
        return;
    #endif
        if ((eventConfig == XCP_NULL) || ((eventConfig->properties & XCP_DAQ_EVENT_CHANNEL_PACKED) == UINT8(0)) ||
            (eventConfig->cycle == UINT8(0)) || ((listState->mode & XCP_DAQ_LIST_MODE_TIMESTAMP) != XCP_DAQ_LIST_MODE_TIMESTAMP)) {
            XcpDaq_ResetPackedCollection(listState);
            return;
        }
        if (listState->packed_samples_collected == UINT16(0)) {
            listState->packed_first_timestamp = timestamp;
        }
        if (!XcpDaq_StorePackedSample(daqListNumber, listConf, listState)) {
            XcpDaq_ResetPackedCollection(listState);
            return;
        }
        listState->packed_samples_collected++;
        if (listState->packed_samples_collected < listState->packed_sample_count) {
            return;
        }
        if (XcpDaq_SendPackedDtos(daqListNumber, listConf, listState, pid, timestamp, insert_timestamp)) {
            XcpDaq_TransmitDtos();
        }
        XcpDaq_ResetPackedCollection(listState);
        return;
    }
#endif /* XCP_DAQ_ENABLE_PACKED_MODE */

    /* ------------------------------------------------------------------ */
    /* Standard (NOT_PACKED) path                                           */
    /* ------------------------------------------------------------------ */
    for (odtIdx = (XcpDaq_ODTIntegerType)0; odtIdx < listConf->numOdts; ++odtIdx) {
        offset = UINT16(0);
        odt    = XcpDaq_GetOdt(daqListNumber, odtIdx);

#if (XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN)
        /* PID_OFF: Identification field (PID) is omitted. */
#else
        data[0] = pid; /* Absolute ODT number. */
        offset += UINT16(1);
#endif

#if XCP_DAQ_ENABLE_TIMESTAMPING == XCP_ON
        if ((odtIdx == (XcpDaq_ODTIntegerType)0) && (insert_timestamp == XCP_TRUE)) {
    // TODO: check for sufficient space.
    #if XCP_DAQ_TIMESTAMP_SIZE == 1
            data[offset] = (uint8_t)timestamp;
    #elif XCP_DAQ_TIMESTAMP_SIZE == 2
            data[offset]     = Xcp_WordByte((uint16_t)timestamp, 0);
            data[offset + 1] = Xcp_WordByte((uint16_t)timestamp, 1);
    #else
            XcpDaq_CopyMemory(&data[offset], (void *)&timestamp, XCP_DAQ_TIMESTAMP_SIZE);
    #endif
            offset += XCP_DAQ_TIMESTAMP_SIZE;
        }
#endif /* XCP_DAQ_ENABLE_TIMESTAMPING */
        for (odtEntryIdx = (XcpDaq_ODTEntryIntegerType)0; odtEntryIdx < odt->numOdtEntries; ++odtEntryIdx) {
            entry = XcpDaq_GetOdtEntryValues(daqListNumber, odtIdx, odtEntryIdx);
            // XCP_ASSERT_LE(entry.length, (unsigned int)(XCP_MAX_DTO - offset));
            if (entry.length > (unsigned int)(XCP_MAX_DTO - offset)) {
                return;  // Error: Out of memory.
            }

            XcpDaq_CopyMemoryFromMta(&data[offset], &entry.mta, entry.length);
            offset += entry.length;
        }
#if (XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN)
        XcpDaq_QueueEnqueue(offset, data, (uint32_t)XCP_DAQ_CAN_ID_BASE + (uint32_t)pid);
#else
        XcpDaq_QueueEnqueue(offset, data);
#endif
        pid++;
        //        XcpUtl_Hexdump(data, offset);
    }
    XcpDaq_TransmitDtos();
}

/** @brief Copies bytes from a source memory area to a destination memory area,
 *   where both areas may not overlap.
 *  @param[out] dst  The memory area to copy to.
 *  @param[in]  src  The memory area to copy from.
 *  @param[in]  len  The number of bytes to copy
 */
void XcpDaq_CopyMemory(void *dst, void const *src, uint32_t len) {
    XcpUtl_MemCopy(dst, src, len);
}

void XcpDaq_GetProperties(uint8_t *properties) {
    *properties = UINT8(0);
#if XCP_DAQ_ENABLE_PRESCALER == XCP_ON
    *properties |= XCP_DAQ_PROP_PRESCALER_SUPPORTED;
#endif /*XCP_DAQ_ENABLE_PRESCALER */

#if XCP_DAQ_ENABLE_TIMESTAMPING == XCP_ON
    *properties |= XCP_DAQ_PROP_TIMESTAMP_SUPPORTED;
#endif /*XCP_DAQ_ENABLE_TIMESTAMPING */

#if (XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN)
    *properties |= XCP_DAQ_PROP_PID_OFF_SUPPORTED;
#endif /* (XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN) */

#if XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON
    *properties |= XCP_DAQ_PROP_PACKED_MODE_SUPPORTED;
#endif /* XCP_DAQ_ENABLE_PACKED_MODE */

#if XCP_ENABLE_RESUME_MODE == XCP_ON
    /* RESUME_SUPPORTED is advertised separately from STORE_DAQ_SUPPORTED:
     * persistent configuration storage and automatic power-up transfer are
     * distinct capabilities. */
    *properties |= XCP_DAQ_PROP_RESUME_SUPPORTED;
#endif /* XCP_ENABLE_RESUME_MODE */

#if (XCP_DAQ_CONFIG_TYPE == XCP_DAQ_CONFIG_TYPE_NONE) || (XCP_DAQ_CONFIG_TYPE == XCP_DAQ_CONFIG_TYPE_STATIC)
    *properties |= UINT8(XCP_DAQ_CONFIG_TYPE_STATIC);
#elif XCP_DAQ_CONFIG_TYPE == XCP_DAQ_CONFIG_TYPE_DYNAMIC
    *properties |= UINT8(XCP_DAQ_CONFIG_TYPE_NONE);
#endif
}

void XcpDaq_SetProcessorState(XcpDaq_ProcessorStateType state) {
    Xcp_StateType *stateVar = XCP_NULL;

    stateVar = Xcp_GetState();
    XCP_DAQ_ENTER_CRITICAL();
    stateVar->daqProcessor.state = state;
    XCP_DAQ_LEAVE_CRITICAL();
}

void XcpDaq_StartSelectedLists(void) {
    XcpDaq_StartStopLists(DAQ_LIST_TRANSITION_START);
}

void XcpDaq_StopSelectedLists(void) {
    XcpDaq_StartStopLists(DAQ_LIST_TRANSITION_STOP);
}

void XcpDaq_StopAllLists(void) {
    XcpDaq_ListIntegerType idx;

    for (idx = (XcpDaq_ListIntegerType)0; idx < XcpDaq_GetListCount(); ++idx) {
        XcpDaq_ListStateType *listState = XcpDaq_GetListState(idx);

        if (listState != XCP_NULL) {
            listState->mode &= UINT8(~XCP_DAQ_LIST_MODE_STARTED);
            listState->mode &= UINT8(~XCP_DAQ_LIST_MODE_SELECTED);
#if XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON
            XcpDaq_ResetPackedCollection(listState);
#endif
            XcpDaq_CommitListStateToEntity(idx);
        }
    }
}

void XcpDaq_StartStopSingleList(XcpDaq_ListIntegerType daqListNumber, uint8_t mode) {
    XcpDaq_ListStateType *list_state = XCP_NULL;

    list_state = XcpDaq_GetListState(daqListNumber);

    if (mode == UINT8(0)) {
        /* Stop DAQ list immediately */
        list_state->mode &= UINT8(~XCP_DAQ_LIST_MODE_STARTED);
#if XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON
        XcpDaq_ResetPackedCollection(list_state);
#endif
    } else if (mode == UINT8(1)) {
        /* Start DAQ list immediately */
        list_state->mode |= XCP_DAQ_LIST_MODE_STARTED;
    } else if (mode == UINT8(2)) {
        /* Select DAQ list for synchronized start/stop */
        list_state->mode |= XCP_DAQ_LIST_MODE_SELECTED;
    }
    XcpDaq_CommitListStateToEntity(daqListNumber);
}

void XcpDaq_StartStopSynch(uint8_t mode) {
    if (mode == XCP_DAQ_LISTS_START_SELECTED) {
        XcpDaq_StartSelectedLists();
        XcpDaq_SetProcessorState(XCP_DAQ_STATE_RUNNING);
    } else if (mode == XCP_DAQ_LISTS_STOP_ALL) {
        XcpDaq_StopAllLists();
        XcpDaq_SetProcessorState(XCP_DAQ_STATE_STOPPED);
    } else if (mode == XCP_DAQ_LISTS_STOP_SELECTED) {
        XcpDaq_StopSelectedLists();
    }
}

void XcpDaq_TransmitDtos(void) {
    uint16_t len     = 0UL;
    uint8_t *dataOut = Xcp_GetDtoOutPtr();
#if (XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN)
    uint32_t can_id = 0;
#endif

    while (!XcpDaq_QueueEmpty()) {
#if (XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN)
        if (XcpDaq_QueueDequeue(&len, dataOut, &can_id)) {
            Xcp_DtoCanId = can_id;
#else
        if (XcpDaq_QueueDequeue(&len, dataOut)) {
#endif
            Xcp_SetDtoOutLen(len);
            Xcp_SendDto();
        }
    }
}

/*
** Local Functions.
*/
XcpDaq_ODTType const *XcpDaq_GetOdt(XcpDaq_ListIntegerType daqListNumber, XcpDaq_ODTIntegerType odtNumber) {
    XcpDaq_ListConfigurationType const *dl  = XCP_NULL;
    XcpDaq_ODTIntegerType               idx = 0;

    /* Guard against invalid DAQ list or ODT index */
    if (daqListNumber >= XcpDaq_GetListCount()) {
        return XCP_NULL;
    }
    dl = XcpDaq_GetListConfiguration(daqListNumber);
    if ((dl == XCP_NULL) || (odtNumber >= dl->numOdts)) {
        return XCP_NULL;
    }
    idx = (XcpDaq_ODTIntegerType)dl->firstOdt + odtNumber;
#if (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_OFF)
    /* Dynamic DAQs only */
    return &XcpDaq_Entities[idx].entity.odt;
#elif (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_OFF) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON)
    /* Predefined DAQs only */
    return &XcpDaq_PredefinedOdts[idx];
#elif (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON) && (XCP_DAQ_ENABLE_PREDEFINED_LISTS == XCP_ON)
    /* Dynamic and predefined DAQs */
    if (daqListNumber >= XcpDaq_PredefinedListCount) {
        return &XcpDaq_Entities[idx].entity.odt;
    } else {
        return &XcpDaq_PredefinedOdts[idx];
    }
#endif
}

#if XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON
XCP_STATIC void XcpDaq_ResetPackedCollection(XcpDaq_ListStateType *listState) {
    listState->packed_fill              = UINT16(0);
    listState->packed_samples_collected = UINT16(0);
    listState->packed_first_timestamp   = UINT32(0);
}

XCP_STATIC bool XcpDaq_StorePackedSample(
    XcpDaq_ListIntegerType daqListNumber, XcpDaq_ListConfigurationType const *listConf, XcpDaq_ListStateType *listState
) {
    XcpDaq_ODTIntegerType      odtIdx;
    XcpDaq_ODTEntryIntegerType entryIdx;
    uint32_t                   storageOffset = 0U;
    uint32_t                   capacity      = (uint32_t)sizeof(listState->packed_buffer);

    for (odtIdx = (XcpDaq_ODTIntegerType)0; odtIdx < listConf->numOdts; ++odtIdx) {
        XcpDaq_ODTType const *odt = XcpDaq_GetOdt(daqListNumber, odtIdx);

        if (odt == XCP_NULL) {
            return XCP_FALSE;
        }
        for (entryIdx = (XcpDaq_ODTEntryIntegerType)0; entryIdx < odt->numOdtEntries; ++entryIdx) {
            XcpDaq_ODTEntryType entry            = XcpDaq_GetOdtEntryValues(daqListNumber, odtIdx, entryIdx);
            uint32_t            entryStorageSize = (uint32_t)entry.length * (uint32_t)listState->packed_sample_count;
            uint32_t sampleOffset = storageOffset + (uint32_t)entry.length * (uint32_t)listState->packed_samples_collected;

            if ((entry.length == UINT8(0)) || (listState->packed_sample_count == UINT16(0)) ||
                (entryStorageSize > (capacity - storageOffset)) || ((uint32_t)entry.length > (capacity - sampleOffset))) {
                return XCP_FALSE;
            }
            if (!XcpDaq_CopyMemoryFromMta(&listState->packed_buffer[sampleOffset], &entry.mta, entry.length)) {
                return XCP_FALSE;
            }
            storageOffset += entryStorageSize;
        }
    }

    if (storageOffset > UINT16_MAX) {
        return XCP_FALSE;
    }
    listState->packed_fill = (uint16_t)storageOffset;
    return XCP_TRUE;
}

XCP_STATIC bool XcpDaq_SendPackedDtos(
    XcpDaq_ListIntegerType daqListNumber, XcpDaq_ListConfigurationType const *listConf, XcpDaq_ListStateType *listState,
    uint16_t firstPid, uint32_t timestamp, bool insertTimestamp
) {
    XcpDaq_ODTIntegerType      odtIdx;
    XcpDaq_ODTEntryIntegerType entryIdx;
    uint32_t                   odtStorageOffset = 0U;
    uint32_t                   capacity         = (uint32_t)sizeof(listState->packed_buffer);

    /* Validate every DTO before queueing anything. A packed DAQ list is only
     * valid if all of its ODT DTOs contain the configured sample count. */
    for (odtIdx = (XcpDaq_ODTIntegerType)0; odtIdx < listConf->numOdts; ++odtIdx) {
        XcpDaq_ODTType const *odt            = XcpDaq_GetOdt(daqListNumber, odtIdx);
        uint32_t              odtStorageSize = 0U;
        uint16_t              dtoOverhead    = UINT16(0);

        if (odt == XCP_NULL) {
            return XCP_FALSE;
        }
    #if !((XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN))
        dtoOverhead += UINT16(1);
    #endif
    #if XCP_DAQ_ENABLE_TIMESTAMPING == XCP_ON
        if ((odtIdx == (XcpDaq_ODTIntegerType)0) && (insertTimestamp == XCP_TRUE)) {
            dtoOverhead += XCP_DAQ_TIMESTAMP_SIZE;
        }
    #endif
        if (dtoOverhead > UINT16(XCP_MAX_DTO)) {
            return XCP_FALSE;
        }
        for (entryIdx = (XcpDaq_ODTEntryIntegerType)0; entryIdx < odt->numOdtEntries; ++entryIdx) {
            XcpDaq_ODTEntryType entry            = XcpDaq_GetOdtEntryValues(daqListNumber, odtIdx, entryIdx);
            uint32_t            entryStorageSize = (uint32_t)entry.length * (uint32_t)listState->packed_sample_count;

            if ((entry.length == UINT8(0)) || (odtStorageOffset > capacity) || (odtStorageSize > (capacity - odtStorageOffset)) ||
                (entryStorageSize > (capacity - odtStorageOffset - odtStorageSize)) ||
                (entryStorageSize > (uint32_t)(UINT16(XCP_MAX_DTO) - dtoOverhead))) {
                return XCP_FALSE;
            }
            odtStorageSize += entryStorageSize;
        }
        odtStorageOffset += odtStorageSize;
    }
    if (odtStorageOffset != listState->packed_fill) {
        return XCP_FALSE;
    }
    odtStorageOffset = 0U;

    for (odtIdx = (XcpDaq_ODTIntegerType)0; odtIdx < listConf->numOdts; ++odtIdx) {
        XcpDaq_ODTType const *odt                = XcpDaq_GetOdt(daqListNumber, odtIdx);
        uint8_t               data[XCP_MAX_DTO]  = { 0 };
        uint16_t              offset             = UINT16(0);
        uint32_t              odtStorageSize     = 0U;
        uint32_t              entryStorageOffset = odtStorageOffset;
        uint16_t              sampleIdx;

        if (odt == XCP_NULL) {
            return XCP_FALSE;
        }
    #if !((XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN))
        data[offset++] = (uint8_t)(firstPid + odtIdx);
    #endif
    #if XCP_DAQ_ENABLE_TIMESTAMPING == XCP_ON
        if ((odtIdx == (XcpDaq_ODTIntegerType)0) && (insertTimestamp == XCP_TRUE)) {
            uint32_t dtoTimestamp = (listState->packed_ts_mode == XCP_DAQ_PACKED_TIMESTAMP_FIRST_SAMPLE) ?
                                        listState->packed_first_timestamp :
                                        timestamp;

            if ((uint16_t)(offset + XCP_DAQ_TIMESTAMP_SIZE) > UINT16(XCP_MAX_DTO)) {
                return XCP_FALSE;
            }
        #if XCP_DAQ_TIMESTAMP_SIZE == 1
            data[offset] = (uint8_t)dtoTimestamp;
        #elif XCP_DAQ_TIMESTAMP_SIZE == 2
            data[offset]     = Xcp_WordByte((uint16_t)dtoTimestamp, 0);
            data[offset + 1] = Xcp_WordByte((uint16_t)dtoTimestamp, 1);
        #else
            XcpDaq_CopyMemory(&data[offset], &dtoTimestamp, XCP_DAQ_TIMESTAMP_SIZE);
        #endif
            offset += XCP_DAQ_TIMESTAMP_SIZE;
        }
    #else
        (void)timestamp;
        (void)insertTimestamp;
    #endif
        if ((listState->packed_mode == XCP_DAQ_PACKED_MODE_ELEMENT_GROUPED)) {
            for (entryIdx = (XcpDaq_ODTEntryIntegerType)0; entryIdx < odt->numOdtEntries; ++entryIdx) {
                XcpDaq_ODTEntryType entry            = XcpDaq_GetOdtEntryValues(daqListNumber, odtIdx, entryIdx);
                uint32_t            entryStorageSize = (uint32_t)entry.length * (uint32_t)listState->packed_sample_count;

                if ((entryStorageSize > (capacity - entryStorageOffset)) ||
                    (entryStorageSize > (uint32_t)(UINT16(XCP_MAX_DTO) - offset))) {
                    return XCP_FALSE;
                }
                XcpDaq_CopyMemory(&data[offset], &listState->packed_buffer[entryStorageOffset], entryStorageSize);
                offset += (uint16_t)entryStorageSize;
                entryStorageOffset += entryStorageSize;
                odtStorageSize += entryStorageSize;
            }
        } else {
            for (sampleIdx = UINT16(0); sampleIdx < listState->packed_sample_count; ++sampleIdx) {
                entryStorageOffset = odtStorageOffset;
                for (entryIdx = (XcpDaq_ODTEntryIntegerType)0; entryIdx < odt->numOdtEntries; ++entryIdx) {
                    XcpDaq_ODTEntryType entry            = XcpDaq_GetOdtEntryValues(daqListNumber, odtIdx, entryIdx);
                    uint32_t            entryStorageSize = (uint32_t)entry.length * (uint32_t)listState->packed_sample_count;
                    uint32_t            sampleOffset     = entryStorageOffset + (uint32_t)entry.length * (uint32_t)sampleIdx;

                    if ((entryStorageSize > (capacity - entryStorageOffset)) ||
                        ((uint32_t)entry.length > (capacity - sampleOffset)) ||
                        ((uint16_t)entry.length > (uint16_t)(UINT16(XCP_MAX_DTO) - offset))) {
                        return XCP_FALSE;
                    }
                    XcpDaq_CopyMemory(&data[offset], &listState->packed_buffer[sampleOffset], entry.length);
                    offset += entry.length;
                    entryStorageOffset += entryStorageSize;
                    odtStorageSize += entryStorageSize;
                }
            }
        }
    #if (XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN)
        (void)XcpDaq_QueueEnqueue(offset, data, (uint32_t)XCP_DAQ_CAN_ID_BASE + (uint32_t)(firstPid + odtIdx));
    #else
        (void)XcpDaq_QueueEnqueue(offset, data);
    #endif
        odtStorageOffset += odtStorageSize;
    }
    return XCP_TRUE;
}
#endif /* XCP_DAQ_ENABLE_PACKED_MODE */

XCP_STATIC void XcpDaq_StartStopLists(XcpDaq_ListTransitionType transition) {
    XcpDaq_ListIntegerType idx   = 0;
    XcpDaq_ListStateType  *entry = XCP_NULL;

    for (idx = (XcpDaq_ListIntegerType)0; idx < XcpDaq_GetListCount(); ++idx) {
        entry = XcpDaq_GetListState(idx);
        if ((entry->mode & XCP_DAQ_LIST_MODE_SELECTED) == XCP_DAQ_LIST_MODE_SELECTED) {
            if (transition == DAQ_LIST_TRANSITION_START) {
                entry->mode |= XCP_DAQ_LIST_MODE_STARTED;
                /* printf("Started DAQ list #%u\n", idx); */
            } else if (transition == DAQ_LIST_TRANSITION_STOP) {
                entry->mode &= UINT8(~XCP_DAQ_LIST_MODE_STARTED);
#if XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON
                XcpDaq_ResetPackedCollection(entry);
#endif
                /* printf("Stopped DAQ list #%u\n", idx); */
            } else {
                /* Do nothing (to keep MISRA happy). */
            }
            /*
             *  The slave has to reset the SELECTED flag in the mode at
             * GET_DAQ_LIST_MODE as soon as the related START_STOP_SYNCH or
             * SET_REQUEST have been acknowledged.
             */
            entry->mode &= UINT8(~XCP_DAQ_LIST_MODE_SELECTED);
            XcpDaq_CommitListStateToEntity(idx);
        }
    }
}

bool XcpDaq_GetFirstPid(XcpDaq_ListIntegerType daqListNumber, XcpDaq_ODTIntegerType *firstPID) {
    XcpDaq_ListIntegerType              listIdx = 0;
    XcpDaq_ListConfigurationType const *daqList = XCP_NULL;
    bool                                result  = (bool)XCP_TRUE;
    XcpDaq_ODTIntegerType               tmp     = (XcpDaq_ODTIntegerType)0;

    if (daqListNumber > (XcpDaq_GetListCount() - UINT16(1))) {
        result = (bool)XCP_FALSE;
    } else {
        for (listIdx = UINT16(0); listIdx < daqListNumber; ++listIdx) {
            daqList = XcpDaq_GetListConfiguration(listIdx);
            tmp += daqList->numOdts;
        }
    }
    *firstPID = tmp;
    return result;
}

/*
**  Debugging / Testing interface.
*/
#if XCP_BUILD_TYPE == XCP_DEBUG_BUILD

void XcpDaq_GetCounts(XCP_DAQ_ENTITY_TYPE *entityCount, XCP_DAQ_ENTITY_TYPE *listCount, XCP_DAQ_ENTITY_TYPE *odtCount) {
    #if (XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON)
    *entityCount = XcpDaq_EntityCount;
    *listCount   = XcpDaq_ListCount;
    *odtCount    = XcpDaq_OdtCount;
    #endif
}

uint16_t XcpDaq_TotalDynamicEntityCount(void) {
    return UINT16(XCP_DAQ_MAX_DYNAMIC_ENTITIES);
}

XcpDaq_EntityType *XcpDaq_GetDynamicEntities(void) {
    return &XcpDaq_Entities[0];
}

XcpDaq_EntityType *XcpDaq_GetDynamicEntity(uint16_t num) {
    return &XcpDaq_Entities[num];
}

void XcpDaq_QueueGetVar(XcpDaq_QueueType *var) {
    XcpUtl_MemCopy(var, &XcpDaq_Queue, sizeof(XcpDaq_QueueType));
}

#endif /* XCP_BUILD_TYPE */

// #if XCP_DAQ_ENABLE_DYNAMIC_LISTS == XCP_ON

/*
** XCP 1.4 Packed DAQ Mode implementation.
*/
#if XCP_DAQ_ENABLE_PACKED_MODE == XCP_ON

void XcpDaq_SetPackedMode(XcpDaq_ListIntegerType daqListNumber, uint8_t packedMode, uint8_t tsMode, uint16_t sampleCount) {
    XcpDaq_ListStateType *listState = XcpDaq_GetListState(daqListNumber);

    if (listState == XCP_NULL) {
        return;
    }
    listState->packed_mode         = packedMode;
    listState->packed_ts_mode      = tsMode;
    listState->packed_sample_count = sampleCount;
    XcpDaq_ResetPackedCollection(listState);
    XcpDaq_CommitListStateToEntity(daqListNumber);
}

void XcpDaq_GetPackedMode(XcpDaq_ListIntegerType daqListNumber, uint8_t *packedMode, uint8_t *tsMode, uint16_t *sampleCount) {
    XcpDaq_ListStateType const *listState = XcpDaq_GetListState(daqListNumber);

    if (listState == XCP_NULL) {
        *packedMode  = XCP_DAQ_PACKED_MODE_NOT_PACKED;
        *tsMode      = UINT8(0);
        *sampleCount = UINT16(1);
        return;
    }
    *packedMode  = listState->packed_mode;
    *tsMode      = listState->packed_ts_mode;
    *sampleCount = listState->packed_sample_count;
}

#endif /* XCP_DAQ_ENABLE_PACKED_MODE */

#if XCP_DAQ_ENABLE_QUEUING == XCP_ON
void XcpDaq_QueueInit(void) {
    uint8_t idx;

    XcpDaq_Queue.head = XcpDaq_Queue.tail = UINT8(0);
    XcpDaq_Queue.overload                 = (bool)XCP_FALSE;
    for (idx = UINT8(0); idx < UINT8(XCP_DAQ_QUEUE_SIZE); ++idx) {
        // XcpUtl_ZeroMem(&XcpDaq_QueueDTOs[idx], sizeof(Xcp_PduType));
        XcpUtl_ZeroMem(&XcpDaq_QueueDTOs[idx], sizeof(XcpDaq_QueueDTOs[idx]));
    }
}

bool XcpDaq_QueueFull(void) {
    return ((XcpDaq_Queue.head + UINT8(1)) % UINT8(XCP_DAQ_QUEUE_SIZE)) == XcpDaq_Queue.tail;
}

bool XcpDaq_QueueEmpty(void) {
    return XcpDaq_Queue.head == XcpDaq_Queue.tail;
}

    #if (XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN)
bool XcpDaq_QueueEnqueue(uint16_t len, uint8_t const *data, uint32_t can_id) {
    #else
bool XcpDaq_QueueEnqueue(uint16_t len, uint8_t const *data) {
    #endif
    if (XcpDaq_QueueFull()) {
        XcpDaq_Queue.overload = (bool)XCP_TRUE;
        return (bool)XCP_FALSE;
    }

    XcpDaq_QueueDTOs[XcpDaq_Queue.head].len = len;
    #if (XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN)
    XcpDaq_QueueDTOs[XcpDaq_Queue.head].can_id = can_id;
    #endif

    // XCP_ASSERT_LE(len, XCP_MAX_DTO);
    if (len > XCP_MAX_DTO) {
        return (bool)XCP_FALSE;
    }

    XcpUtl_MemCopy(XcpDaq_QueueDTOs[XcpDaq_Queue.head].data, data, len);
    XcpDaq_Queue.head = (XcpDaq_Queue.head + UINT8(1)) % UINT8(XCP_DAQ_QUEUE_SIZE);
    return (bool)XCP_TRUE;
}

    #if (XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN)
bool XcpDaq_QueueDequeue(uint16_t *len, uint8_t *data, uint32_t *can_id) {
    #else
bool XcpDaq_QueueDequeue(uint16_t *len, uint8_t *data) {
    #endif
    uint16_t dto_len;

    if (XcpDaq_QueueEmpty()) {
        return (bool)XCP_FALSE;
    }
    dto_len = XcpDaq_QueueDTOs[XcpDaq_Queue.tail].len;
    // XCP_ASSERT_LE(dto_len, XCP_MAX_DTO);
    if (dto_len > XCP_MAX_DTO) {
        return (bool)XCP_FALSE;
    }
    *len = dto_len;
    #if (XCP_DAQ_ENABLE_PID_OFF == XCP_ON) && (XCP_TRANSPORT_LAYER == XCP_ON_CAN)
    *can_id = XcpDaq_QueueDTOs[XcpDaq_Queue.tail].can_id;
    #endif
    XcpUtl_MemCopy(data, XcpDaq_QueueDTOs[XcpDaq_Queue.tail].data, dto_len);
    XcpDaq_Queue.tail = (XcpDaq_Queue.tail + UINT8(1)) % UINT8(XCP_DAQ_QUEUE_SIZE);
    return (bool)XCP_TRUE;
}

// #endif /* XCP_DAQ_ENABLE_DYNAMIC_LISTS */
#endif /* XCP_DAQ_ENABLE_QUEUING */
