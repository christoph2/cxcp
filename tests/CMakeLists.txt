cmake_minimum_required(VERSION 3.20...3.30)
project(cxcp_tests LANGUAGES C CXX)
include(CTest)

if (POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif ()
cmake_policy(SET CMP0094 NEW)

find_package(Python3 COMPONENTS Interpreter Development.Module REQUIRED)
find_package(pybind11 CONFIG REQUIRED)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(CXCP_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(CXCP_WARNINGS_AS_ERRORS "Treat C compiler warnings as errors" ON)

set(EXTENSION_INCS
    ${CMAKE_CURRENT_SOURCE_DIR}/test_config
    ${CMAKE_CURRENT_SOURCE_DIR}/../inc
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../flsemu
    ${CMAKE_CURRENT_SOURCE_DIR}/../tools
)

function(configure_test_target target)
    if (MSVC)
        target_compile_options(${target} PRIVATE
            $<$<COMPILE_LANGUAGE:C>:/W4>
            $<$<COMPILE_LANGUAGE:C>:/WX>
        )
    else ()
        target_compile_options(${target} PRIVATE
            $<$<COMPILE_LANGUAGE:C>:-Wall>
            $<$<COMPILE_LANGUAGE:C>:-Wextra>
            $<$<COMPILE_LANGUAGE:C>:-Wpedantic>
            $<$<COMPILE_LANGUAGE:C>:-Warray-bounds>
        )
        if (CXCP_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE
                $<$<COMPILE_LANGUAGE:C>:-Werror>
                $<$<COMPILE_LANGUAGE:C>:-Wno-error=unused-parameter>
                $<$<COMPILE_LANGUAGE:C>:-Wno-error=unused-variable>
                $<$<COMPILE_LANGUAGE:C>:-Wno-error=unused-but-set-variable>
                $<$<COMPILE_LANGUAGE:C>:-Wno-error=missing-field-initializers>
            )
        endif ()
        if (CXCP_ENABLE_SANITIZERS)
            target_compile_options(${target} PRIVATE
                $<$<COMPILE_LANGUAGE:C>:-fsanitize=address,undefined>
                $<$<COMPILE_LANGUAGE:C>:-fno-omit-frame-pointer>
            )
            target_link_options(${target} PRIVATE -fsanitize=address,undefined)
        endif ()
    endif ()

    if (MSVC AND CXCP_ENABLE_SANITIZERS)
        target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:C>:/fsanitize=address>)
    endif ()
endfunction()

pybind11_add_module(cxcp
    wrapper.cpp
    checksum_mocks.c
    ../src/xcp.c
    ../src/xcp_checksum.c
    ../src/xcp_daq.c
    ../src/xcp_state_machine.c
    ../src/xcp_resume.c
    ../src/xcp_util.c
    ../flsemu/common.c
    ../flsemu/flsemu_xcp.c
    fls_mocks.c
    xcp_mocks.c
)
target_include_directories(cxcp PRIVATE ${EXTENSION_INCS})
target_compile_definitions(cxcp PRIVATE XCP_BUILD_TYPE=XCP_DEBUG_BUILD XCP_BUILD_TESTS=1)
configure_test_target(cxcp)

if (BUILD_TESTING)
    foreach(variant IN ITEMS default legacy modern)
        add_executable(test_ethernet_config_${variant}
            test_ethernet_config.c ../src/hw/options.c)
        target_include_directories(test_ethernet_config_${variant} PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../inc)
        target_compile_definitions(test_ethernet_config_${variant} PRIVATE
            XCP_BUILD_TESTS=1 XCP_ON_ETHERNET_PORT=23456)
        if (variant STREQUAL "legacy")
            target_compile_definitions(test_ethernet_config_${variant} PRIVATE
                XCP_ON_ETHERNET_ARDUINO_DRIVER=XCP_ON_ETHERNET_DRIVER_ETHERNET
                EXPECT_ETHERNET_DRIVER=XCP_ON_ETHERNET_DRIVER_ETHERNET)
        elseif (variant STREQUAL "modern")
            target_compile_definitions(test_ethernet_config_${variant} PRIVATE
                XCP_ON_ETHERNET_DRIVER=XCP_ON_ETHERNET_DRIVER_ETHERNET
                EXPECT_ETHERNET_DRIVER=XCP_ON_ETHERNET_DRIVER_ETHERNET)
        else ()
            target_compile_definitions(test_ethernet_config_${variant} PRIVATE
                EXPECT_ETHERNET_DRIVER=XCP_ON_ETHERNET_DRIVER_WIFI)
        endif ()
        configure_test_target(test_ethernet_config_${variant})
        add_test(NAME ethernet_config_${variant} COMMAND test_ethernet_config_${variant})
    endforeach()

    foreach(variant IN ITEMS default configured)
        add_executable(test_sxi_escape_${variant} test_sxi_escape_config.c)
        target_include_directories(test_sxi_escape_${variant} PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/../inc
        )
        target_compile_definitions(test_sxi_escape_${variant} PRIVATE XCP_BUILD_TESTS=1)
        if (variant STREQUAL "configured")
            target_compile_definitions(test_sxi_escape_${variant} PRIVATE
                XCP_ON_SXI_ESC_SYNC_CHAR=0x22 XCP_ON_SXI_ESC_ESC_CHAR=0x33
                EXPECT_ESC_SYNC_CHAR=0x22 EXPECT_ESC_ESC_CHAR=0x33
            )
        else ()
            target_compile_definitions(test_sxi_escape_${variant} PRIVATE
                EXPECT_ESC_SYNC_CHAR=0x01 EXPECT_ESC_ESC_CHAR=0x00
            )
        endif ()
        configure_test_target(test_sxi_escape_${variant})
        add_test(NAME sxi_escape_${variant} COMMAND test_sxi_escape_${variant})
    endforeach()

    add_executable(test_byte_order
        test_byte_order.c
        checksum_mocks.c
        ../src/xcp.c
        ../src/xcp_checksum.c
        ../src/xcp_daq.c
        ../src/xcp_state_machine.c
        ../src/xcp_resume.c
        ../src/xcp_util.c
        ../flsemu/common.c
        ../flsemu/flsemu_xcp.c
        fls_mocks.c
        xcp_mocks.c
    )
    target_include_directories(test_byte_order PRIVATE ${EXTENSION_INCS})
    target_compile_definitions(test_byte_order PRIVATE XCP_BUILD_TYPE=XCP_DEBUG_BUILD XCP_BUILD_TESTS=1)
    configure_test_target(test_byte_order)
    if (MSVC)
        target_compile_options(test_byte_order PRIVATE /wd4100 /wd4189 /wd4244 /wd4702)
    endif ()
    add_test(NAME native_byte_order COMMAND test_byte_order)

    add_executable(test_seed
        test_seed.c
        checksum_mocks.c
        ../src/xcp.c
        ../src/xcp_checksum.c
        ../src/xcp_daq.c
        ../src/xcp_state_machine.c
        ../src/xcp_resume.c
        ../src/xcp_util.c
        ../flsemu/common.c
        ../flsemu/flsemu_xcp.c
        fls_mocks.c
        xcp_mocks.c
    )
    target_include_directories(test_seed PRIVATE ${EXTENSION_INCS})
    target_compile_definitions(test_seed PRIVATE XCP_BUILD_TYPE=XCP_DEBUG_BUILD XCP_BUILD_TESTS=1 XCP_TEST_SEED=1 XCP_MAX_CTO=8)
    configure_test_target(test_seed)
    if (MSVC)
        target_compile_options(test_seed PRIVATE /wd4100 /wd4189 /wd4244 /wd4702)
    endif ()
    add_test(NAME seed_segmentation COMMAND test_seed)

    add_executable(test_state_machine test_state_machine.c ../src/xcp_state_machine.c)
    target_include_directories(test_state_machine PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../inc
    )
    configure_test_target(test_state_machine)
    add_test(NAME state_machine_transitions COMMAND test_state_machine)

    add_executable(test_eth_discovery test_eth_discovery.c)
    target_include_directories(test_eth_discovery PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../inc
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/tl/eth
    )
    target_compile_definitions(test_eth_discovery PRIVATE XCP_BUILD_TESTS=1)
    configure_test_target(test_eth_discovery)
    add_test(NAME eth_discovery_validation COMMAND test_eth_discovery)

    foreach (header_format RANGE 1 6)
        set(target_name test_sxi_header_${header_format})
        add_executable(${target_name}
            test_sxi.c
            ../src/tl/sxi/xcp_tl.c
        )
        target_include_directories(${target_name} PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/../inc
        )
        target_compile_definitions(${target_name} PRIVATE
            XCP_SXI_TEST_HEADER_FORMAT=${header_format}
            XCP_TRANSPORT_LAYER=XCP_ON_SXI
            XCP_ON_SXI_HEADER_FORMAT=${header_format}
            XCP_ON_SXI_TAIL_CHECKSUM=0
            XCP_ON_SXI_ENABLE_FRAMING=XCP_OFF
            XCP_ON_SXI_SYNC_CHAR=0xAA
            XCP_ON_SXI_ESC_CHAR=0xAB
            XCP_ENABLE_EXTERN_C_GUARDS=XCP_OFF
            XCP_BUILD_TESTS=1
        )
        configure_test_target(${target_name})
        if (NOT MSVC)
            target_compile_options(${target_name} PRIVATE -Wno-error=unused-function)
        endif ()
        add_test(NAME sxi_zero_length_header_${header_format} COMMAND ${target_name})
    endforeach ()

    if (UNIX AND NOT APPLE)
        add_executable(test_linuxeth_lifecycle
            test_eth_lifecycle.c
            ../src/tl/eth/linuxeth.c
        )
        target_include_directories(test_linuxeth_lifecycle PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/../inc
        )
        target_compile_definitions(test_linuxeth_lifecycle PRIVATE XCP_BUILD_TESTS=1 _GNU_SOURCE)
        target_compile_options(test_linuxeth_lifecycle PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(test_linuxeth_lifecycle PRIVATE -Wl,--gc-sections)
        target_link_libraries(test_linuxeth_lifecycle PRIVATE pthread)
        configure_test_target(test_linuxeth_lifecycle)
        target_compile_options(test_linuxeth_lifecycle PRIVATE -Wno-error=unused-function)
        add_test(NAME linuxeth_multicast_thread_lifecycle COMMAND test_linuxeth_lifecycle)
        set_tests_properties(linuxeth_multicast_thread_lifecycle PROPERTIES TIMEOUT 10 SKIP_RETURN_CODE 77)
    endif ()
endif ()
