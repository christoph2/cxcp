#include <pybind11/functional.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <sstream>
#include <string>
#include <tuple>
#include <variant>
#include <vector>

extern "C" {
#include "xcp.h"

    char*    cxcp_test_data_start();
    char*    cxcp_test_data_end();
    uint16_t XcpTl_GetLastSend(uint8_t* buf, uint16_t max_len);
    void     XcpTl_ResetLastSend(void);
#if XCP_ENABLE_RESUME_MODE == XCP_ON
    void     MockPersistence_Reset(void);
    uint32_t MockPersistence_GetRecordLen(void);
#endif
}

namespace py = pybind11;

struct Mta {
    Xcp_PointerSizeType address;
    uint8_t             ext;

    std::string to_string() const {
        std::ostringstream ss;
        ss << "MTA(addr=" << std::hex << address << ", ext=" << (int)ext << ")";
        return ss.str();
    }
};

struct OdtEntry {
    Mta           mta;
    std::uint32_t length;

    std::string to_string() const {
        std::ostringstream ss;
        ss << "ODTEntry(mta=" << mta.to_string() << ", length=" << length << ")";
        return ss.str();
    }
};

struct Odt {
    std::uint16_t num_odt_entries;
    std::uint16_t first_odt_entry;

    std::string to_string() const {
        std::ostringstream ss;
        ss << "ODT(num_odt_entries=" << num_odt_entries << ", first_odt_entry=" << first_odt_entry << ")";
        return ss.str();
    }
};

struct DaqList {
    std::uint16_t num_odts;
    std::uint16_t first_odt;
    std::uint8_t  mode;
    std::uint8_t  prescaler;
    uint8_t       counter;

    std::string to_string() const {
        std::ostringstream ss;
        ss << "DaqList(num_odts=" << num_odts << ", first_odt=" << first_odt << ", mode=" << (int)mode
           << ", prescaler=" << (int)prescaler << ", counter=" << (int)counter << ")";
        return ss.str();
    }
};

using DaqEntity = std::variant<std::monostate, OdtEntry, Odt, DaqList>;

auto get_daq_counts() -> std::tuple<std::uint8_t, std::uint8_t, std::uint8_t> {
    std::uint8_t entityCount = 0;
    std::uint8_t listCount   = 0;
    std::uint8_t odtCount    = 0;
    XcpDaq_GetCounts(&entityCount, &listCount, &odtCount);

    return { entityCount, listCount, odtCount };
}

DaqEntity create_daq_entity(const XcpDaq_EntityType& entity) {
    DaqEntity result{};

    auto disc = static_cast<XcpDaq_EntityKindType>(entity.kind);
    switch (disc) {
        case XCP_ENTITY_DAQ_LIST:
            result = DaqList(entity.entity.daqList.numOdts, entity.entity.daqList.firstOdt, entity.entity.daqList.mode, 0, 0);
            break;
        case XCP_ENTITY_ODT:
            result = Odt(entity.entity.odt.numOdtEntries, entity.entity.odt.firstOdtEntry);
            break;
        case XCP_ENTITY_ODT_ENTRY:
            result = OdtEntry(Mta(entity.entity.odtEntry.mta.address, 0), entity.entity.odtEntry.length);
            break;
    }
    return result;
}

auto get_dynamic_daq_entity(std::uint16_t idx) -> DaqEntity {
    return create_daq_entity(*(XcpDaq_GetDynamicEntity(idx)));
}

auto get_dynamic_daq_entities() -> std::vector<DaqEntity> {
    std::vector<DaqEntity> entities;

    for (auto idx = 0; idx < XcpDaq_TotalDynamicEntityCount(); ++idx) {
        entities.push_back(get_dynamic_daq_entity(idx));
    }
    return entities;
}

auto daq_enqueue(const std::string& data) -> bool {
    return XcpDaq_QueueEnqueue(data.size(), reinterpret_cast<const uint8_t*>(data.data()));
}

auto daq_dequeue() -> std::tuple<bool, std::string> {
    bool          return_code;
    std::uint16_t length;
    // std::vector<uint8_t> data;
    uint8_t data[XCP_MAX_DTO];

    return_code = XcpDaq_QueueDequeue(&length, &data[0]);
    if (!return_code) {
        return std::make_tuple(return_code, std::string());
    }
    return std::make_tuple(return_code, std::move(std::string(reinterpret_cast<const char*>(data), length)));
}

void xcp_set_mta_ptr(std::size_t address, std::uint8_t ext) {
    Xcp_MtaType mta = { 0 };
    mta.ext         = ext;
    mta.address     = static_cast<Xcp_PointerSizeType>(address);
    Xcp_SetMta(mta);
}

