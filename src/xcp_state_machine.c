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
 * File: xcp_state_machine.c
 * Purpose:
 *   XCP slave state machine (ASAM MCD-1 XCP 1.5.0, section 4.1.7).
 *
 *   Pure transition logic without side effects. The three operational
 *   states are DISCONNECTED, CONNECTED and RESUME; the initial START node
 *   is not a persistent state, so the startup state is selected by
 *   XcpSm_Init() (RESUME only when a stored configuration intended for
 *   RESUME mode exists).
 *
 *   Individual command handlers must not modify the top-level state
 *   directly; they dispatch events through XcpSm_Dispatch() and perform
 *   the cleanup/initialization required by the transition result.
 */

/*!!! START-INCLUDE-SECTION !!!*/
#include "xcp.h"
/*!!! END-INCLUDE-SECTION !!!*/

/*
 ** Local Variables.
 */
XCP_STATIC XcpSm_StateType XcpSm_State = XCP_SM_DISCONNECTED;

/*
 ** Global Functions.
 */
void XcpSm_Init(bool resumeEnabled) {
    XcpSm_State = resumeEnabled ? XCP_SM_RESUME : XCP_SM_DISCONNECTED;
}

XcpSm_StateType XcpSm_GetState(void) {
    return XcpSm_State;
}

XcpSm_TransitionResultType XcpSm_Dispatch(XcpSm_EventType event, XcpSm_SeverityType severity) {
    const XcpSm_StateType previous = XcpSm_State;
    bool                  accepted = (bool)XCP_FALSE;

    switch (event) {
        case XCP_SM_EVENT_CONNECT:
            /*
             * STATE-006: The slave must acknowledge a CONNECT when already
             * connected, therefore CONNECT is accepted in every state.
             * DISCONNECTED and RESUME establish the session; RESUME keeps
             * the automatically restored DTO transfer running (the caller
             * must not reset DAQ state on this transition).
             */
            accepted    = (bool)XCP_TRUE;
            XcpSm_State = XCP_SM_CONNECTED;
            break;

        case XCP_SM_EVENT_DISCONNECT:
            /* STATE-009: only a valid DISCONNECT while connected. */
            if (XcpSm_State == XCP_SM_CONNECTED) {
                accepted    = (bool)XCP_TRUE;
                XcpSm_State = XCP_SM_DISCONNECTED;
            }
            break;

        case XCP_SM_EVENT_COMMAND:
            /*
             * STATE-004/005/007: ordinary commands are processed in
             * CONNECTED only. In DISCONNECTED and RESUME the slave ignores
             * them (transport-specific exceptions belong to the transport
             * boundary, not to this state machine).
             */
            accepted = (XcpSm_State == XCP_SM_CONNECTED) ? (bool)XCP_TRUE : (bool)XCP_FALSE;
            break;

        case XCP_SM_EVENT_ERROR:
            /*
             * STATE-010/011: severity S0-S2 does not change the top-level
             * state; severity S3 forces DISCONNECTED. Error severity and
             * XCP error codes are different concepts: an error response is
             * not sufficient evidence for a disconnection.
             */
            if (XcpSm_State == XCP_SM_CONNECTED) {
                accepted = (bool)XCP_TRUE;
                if (severity == XCP_SM_SEVERITY_FATAL) {
                    XcpSm_State = XCP_SM_DISCONNECTED;
                }
            }
            break;

        default:
            /* Keep MISRA/lint happy; no event may reach this point. */
            break;
    }

    XcpSm_TransitionResultType result = { previous, XcpSm_State, accepted,
                                          (previous != XcpSm_State) ? (bool)XCP_TRUE : (bool)XCP_FALSE };
    return result;
}
