Configuration reference
=======================

Every CXCP target must provide ``xcp_config.h`` on its include path before
``xcp.h`` is included. The header selects protocol capabilities and establishes
the resource limits for one firmware image. Copy the configuration nearest to
your target and modify it incrementally.

Use ``XCP_ON`` and ``XCP_OFF`` for Boolean switches. The complete definitions,
defaults, and compile-time compatibility checks live in ``inc/xcp.h``; that
header is authoritative when this reference and a diagnostic differ.

Core identity and behavior
--------------------------

``XCP_GET_ID_0`` and ``XCP_GET_ID_1`` provide the standard GET_ID responses.
``XCP_BUILD_TYPE`` selects debug or release behavior, while
``XCP_ENABLE_EXTERN_C_GUARDS`` enables C linkage when the header is consumed
from C++. Set ``XCP_ADDRESS_GRANULARITY`` to describe the target
representation. The target byte order is detected at runtime and advertised
in CONNECT; the former ``XCP_BYTE_ORDER`` configuration option is ignored.
The A2L byte order must match the target.

``XCP_CHECKSUM_METHOD`` selects the checksum algorithm. When
``XCP_CHECKSUM_CHUNKED_CALCULATION`` is enabled, the periodic core processing
continues a checksum in chunks of ``XCP_CHECKSUM_CHUNK_SIZE``; use
``XCP_CHECKSUM_MAXIMUM_BLOCK_SIZE`` to reject excessive requests (zero means
unlimited). ``XCP_MAIN_FUNCTION_PERIOD`` documents the intended call period of
the application main function.

Resource protection starts with the per-resource state selected by
``XCP_PROTECT_CAL``, ``XCP_PROTECT_PAG``, ``XCP_PROTECT_DAQ``,
``XCP_PROTECT_STIM``, and ``XCP_PROTECT_PGM``. Seed/key support requires both
``XCP_ENABLE_GET_SEED`` and ``XCP_ENABLE_UNLOCK``.

Optional command groups
-----------------------

Enable only commands that the application needs:

* general services: ``XCP_ENABLE_GET_VERSION``,
  ``XCP_ENABLE_GET_COMM_MODE_INFO``, ``XCP_ENABLE_GET_ID``,
  ``XCP_ENABLE_SET_MTA``, upload, checksum, seed/key, and user-command
  switches;
* calibration: ``XCP_ENABLE_CAL_COMMANDS`` plus DOWNLOAD, DOWNLOAD_MAX,
  SHORT_DOWNLOAD, DOWNLOAD_NEXT, and MODIFY_BITS switches;
* paging: ``XCP_ENABLE_PAG_COMMANDS`` plus its page and segment query/control
  switches;
* DAQ: ``XCP_ENABLE_DAQ_COMMANDS`` plus DAQ query and allocation switches;
  ``XCP_ENABLE_GET_DAQ_LIST_MODE`` and ``XCP_ENABLE_SET_DAQ_LIST_MODE``
  independently enable the optional GET_DAQ_LIST_MODE and SET_DAQ_LIST_MODE
  services; both default to ``XCP_OFF`` when omitted;
* programming: ``XCP_ENABLE_PGM_COMMANDS`` plus its processor, sector, and
  program-transfer switches.

Several options have dependencies. For example, master block mode requires
DOWNLOAD_NEXT. Unsupported features such as STIM, DAQ bit offsets,
prioritization, alternation, address extension, and multiple DAQ lists per
event are rejected by the current header when enabled. Do not use an A2L file
to advertise commands excluded by the firmware configuration.

RESUME mode and persistent DAQ configuration
--------------------------------------------

The XCP slave state machine has the operational states DISCONNECTED,
CONNECTED, and RESUME (ASAM MCD-1 XCP 1.5.0, sections 4.1.7 and 5.3).
``XCP_ENABLE_RESUME_MODE`` enables persistent DAQ configuration. It requires
``XCP_ENABLE_SET_REQUEST`` (SET_REQUEST carries the storage requests),
dynamic DAQ without predefined lists, ``XCP_ENABLE_DAQ_COMMANDS``, and ``XCP_ENABLE_EVENT_PACKET_API``
(EV_RESUME_MODE is mandatory); ``inc/xcp.h`` rejects the combination at
compile time otherwise.