auto calculate_checksum(py::bytes data, Xcp_ChecksumType initial, bool first) -> Xcp_ChecksumType {
    const std::string bytes = data;
    return Xcp_CalculateChecksum(
        reinterpret_cast<uint8_t const *>(bytes.data()), static_cast<uint32_t>(bytes.size()), initial, first
    );
}

auto capture_last_send() -> std::tuple<std::uint16_t, std::uint16_t, py::bytes> {
    std::array<uint8_t, 256> buffer{};
    const auto               captured_len   = XcpTl_GetLastSend(buffer.data(), static_cast<uint16_t>(buffer.size()));
    constexpr std::size_t    payload_offset = XCP_TRANSPORT_LAYER_BUFFER_OFFSET;

    if (captured_len < payload_offset) {
        return std::make_tuple(0, 0, py::bytes());
    }

    uint16_t payload_len = 0;
#if XCP_TRANSPORT_LAYER_LENGTH_SIZE == 1
    payload_len = buffer[0];
#elif XCP_TRANSPORT_LAYER_LENGTH_SIZE == 2
    payload_len = static_cast<uint16_t>(buffer[0] | static_cast<uint16_t>(buffer[1] << 8U));
#else
    payload_len = static_cast<uint16_t>(captured_len - payload_offset);
#endif

    uint16_t counter = 0;
#if XCP_TRANSPORT_LAYER_COUNTER_SIZE == 1
    counter = buffer[XCP_TRANSPORT_LAYER_LENGTH_SIZE];
#elif XCP_TRANSPORT_LAYER_COUNTER_SIZE == 2
    counter = static_cast<uint16_t>(
        buffer[XCP_TRANSPORT_LAYER_LENGTH_SIZE] | static_cast<uint16_t>(buffer[XCP_TRANSPORT_LAYER_LENGTH_SIZE + 1] << 8U)
    );
#endif

    const std::size_t available = (captured_len > payload_offset) ? (captured_len - payload_offset) : 0U;
    const std::size_t copy_len  = std::min<std::size_t>(payload_len, available);
    return std::make_tuple(
        payload_len, counter, py::bytes(reinterpret_cast<const char*>(buffer.data() + payload_offset), copy_len)
    );
}

auto dispatch_command(py::bytes request) -> std::tuple<std::uint16_t, std::uint16_t, py::bytes> {
    const std::string         request_bytes = request;
    std::vector<std::uint8_t> request_vec(request_bytes.begin(), request_bytes.end());
    Xcp_PduType               pdu{ static_cast<uint16_t>(request_vec.size()), request_vec.data() };

    XcpTl_ResetLastSend();
    Xcp_DispatchCommand(&pdu);

    return capture_last_send();
}

struct QueueInfo {
    std::uint16_t head;
    std::uint16_t tail;
    bool          overload;

    std::string to_string() const {
        std::stringstream ss;
        ss << "QueueInfo(head: " << head << ", tail: " << tail << ", overload: " << overload << ")" << std::endl;
        return ss.str();
    }
};

auto get_daq_queue_var() -> QueueInfo {
    XcpDaq_QueueType queue;
    XcpDaq_QueueGetVar(&queue);
    return QueueInfo(queue.head, queue.tail, queue.overload);
}

struct MemoryInfo {
    explicit MemoryInfo() {
        const auto start = reinterpret_cast<std::uintptr_t>(cxcp_test_data_start());
        const auto end   = reinterpret_cast<std::uintptr_t>(cxcp_test_data_end());
        size             = (end >= start) ? static_cast<std::uint32_t>(end - start) : 0U;
        std::fill_n(reinterpret_cast<uint8_t*>(start), size, UINT8(0));
    }

    MemoryInfo(const MemoryInfo&) = default;
    MemoryInfo(MemoryInfo&&)      = default;

    std::uint32_t get_size() const noexcept {
        return size;
    }

    std::size_t absolute_address(std::size_t offset) const noexcept {
        return reinterpret_cast<std::size_t>(cxcp_test_data_start()) + offset;
    }

    std::uint8_t as_uint8(std::size_t offset) const noexcept {
        return *(reinterpret_cast<const uint8_t*>(absolute_address(offset)));
    }

    float as_float(std::size_t offset) const noexcept {
        return *(reinterpret_cast<const float*>(absolute_address(offset)));
    }

    std::uint32_t size;
};

