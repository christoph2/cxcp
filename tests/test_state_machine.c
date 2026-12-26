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
 * File: test_state_machine.c
 * Purpose:
 *   Conformance tests for the XCP slave state machine (STATE-001 ..
 *   STATE-011 of the RESUME mode specification, module level).
 */

#include <assert.h>
#include <stdio.h>

#include "xcp.h"

static void test_startup_selection(void) {
    /* STATE-003: startup without a stored RESUME configuration selects
     * DISCONNECTED. */
    XcpSm_Init((bool)XCP_FALSE);
    assert(XcpSm_GetState() == XCP_SM_DISCONNECTED);

    /* STATE-002: startup with a stored RESUME configuration selects RESUME. */
    XcpSm_Init((bool)XCP_TRUE);
    assert(XcpSm_GetState() == XCP_SM_RESUME);
}

static void test_connect_transitions(void) {
    XcpSm_TransitionResultType result;

    /* DISCONNECTED + CONNECT -> CONNECTED. */
    XcpSm_Init((bool)XCP_FALSE);
    result = XcpSm_Dispatch(XCP_SM_EVENT_CONNECT, XCP_SM_SEVERITY_INFORMATION);
    assert(result.previous == XCP_SM_DISCONNECTED);
    assert(result.current == XCP_SM_CONNECTED);
    assert(result.accepted == (bool)XCP_TRUE);
    assert(result.changed == (bool)XCP_TRUE);

    /* STATE-006: CONNECT while already CONNECTED is acknowledged; the
     * state remains CONNECTED. */
    result = XcpSm_Dispatch(XCP_SM_EVENT_CONNECT, XCP_SM_SEVERITY_INFORMATION);
    assert(result.accepted == (bool)XCP_TRUE);
    assert(result.changed == (bool)XCP_FALSE);
    assert(result.current == XCP_SM_CONNECTED);

    /* STATE-008: RESUME + CONNECT -> CONNECTED. The transition itself does
     * not touch other subsystem state; the integration layer preserves the
     * running DTO transfer (no DAQ reset on this transition). */
    XcpSm_Init((bool)XCP_TRUE);
    result = XcpSm_Dispatch(XCP_SM_EVENT_CONNECT, XCP_SM_SEVERITY_INFORMATION);
    assert(result.accepted == (bool)XCP_TRUE);
    assert(result.current == XCP_SM_CONNECTED);
}

static void test_disconnect(void) {
    XcpSm_TransitionResultType result;

    XcpSm_Init((bool)XCP_FALSE);
    (void)XcpSm_Dispatch(XCP_SM_EVENT_CONNECT, XCP_SM_SEVERITY_INFORMATION);

    /* STATE-009: DISCONNECT in CONNECTED -> DISCONNECTED. */
    result = XcpSm_Dispatch(XCP_SM_EVENT_DISCONNECT, XCP_SM_SEVERITY_INFORMATION);
    assert(result.accepted == (bool)XCP_TRUE);
    assert(result.current == XCP_SM_DISCONNECTED);

    /* DISCONNECT while disconnected is ignored. */
    result = XcpSm_Dispatch(XCP_SM_EVENT_DISCONNECT, XCP_SM_SEVERITY_INFORMATION);
    assert(result.accepted == (bool)XCP_FALSE);
    assert(result.changed == (bool)XCP_FALSE);

    /* DISCONNECT in RESUME is ignored (RESUME only accepts CONNECT). */
    XcpSm_Init((bool)XCP_TRUE);
    result = XcpSm_Dispatch(XCP_SM_EVENT_DISCONNECT, XCP_SM_SEVERITY_INFORMATION);
    assert(result.accepted == (bool)XCP_FALSE);
    assert(result.current == XCP_SM_RESUME);
}

static void test_command_admissibility(void) {
    XcpSm_TransitionResultType result;

    /* STATE-004: DISCONNECTED ignores ordinary commands. */
    XcpSm_Init((bool)XCP_FALSE);
    result = XcpSm_Dispatch(XCP_SM_EVENT_COMMAND, XCP_SM_SEVERITY_INFORMATION);
    assert(result.accepted == (bool)XCP_FALSE);
    assert(result.changed == (bool)XCP_FALSE);

    /* STATE-007: RESUME ignores ordinary commands. */
    XcpSm_Init((bool)XCP_TRUE);
    result = XcpSm_Dispatch(XCP_SM_EVENT_COMMAND, XCP_SM_SEVERITY_INFORMATION);
    assert(result.accepted == (bool)XCP_FALSE);
    assert(result.changed == (bool)XCP_FALSE);

    /* STATE-005: CONNECTED processes commands. */
    (void)XcpSm_Dispatch(XCP_SM_EVENT_CONNECT, XCP_SM_SEVERITY_INFORMATION);
    result = XcpSm_Dispatch(XCP_SM_EVENT_COMMAND, XCP_SM_SEVERITY_INFORMATION);
    assert(result.accepted == (bool)XCP_TRUE);
    assert(result.changed == (bool)XCP_FALSE);
}

static void test_error_severity(void) {
    XcpSm_TransitionResultType result;

    XcpSm_Init((bool)XCP_FALSE);
    (void)XcpSm_Dispatch(XCP_SM_EVENT_CONNECT, XCP_SM_SEVERITY_INFORMATION);

    /* STATE-010: severity S0-S2 does not change the top-level state. */
    result = XcpSm_Dispatch(XCP_SM_EVENT_ERROR, XCP_SM_SEVERITY_INFORMATION);
    assert(result.accepted == (bool)XCP_TRUE);
    assert(result.changed == (bool)XCP_FALSE);

    result = XcpSm_Dispatch(XCP_SM_EVENT_ERROR, XCP_SM_SEVERITY_WARNING);
    assert(result.changed == (bool)XCP_FALSE);

    result = XcpSm_Dispatch(XCP_SM_EVENT_ERROR, XCP_SM_SEVERITY_ERROR);
    assert(result.changed == (bool)XCP_FALSE);
    assert(XcpSm_GetState() == XCP_SM_CONNECTED);

    /* STATE-011: severity S3 forces DISCONNECTED. */
    result = XcpSm_Dispatch(XCP_SM_EVENT_ERROR, XCP_SM_SEVERITY_FATAL);
    assert(result.accepted == (bool)XCP_TRUE);
    assert(result.changed == (bool)XCP_TRUE);
    assert(result.current == XCP_SM_DISCONNECTED);

    /* Errors while disconnected do not change the state. */
    result = XcpSm_Dispatch(XCP_SM_EVENT_ERROR, XCP_SM_SEVERITY_FATAL);
    assert(result.accepted == (bool)XCP_FALSE);
    assert(result.changed == (bool)XCP_FALSE);
}

int main(void) {
    test_startup_selection();
    test_connect_transitions();
    test_disconnect();
    test_command_admissibility();
    test_error_severity();

    printf("test_state_machine: OK\n");
    return 0;
}
