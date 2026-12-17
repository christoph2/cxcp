/*
 * BlueParrot XCP
 *
 * (C) 2007-2022 by Christoph Schueler <github.com/Christoph2,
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

#define _CRTDBG_MAP_ALLOC

#include <crtdbg.h>
#include <ctype.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

/*!!! START-INCLUDE-SECTION !!!*/
#include "xcp.h"
#include "xcp_hw.h"

/*!!! END-INCLUDE-SECTION !!!*/

Xcp_MemoryMappingResultType XcpHw_MemoryMapper(Xcp_MtaType *destination, Xcp_MtaType const *source) {
    HMODULE                 module_handle = NULL;
    uint8_t const          *image_base    = XCP_NULL;
    IMAGE_DOS_HEADER const *dos_header    = XCP_NULL;
    IMAGE_NT_HEADERS const *nt_headers    = XCP_NULL;
    uintptr_t               runtime_address;
    uint32_t                rva;

    if (source->ext != 0U) {
        return XCP_MEMORY_NOT_MAPPED;
    }

    rva = (uint32_t)source->address;
    if (!GetModuleHandleExA(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            (LPCSTR)(uintptr_t)&XcpHw_MemoryMapper, &module_handle
        )) {
        return XCP_MEMORY_NOT_MAPPED;
    }

    image_base = (uint8_t const *)module_handle;
    dos_header = (IMAGE_DOS_HEADER const *)image_base;
    if ((dos_header == XCP_NULL) || (dos_header->e_magic != IMAGE_DOS_SIGNATURE)) {
        return XCP_MEMORY_NOT_MAPPED;
    }

    nt_headers = (IMAGE_NT_HEADERS const *)(image_base + dos_header->e_lfanew);
    if ((nt_headers == XCP_NULL) || (nt_headers->Signature != IMAGE_NT_SIGNATURE)) {
        return XCP_MEMORY_NOT_MAPPED;
    }

    runtime_address = (uintptr_t)source->address;
    if ((runtime_address >= (uintptr_t)image_base) &&
        (runtime_address < ((uintptr_t)image_base + (uintptr_t)nt_headers->OptionalHeader.SizeOfImage))) {
        destination->address = source->address;
        destination->ext     = source->ext;
        return XCP_MEMORY_MAPPED;
    }

    if (rva >= (uint32_t)nt_headers->OptionalHeader.SizeOfImage) {
        return XCP_MEMORY_NOT_MAPPED;
    }

    destination->address = (Xcp_PointerSizeType)(image_base + rva);
    destination->ext     = source->ext;

    return XCP_MEMORY_MAPPED;
}

/*
**  Local Types.
*/
typedef struct tagHwStateType {
    LARGE_INTEGER StartingTime;
    LARGE_INTEGER TicksPerSecond;
    bool          Initialized;
} HwStateType;

/*
** Local Defines.
*/
#define TIMER_PS_1US   (1000000UL)
#define TIMER_PS_10US  (100000UL)
#define TIMER_PS_100US (10000UL)

#define TIMER_PS_1MS   (1000UL)
#define TIMER_PS_10MS  (100UL)
#define TIMER_PS_100MS (10UL)
#define TIMER_PS_1S    (1UL)

/* Set timer prescaler value. */
#if XCP_DAQ_TIMESTAMP_UNIT == XCP_DAQ_TIMESTAMP_UNIT_1US
    #define XCP_HW_TIMER_PRESCALER (TIMER_PS_1US)
#elif XCP_DAQ_TIMESTAMP_UNIT == XCP_DAQ_TIMESTAMP_UNIT_10US
    #define XCP_HW_TIMER_PRESCALER (TIMER_PS_10US)
#elif XCP_DAQ_TIMESTAMP_UNIT == XCP_DAQ_TIMESTAMP_UNIT_100US
    #define XCP_HW_TIMER_PRESCALER (TIMER_PS_100US)
#elif XCP_DAQ_TIMESTAMP_UNIT == XCP_DAQ_TIMESTAMP_UNIT_1MS
    #define XCP_HW_TIMER_PRESCALER (TIMER_PS_1MS)
#elif XCP_DAQ_TIMESTAMP_UNIT == XCP_DAQ_TIMESTAMP_UNIT_10MS
    #define XCP_HW_TIMER_PRESCALER (TIMER_PS_10MS)
#elif XCP_DAQ_TIMESTAMP_UNIT == XCP_DAQ_TIMESTAMP_UNIT_100MS
    #define XCP_HW_TIMER_PRESCALER (TIMER_PS_100MS)
#elif XCP_DAQ_TIMESTAMP_UNIT == XCP_DAQ_TIMESTAMP_UNIT_1S
    #define XCP_HW_TIMER_PRESCALER (TIMER_PS_1S)
#else
    #error Timestamp-unit not supported.
#endif  // XCP_DAQ_TIMESTAMP_UNIT

#define TIMER_MASK_1 (0x000000FFUL)
#define TIMER_MASK_2 (0x0000FFFFUL)
#define TIMER_MASK_4 (0xFFFFFFFFUL)

/*
**  Local Function Prototypes.
*/
static void XcpHw_InitLocks(void);

static void XcpHw_DeinitLocks();

static uint64_t XcpHw_GetElapsedTime(uint32_t prescaler);

/*
**  External Function Prototypes.
*/
void XcpTl_PrintConnectionInformation(void);

void FlsEmu_Info(void);