With the option enabled, the slave advertises ``RESUME_SUPPORTED`` in
GET_DAQ_PROCESSOR_INFO. The master selects DAQ lists with
START_STOP_DAQ_LIST(Select) and stores them with
SET_REQUEST(STORE_DAQ_REQ_NO_RESUME) or SET_REQUEST(STORE_DAQ_REQ_RESUME)
together with a Session Configuration ID; CLEAR_DAQ_REQ removes the stored
configuration. Selected lists must form a contiguous prefix starting at list
zero; other selections are rejected to avoid changing list numbers and DTO
PIDs on restore. After a restart, a stored configuration is restored into the
DAQ subsystem. A RESUME record additionally starts its DAQ lists
automatically and puts the slave into the RESUME state. When the transport
becomes ready, it emits EV_RESUME_MODE containing the Session Configuration
ID (and the slave timestamp when timestamping is enabled). In RESUME the slave accepts only
CONNECT; the transition to CONNECTED preserves the running DTO transfer.
Automatic transfer does not begin before the application signals that the
physical communication channel is operational
(``XcpResume_SetTransportReady``). The application or transport must call
this function with true when the channel is ready, and with false when it
becomes unavailable.

``XCP_RESUME_STORAGE_BUFFER_SIZE`` (bytes, default 512) bounds the record
buffer the core uses to serialize a stored configuration; size it for the
largest DAQ configuration the slave stores. The non-volatile storage itself
is supplied by the target through the persistence hooks described in
``hook_functions.rst``; the core never accesses flash or EEPROM directly.

Transport selection
-------------------

Set ``XCP_TRANSPORT_LAYER`` to exactly one of the following values:

====================  ==============================================
Value                 Transport
====================  ==============================================
``XCP_ON_CAN``        XCP on Classic CAN
``XCP_ON_ETHERNET``   XCP on Ethernet
``XCP_ON_SXI``        XCP on SXI serial framing
``XCP_ON_BTH``        Bluetooth adapter (non-standard extension)
====================  ==============================================

Some existing example configurations also define a ``TP_*`` convenience macro
and ``XCP_TRANSPORT_LAYER_TYPE`` for their build selection. Follow the local
example convention; do not select conflicting transports.

``XCP_MAX_CTO`` and ``XCP_MAX_DTO`` define maximum command and data payload
sizes. Classic CAN requires values in the range enforced by ``xcp.h``; the
Ethernet, SXI, and Bluetooth adapters have their own practical transport
limits. CXCP undefines and derives
``XCP_TRANSPORT_LAYER_LENGTH_SIZE``,
``XCP_TRANSPORT_LAYER_COUNTER_SIZE``, and
``XCP_TRANSPORT_LAYER_CHECKSUM_SIZE`` from the selected transport. Application
configuration must not override those derived values.

CAN
^^^

Set ``XCP_ON_CAN_INBOUND_IDENTIFIER`` and
``XCP_ON_CAN_OUTBOUND_IDENTIFIER`` for master-to-slave and slave-to-master
traffic. ``XCP_ON_CAN_BROADCAST_IDENTIFIER`` optionally enables broadcast
handling. Use ``XCP_ON_CAN_EXT_IDENTIFIER`` to mark an extended identifier,
and configure the adapter's timing and interface parameters where applicable.
``XCP_ON_CAN_MAX_DLC_REQUIRED`` controls whether received frames must use the
configured maximum DLC.

Ethernet
^^^^^^^^

