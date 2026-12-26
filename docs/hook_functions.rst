Application hook functions
==========================

Hooks keep target-specific policy out of the protocol core. Implement a hook
only when its associated configuration option is enabled. The maintained
``examples/xcpsim/app_config.c`` contains complete, buildable examples of the
memory, seed/key, and GET_ID hooks.

Address mapping
---------------

Enable ``XCP_ENABLE_ADDRESS_MAPPER`` when XCP addresses must be translated
before the core accesses them. Implement:

.. code-block:: c

   Xcp_MemoryMappingResultType Xcp_HookFunction_AddressMapper(
       Xcp_MtaType *dst,
       Xcp_MtaType const *src
   );

``src`` is the requested memory-transfer address and ``dst`` receives the
mapped address. Return the mapping result expected by the XCP types in
``xcp.h``. A PC application typically tries the flash-emulation mapper first
and then delegates platform-specific executable-address mapping to
``XcpHw_MemoryMapper``.

Memory-access policy
--------------------

Enable ``XCP_ENABLE_CHECK_MEMORY_ACCESS`` to authorize each memory access:

.. code-block:: c

   bool Xcp_HookFunction_CheckMemoryAccess(
       Xcp_MtaType mta,
       uint32_t length,
       Xcp_MemoryAccessType access,
       bool programming
   );

Return true only for an allowed range and operation. A production hook should
check the complete range, prevent integer-overflow mistakes when calculating
its end, distinguish read and write requests, and apply programming policy
when ``programming`` is true. Do not copy the simulator's permissive example
into production firmware. ``examples/ECUSim`` uses the same permissive policy:
run it only on a trusted network, since clients can request memory access.

Seed and key
------------

Seed/key protection needs both ``XCP_ENABLE_GET_SEED`` and
``XCP_ENABLE_UNLOCK``. The seed provider uses:

.. code-block:: c

   bool Xcp_HookFunction_GetSeed(
       uint8_t resource,
       Xcp_1DArrayType *result
   );

Set ``result->data`` and ``result->length`` to a valid, non-empty seed buffer
for the requested resource, then return true when a seed is available. The
core copies the seed and sends it across as many GET_SEED responses as needed.
This reserves 255 bytes of state when resource protection is enabled.
Return false if a seed cannot be provided. The unlock
implementation receives the resource and supplied key:

.. code-block:: c

   bool Xcp_HookFunction_Unlock(
       uint8_t resource,
       Xcp_1DArrayType const *key
   );

Return true only after validating the complete key. The sample algorithm is
for demonstration and must be replaced with a security design appropriate for
the deployed product.

Custom GET_ID responses
-----------------------

Enable ``XCP_ENABLE_GET_ID_HOOK`` to provide user-defined GET_ID types:

.. code-block:: c

   bool Xcp_HookFunction_GetId(
       uint8_t id_type,
       uint8_t **result,
       uint32_t *result_length
   );

On success, set the byte buffer and its exact length and return true. Return
false for ID types that the hook does not own so the core can use its normal
handling. The returned storage must remain valid until the response has been
sent; static or application-owned storage is suitable, while a stack buffer
is not.

Replacing memory copy
---------------------

``XCP_REPLACE_STD_COPY_MEMORY`` is the extension point for targets that
cannot use the standard copy path. Consult the declarations and conditional
implementation in ``inc/xcp.h`` and ``src/xcp.c`` for the required target
contract before enabling it.

Persistent DAQ storage (RESUME mode)
------------------------------------

``XCP_ENABLE_RESUME_MODE`` requires the target to supply the non-volatile
storage for persistent DAQ configurations. There is no generic persistence
mechanism in the core: implement the three hooks below with the hardware
Flash/EEPROM driver, or with the flash-emulation library (``flsemu``) on
desktop platforms. The backend stores and returns opaque record blobs; the
core owns the record format (magic, version, flags, Session Configuration
ID, payload length, checksum) and validates it at startup.

.. code-block:: c

   bool Xcp_HookFunction_Persistence_HasConfiguration(
       uint16_t *sessionConfigurationId
   );

   uint32_t Xcp_HookFunction_Persistence_ReadConfiguration(
       uint8_t *buffer,
       uint32_t capacity
   );

   bool Xcp_HookFunction_Persistence_WriteConfiguration(
       uint8_t const *buffer,
       uint32_t length
   );

``HasConfiguration`` reports whether a valid stored record exists and
returns its Session Configuration ID; a tombstone record (written in
response to CLEAR_DAQ_REQ) counts as "no configuration".
``ReadConfiguration`` copies the stored record into ``buffer`` (at most
``capacity`` bytes) and returns its length, or 0 on failure.
``WriteConfiguration`` replaces the stored record as a whole and returns
true on success; backends do not need erase semantics.

Backends must not duplicate the record format constants. Use the core
helper ``XcpResume_InspectRecord`` to inspect a stored record (magic,
version, valid flag, RESUME flag, Session Configuration ID, and total
record length); it returns false for erased, corrupt, or tombstone
records:

.. code-block:: c

   bool XcpResume_InspectRecord(
       uint8_t const *record,
       uint32_t recordAreaSize,
       bool *resumeConfiguration,
       uint16_t *sessionConfigurationId,
       uint32_t *recordLength
   );

Do not persist the resource unlock state: the unlock state at power-up may
differ from the state at the time of the storage request, and stored DAQ
configurations and resource protection are separate concerns.

Stored addresses must remain valid across restarts. On systems with address
randomization, use stable application-defined XCP addresses and an address
mapper instead of storing process-local pointers.