void XcpDaq_Info(void);

void XcpDaq_PrintDAQDetails();

bool XcpDaq_QueueEmpty(void);

bool XcpDaq_QueueDequeue(uint16_t *len, uint8_t *data);

void XcpHw_MainFunction(void);

void exitFunc(void);

/*
**  Local Variables.
*/
static HwStateType HwState = { 0 };
CRITICAL_SECTION   XcpHw_Locks[XCP_HW_LOCK_COUNT];

/*
**  Global Functions.
*/
void XcpHw_Init(void) {
    fflush(stdout);
    QueryPerformanceFrequency(&HwState.TicksPerSecond);
    QueryPerformanceCounter(&HwState.StartingTime);
    HwState.Initialized = (HwState.TicksPerSecond.QuadPart != 0);
    XcpHw_InitLocks();
}

void XcpHw_Deinit(void) {
    XcpHw_DeinitLocks();
    HwState.Initialized = false;
}

static uint64_t XcpHw_GetElapsedTime(uint32_t prescaler) {
    LARGE_INTEGER Now;
    LARGE_INTEGER Elapsed;

    if (!HwState.Initialized || HwState.TicksPerSecond.QuadPart == 0 || prescaler == 0U) {
        return 0ULL;
    }

    QueryPerformanceCounter(&Now);
    Elapsed.QuadPart = Now.QuadPart - HwState.StartingTime.QuadPart;
    /* Avoid divide-by-zero and improve precision by multiplying first. */
    Elapsed.QuadPart = (Elapsed.QuadPart * (int64_t)prescaler) / HwState.TicksPerSecond.QuadPart;
    return (uint64_t)Elapsed.QuadPart;
}

uint32_t XcpHw_GetTimerCounter(void) {
    uint64_t Now = XcpHw_GetElapsedTime(XCP_HW_TIMER_PRESCALER);

#if XCP_DAQ_TIMESTAMP_SIZE == XCP_DAQ_TIMESTAMP_SIZE_1
    return (uint32_t)Now & TIMER_MASK_1;
#elif XCP_DAQ_TIMESTAMP_SIZE == XCP_DAQ_TIMESTAMP_SIZE_2
    return (uint32_t)Now & TIMER_MASK_2;
#elif XCP_DAQ_TIMESTAMP_SIZE == XCP_DAQ_TIMESTAMP_SIZE_4
    return (uint32_t)Now & TIMER_MASK_4;
#else
    #error Timestamp-size not supported.
#endif  // XCP_DAQ_TIMESTAMP_SIZE
}

uint32_t XcpHw_GetTimerCounterMS(void) {
    return (uint32_t)((XcpHw_GetElapsedTime(TIMER_PS_1MS)) & TIMER_MASK_4);
}

static void XcpHw_InitLocks(void) {
    uint8_t idx = UINT8(0);

    for (idx = UINT8(0); idx < XCP_HW_LOCK_COUNT; ++idx) {
        InitializeCriticalSection(&XcpHw_Locks[idx]);
    }
}

static void XcpHw_DeinitLocks(void) {
    uint8_t idx = UINT8(0);

    for (idx = UINT8(0); idx < XCP_HW_LOCK_COUNT; ++idx) {
        DeleteCriticalSection(&XcpHw_Locks[idx]);
    }
}

void XcpHw_AcquireLock(uint8_t lockIdx) {
    if (lockIdx >= XCP_HW_LOCK_COUNT) {
        return;
    }
    EnterCriticalSection(&XcpHw_Locks[lockIdx]);
}

void XcpHw_ReleaseLock(uint8_t lockIdx) {
    if (lockIdx >= XCP_HW_LOCK_COUNT) {
        return;
    }
    LeaveCriticalSection(&XcpHw_Locks[lockIdx]);
}

void XcpHw_ErrorMsg(char * const fun, int errorCode) {
    char buffer[1024];

    ZeroMemory(buffer, sizeof(buffer));
    DWORD len = FormatMessage(
        FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, (DWORD)errorCode,
        MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), buffer, (DWORD)sizeof(buffer), NULL
    );
    if (len == 0) {
        fprintf(stderr, "[%s] failed with: [%d]\n", fun, errorCode);
        return;
    }
    fprintf(stderr, "[%s] failed with: [%d] %s", fun, errorCode, buffer);
    fflush(stderr);
}

/*
 *
 * Sleep for `usec` microseconds.
 *
 */
void XcpHw_Sleep(uint64_t usec) {
    HANDLE        timer;
    LARGE_INTEGER ft;

    ZeroMemory(&ft, sizeof(LARGE_INTEGER));
    ft.QuadPart = -(10 * (int64_t)usec);
    timer       = CreateWaitableTimer(NULL, TRUE, NULL);
    if (timer == NULL) {
        /* Fallback: millisekundengenau schlafen */
        DWORD ms = (DWORD)(usec / 1000ULL);
        if (ms == 0 && usec > 0) {
            ms = 1;
        }
        Sleep(ms);
        return;
    }
    if (!SetWaitableTimer(timer, &ft, 0, NULL, NULL, 0)) {
        CloseHandle(timer);
        DWORD ms = (DWORD)(usec / 1000ULL);
        if (ms == 0 && usec > 0) {
            ms = 1;
        }
        Sleep(ms);
        return;
    }
    WaitForSingleObject(timer, INFINITE);
    CloseHandle(timer);
}
