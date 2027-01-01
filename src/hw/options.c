/*
 * BlueParrot XCP
 *
 * (C) 2021 by Christoph Schueler <github.com/Christoph2,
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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__linux__)
    #include <getopt.h>
#endif

/*!!! START-INCLUDE-SECTION !!!*/
#include "xcp.h"
#include "xcp_config.h"
/*!!! END-INCLUDE-SECTION !!!*/

#if XCP_TRANSPORT_LAYER == XCP_ON_ETHERNET
static const char OPTION_STR[] = "htu46p:";
#elif XCP_TRANSPORT_LAYER == XCP_ON_CAN
static const char OPTION_STR[] = "hi:f";
#endif

#if defined(_WIN32)
void parse_options(int argc, char **argv, Xcp_OptionsType *options) {
    int   idx;
    char *arg;
    #if XCP_TRANSPORT_LAYER == XCP_ON_ETHERNET
    options->ipv6 = XCP_FALSE;
    options->tcp  = XCP_TRUE;
    #if defined(XCP_ON_ETHERNET_PORT)
    options->port = XCP_ON_ETHERNET_PORT;
    #else
    options->port = XCP_ETH_DEFAULT_PORT;
    #endif

    if (argc >= 2) {
        for (idx = 1; idx < argc; ++idx) {
            arg = argv[idx];
            if ((arg[0] != '/') && (arg[0] != '-')) {
                continue;
            }
            switch (arg[1]) {
                case '4':
                    options->ipv6 = XCP_FALSE;
                    break;
                case '6':
                    options->ipv6 = XCP_TRUE;
                    break;
                case 'u':
                    options->tcp = XCP_FALSE;
                    break;
                case 't':
                    options->tcp = XCP_TRUE;
                    break;
                case 'p':
                    if (idx + 1 < argc) {
                        options->port = (uint16_t)atoi(argv[++idx]);
                    }
                    break;
                case 'h':
                    break;
                default:
                    break;
            }
        }
    }
    #elif XCP_TRANSPORT_LAYER == XCP_ON_CAN

    #else

    #endif
}
#else

void usage(void) {
    printf("\nparameter summary: \n");
    #if XCP_TRANSPORT_LAYER == XCP_ON_ETHERNET
    printf("-h\t  this message.\n");
    printf("-t\t  TCP\t\t  default: TRUE\n");
    printf("-u\t  UDP\t\t  default: FALSE\n");
    printf("-4\t  IPv4\t\t  default: TRUE\n");
    printf("-6\t  IPv6\t\t  default: FALSE\n");
    #if defined(XCP_ON_ETHERNET_PORT)
    printf("-p <port> port to listen  default: %u\n", (unsigned)XCP_ON_ETHERNET_PORT);
    #else
    printf("-p <port> port to listen  default: %u\n", (unsigned)XCP_ETH_DEFAULT_PORT);
    #endif
    #elif XCP_TRANSPORT_LAYER == XCP_ON_CAN
    printf("-h\tthis message.\n");
    printf("-f\t\tuse CAN-FD\t\tdefault: FALSE\n");
    printf("-i <if-name>\tinterface to use\tdefault: vcan0\n");
    #endif
    exit(0);
}

void parse_options(int argc, char **argv, Xcp_OptionsType *options) {
    int opt;
    int res;

    #if XCP_TRANSPORT_LAYER == XCP_ON_ETHERNET
    int p_assigned = 0;
    int v_assigned = 0;

    options->tcp  = XCP_TRUE;
    options->ipv6 = XCP_FALSE;
    #if defined(XCP_ON_ETHERNET_PORT)
    options->port = XCP_ON_ETHERNET_PORT;
    #else
    options->port = XCP_ETH_DEFAULT_PORT;
    #endif
    #elif XCP_TRANSPORT_LAYER == XCP_ON_CAN
    int if_assigned = 0;
    options->fd     = XCP_FALSE;
    #endif

    while ((opt = getopt(argc, argv, OPTION_STR)) != -1) {
        switch (opt) {
            case 'h':
            case '?':
                usage();
                break; /* never reached. */
    #if XCP_TRANSPORT_LAYER == XCP_ON_ETHERNET
            case 't':
                if (p_assigned) {
                    printf("-t and -u options are mutual exclusive.\n");
                    exit(1);
                }
                p_assigned   = XCP_TRUE;
                options->tcp = XCP_TRUE;
                break;
            case 'u':
                if (p_assigned) {
                    printf("-t and -u options are mutual exclusive.\n");
                    exit(1);
                }
                p_assigned   = XCP_TRUE;
                options->tcp = XCP_FALSE;
                break;
            case '4':
                if (v_assigned) {
                    printf("-4 and -6 options are mutual exclusive.\n");
                    exit(1);
                }
                v_assigned    = XCP_TRUE;
                options->ipv6 = XCP_FALSE;
                break;
            case '6':
                if (v_assigned) {
                    printf("-4 and -6 options are mutual exclusive.\n");
                    exit(1);
                }
                v_assigned    = XCP_TRUE;
                options->ipv6 = XCP_TRUE;
                break;
            case 'p':
                options->port = (uint16_t)atoi(optarg);
                break;
    #elif XCP_TRANSPORT_LAYER == XCP_ON_CAN
            case 'f':
                options->fd = XCP_TRUE;
                break;
            case 'i':
                if_assigned = 1;
                strncpy(options->can_interf, optarg, sizeof(options->can_interf) - 1);
                options->can_interf[sizeof(options->can_interf) - 1] = '\0';
                break;
    #endif
        }
    }

    #if XCP_TRANSPORT_LAYER == XCP_ON_CAN
    if (!if_assigned) {
        strncpy(options->can_interf, XCP_SOCKET_CAN_DEFAULT_IF, sizeof(options->can_interf) - 1);
        options->can_interf[sizeof(options->can_interf) - 1] = '\0';
    }
    #endif
}
#endif