``XCP_ON_ETHERNET_PORT`` selects the listening port. The protocol is selected
with ``XCP_ON_ETHERNET_PROTOCOL`` as UDP or TCP; UDP is the default in
``xcp.h``. PC command-line ``-p`` overrides the configured port.
The Arduino adapter selects ``XCP_ON_ETHERNET_DRIVER_WIFI`` or
``XCP_ON_ETHERNET_DRIVER_ETHERNET`` with ``XCP_ON_ETHERNET_DRIVER``;
the default is Wi-Fi. The older ``XCP_ON_ETHERNET_ARDUINO_DRIVER`` name
remains supported. Wi-Fi uses ``XCP_ON_ETHERNET_WIFI_SSID`` and
``XCP_ON_ETHERNET_WIFI_PASSWORD``. Ethernet discovery is controlled
by ``XCP_ENABLE_ETH_DISCOVERY`` and the related discovery MAC/status macros.
For a static Wi-Fi address, also define
``XCP_ON_ETHERNET_WIFI_GATEWAY_OCTETS`` and
``XCP_ON_ETHERNET_WIFI_NETMASK_OCTETS`` alongside
``XCP_ON_ETHERNET_IP_OCTETS`` (or ``XCP_ON_ETHERNET_IP``). Otherwise the
Arduino Wi-Fi adapter uses DHCP and reports the incomplete static settings.

SXI and Bluetooth
^^^^^^^^^^^^^^^^^

SXI requires ``XCP_ON_SXI_HEADER_FORMAT``,
``XCP_ON_SXI_BITRATE``, ``XCP_ON_SXI_CONFIG``, and
``XCP_ON_SXI_TAIL_CHECKSUM``. Optional SXI framing adds the sync and escape
settings. ``XCP_ON_SXI_ESC_SYNC_CHAR`` and ``XCP_ON_SXI_ESC_ESC_CHAR``
default to ``0x01`` and ``0x00`` when not supplied in ``xcp_config.h``.
Bluetooth configuration selects an Arduino backend with
``XCP_ON_BTH_ARDUINO_DRIVER`` and may specify the device name, pairing PIN, or
BLE service and characteristic UUIDs.

DAQ sizing and mode
-------------------

``XCP_DAQ_CONFIG_TYPE`` selects no DAQ, static DAQ, or dynamic DAQ.
Predefined lists require application declarations such as the macros used in
``examples/pio/src/main.cpp``. Dynamic lists use one shared entity pool:
``XCP_DAQ_MAX_DYNAMIC_ENTITIES`` covers DAQ lists, ODTs, and ODT entries
together, not independently.

``XCP_DAQ_DTO_BUFFER_SIZE`` and ``XCP_DAQ_QUEUE_SIZE`` determine DTO storage.
Timestamp DTO behavior is controlled by ``XCP_DAQ_ENABLE_TIMESTAMPING``,
``XCP_DAQ_TIMESTAMP_UNIT``, and ``XCP_DAQ_TIMESTAMP_SIZE``.
``XCP_DAQ_ENABLE_WRITE_THROUGH`` controls whether internal DTO buffering is
used. Packed DAQ support is optional through ``XCP_DAQ_ENABLE_PACKED_MODE``;
the header validates its required settings when enabled.

Set ``XCP_DAQ_MAX_EVENT_CHANNEL`` high enough for every declared event. Each
event must be triggered by the application. The current implementation
supports one DAQ list per event; leave
``XCP_DAQ_ENABLE_MULTIPLE_DAQ_LISTS_PER_EVENT`` disabled.

Application hooks and locking
-----------------------------

``XCP_ENABLE_ADDRESS_MAPPER``, ``XCP_ENABLE_CHECK_MEMORY_ACCESS``, and
``XCP_ENABLE_GET_ID_HOOK`` enable application-owned behavior described in
:doc:`hook_functions`. The target also supplies the critical-section macros
used by the core and adapters, for example ``XCP_ENTER_CRITICAL()`` and
``XCP_DAQ_ENTER_CRITICAL()``. Map these macros to synchronization appropriate
for the target's foreground, interrupt, and transport execution model.

Ethernet and Bluetooth builds require both the address mapper and memory-access
check to be enabled, and require resource protection for each enabled CAL, DAQ,
and PGM command group. These compile-time requirements do not make permissive
hooks safe: the application must reject unmapped addresses and any access whose
entire range is not allowed. The ESP32 example disables upload, download, and
programming commands by default; enable them only after defining and reviewing
an appropriate access policy.

Time correlation and event APIs
-------------------------------

``XCP_ENABLE_TIME_CORRELATION`` includes the optional time-correlation module
and its configuration. Event and service-request packet APIs are separately
gated by ``XCP_ENABLE_EVENT_PACKET_API`` and
``XCP_ENABLE_SERVICE_REQUEST_API``. Enable them only when the application
uses their public functions.