PYBIND11_MODULE(cxcp, m) {
    m.def("xcp_init", &Xcp_Init);
    m.def("xcp_tl_reset_last_send", &XcpTl_ResetLastSend);
    m.def("xcp_tl_get_last_payload", &capture_last_send);
#if XCP_ENABLE_RESUME_MODE == XCP_ON
    m.def("xcp_resume_set_transport_ready", &XcpResume_SetTransportReady);
    m.def("xcp_resume_get_session_config_id", &XcpResume_GetSessionConfigurationId);
    m.def("xcp_resume_is_transfer_active", &XcpResume_IsTransferActive);
    m.def("xcp_resume_is_resume_mode", &XcpResume_IsResumeMode);
    m.def("mock_persistence_reset", &MockPersistence_Reset);
    m.def("mock_persistence_get_record_len", &MockPersistence_GetRecordLen);
#endif
    m.def("xcpdaq_init", &XcpDaq_Init);
    m.def("xcpdaq_free", &XcpDaq_Free);
    m.def("xcpdaq_alloc", &XcpDaq_Alloc);
    m.def("xcpdaq_alloc_odt", &XcpDaq_AllocOdt);
    m.def("xcpdaq_set_pointer", &XcpDaq_SetPointer);
    m.def("xcpdaq_write_entry", &XcpDaq_WriteEntry);
    m.def("xcpdaq_alloc_odt_entry", &XcpDaq_AllocOdtEntry);
    m.def("xcpdaq_queue_init", &XcpDaq_QueueInit);
    m.def("xcpdaq_set_list_mode", &XcpDaq_SetListMode);
    m.def("xcpdaq_get_first_pid", &XcpDaq_GetFirstPid);
    m.def("xcpdaq_start_stop_single_list", &XcpDaq_StartStopSingleList);
    m.def("xcpdaq_start_stop_synch", &XcpDaq_StartStopSynch);
    m.def("xcpdaq_trigger_event", &XcpDaq_TriggerEvent);
    m.def("daq_enqueue", &daq_enqueue);
    m.def("daq_dequeue", &daq_dequeue);
    m.def("dispatch_command", &dispatch_command);
    m.def("xcp_set_mta", &xcp_set_mta_ptr, py::arg("address"), py::arg("ext") = 0);

    m.def("Xcp_GetConnectionState", &Xcp_GetConnectionState);
    m.def("Xcp_CalculateChecksum", &calculate_checksum, py::arg("data"), py::arg("initial") = 0, py::arg("first") = true);
    m.def("XcpDaq_GetDynamicEntity", &XcpDaq_GetDynamicEntity);
    m.def("get_daq_counts", &get_daq_counts);
    m.def("xcpdaq_total_dynamic_entity_count", &XcpDaq_TotalDynamicEntityCount);
    m.def("XcpDaq_GetDynamicDaqEntityCount", &XcpDaq_GetDynamicDaqEntityCount);
    m.def("get_dynamic_daq_entities", &get_dynamic_daq_entities);
    m.def("get_dynamic_daq_entity", &get_dynamic_daq_entity);
    m.def("get_daq_queue_var", &get_daq_queue_var);

    py::class_<MemoryInfo>(m, "MemoryInfo")
        .def(py::init<>())
        .def_property_readonly("size", &MemoryInfo::get_size)
        .def("absolute_address", &MemoryInfo::absolute_address)
        .def("as_uint8", &MemoryInfo::as_uint8)
        .def("as_float", &MemoryInfo::as_float);

    py::class_<Mta>(m, "Mta")
        // .def(py::init<int>())
        .def_readonly("address", &Mta::address)
        .def_readonly("ext", &Mta::ext)
        .def("__repr__", &Mta::to_string);

    py::class_<OdtEntry>(m, "OdtEntry")
        .def_readonly("mta", &OdtEntry::mta)
        .def_readonly("length", &OdtEntry::length)
        .def("__repr__", &OdtEntry::to_string);

    py::class_<Odt>(m, "Odt")
        .def_readonly("num_odt_entries", &Odt::num_odt_entries)
        .def_readonly("first_odt_entry", &Odt::first_odt_entry)
        .def("__repr__", &Odt::to_string);

    py::class_<DaqList>(m, "DaqList")
        .def_readonly("num_odts", &DaqList::num_odts)
        .def_readonly("num_odts", &DaqList::num_odts)
        .def_readonly("prescaler", &DaqList::prescaler)
        .def_readonly("counter", &DaqList::counter)
        .def("__repr__", &DaqList::to_string);

    py::class_<tagXcpDaq_ListConfigurationType>(m, "XcpDaq_ListConfigurationType")
        .def_readonly("numOdts", &tagXcpDaq_ListConfigurationType::numOdts)
        .def_readonly("firstOdt", &tagXcpDaq_ListConfigurationType::firstOdt);

    py::class_<tagXcpDaq_ListStateType>(m, "XcpDaq_ListStateType").def_readonly("mode", &tagXcpDaq_ListStateType::mode);

    py::class_<QueueInfo>(m, "QueueInfo")
        .def_readonly("head", &QueueInfo::head)
        .def_readonly("tail", &QueueInfo::tail)
        .def_readonly("overload", &QueueInfo::overload)
        .def("__repr__", &QueueInfo::to_string);

    pybind11::enum_<tagXcpDaq_DirectionType>(m, "XcpDaq_DirectionType")
        .value("XCP_DIRECTION_NONE", tagXcpDaq_DirectionType::XCP_DIRECTION_NONE)
        .value("XCP_DIRECTION_DAQ", tagXcpDaq_DirectionType::XCP_DIRECTION_DAQ)
        .value("XCP_DIRECTION_STIM", tagXcpDaq_DirectionType::XCP_DIRECTION_STIM)
        .value("XCP_DIRECTION_DAQ_STIM", tagXcpDaq_DirectionType::XCP_DIRECTION_DAQ_STIM)
        .export_values();

    pybind11::enum_<tagXcp_ConnectionStateType>(m, "Xcp_ConnectionStateType")
        .value("XCP_DISCONNECTED", tagXcp_ConnectionStateType::XCP_DISCONNECTED)
        .value("XCP_CONNECTED", tagXcp_ConnectionStateType::XCP_CONNECTED)
        .value("XCP_RESUME", tagXcp_ConnectionStateType::XCP_RESUME)
        .export_values();

    pybind11::enum_<tagXcpDaq_EntityKindType>(m, "XcpDaq_EntityKindType")
        .value("XCP_ENTITY_UNUSED", tagXcpDaq_EntityKindType::XCP_ENTITY_UNUSED)
        .value("XCP_ENTITY_DAQ_LIST", tagXcpDaq_EntityKindType::XCP_ENTITY_DAQ_LIST)
        .value("XCP_ENTITY_ODT", tagXcpDaq_EntityKindType::XCP_ENTITY_ODT)
        .value("XCP_ENTITY_ODT_ENTRY", tagXcpDaq_EntityKindType::XCP_ENTITY_ODT_ENTRY)
        .export_values();

    pybind11::enum_<tagXcp_ReturnType>(m, "Xcp_ReturnType")
        .value("ERR_CMD_SYNCH", tagXcp_ReturnType::ERR_CMD_SYNCH)
        .value("ERR_CMD_BUSY", tagXcp_ReturnType::ERR_CMD_BUSY)
        .value("ERR_DAQ_ACTIVE", tagXcp_ReturnType::ERR_DAQ_ACTIVE)
        .value("ERR_PGM_ACTIVE", tagXcp_ReturnType::ERR_PGM_ACTIVE)
        .value("ERR_CMD_UNKNOWN", tagXcp_ReturnType::ERR_CMD_UNKNOWN)
        .value("ERR_CMD_SYNTAX", tagXcp_ReturnType::ERR_CMD_SYNTAX)
        .value("ERR_OUT_OF_RANGE", tagXcp_ReturnType::ERR_OUT_OF_RANGE)
        .value("ERR_WRITE_PROTECTED", tagXcp_ReturnType::ERR_WRITE_PROTECTED)
        .value("ERR_ACCESS_DENIED", tagXcp_ReturnType::ERR_ACCESS_DENIED)
        .value("ERR_ACCESS_LOCKED", tagXcp_ReturnType::ERR_ACCESS_LOCKED)
        .value("ERR_PAGE_NOT_VALID", tagXcp_ReturnType::ERR_PAGE_NOT_VALID)
        .value("ERR_MODE_NOT_VALID", tagXcp_ReturnType::ERR_MODE_NOT_VALID)
        .value("ERR_SEGMENT_NOT_VALID", tagXcp_ReturnType::ERR_SEGMENT_NOT_VALID)
        .value("ERR_SEQUENCE", tagXcp_ReturnType::ERR_SEQUENCE)
        .value("ERR_DAQ_CONFIG", tagXcp_ReturnType::ERR_DAQ_CONFIG)
        .value("ERR_MEMORY_OVERFLOW", tagXcp_ReturnType::ERR_MEMORY_OVERFLOW)
        .value("ERR_GENERIC", tagXcp_ReturnType::ERR_GENERIC)
        .value("ERR_VERIFY", tagXcp_ReturnType::ERR_VERIFY)
        .value("ERR_RESOURCE_TEMPORARY_NOT_ACCESSIBLE", tagXcp_ReturnType::ERR_RESOURCE_TEMPORARY_NOT_ACCESSIBLE)
        .value("ERR_SUCCESS", tagXcp_ReturnType::ERR_SUCCESS)
        .export_values();
}
