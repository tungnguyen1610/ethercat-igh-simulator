cmake_minimum_required(VERSION 3.16)
project(ecsim C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(LibXml2 REQUIRED)
add_library(ecsim_core STATIC
    src/profile/drive_profile.c
    src/profile/object_dictionary.c
    src/protocol/coe.c
    src/esc/process_data.c
    src/esc/dc.c
    src/esc/mailbox.c
    src/core/slave.c
    src/core/topology_xml.c
    src/core/profile_xml.c
    src/core/topology.c
    src/esc/registers.c
    src/esc/al.c
    src/esc/watchdog.c
    src/esc/sii.c
    src/protocol/ethercat.c
)
target_link_libraries(ecsim_core PRIVATE LibXml2::LibXml2)
target_include_directories(ecsim_core PUBLIC include)
target_compile_options(ecsim_core PRIVATE -Wall -Wextra -Wpedantic)

add_executable(ecsim src/main.c src/transport/tap.c)
target_link_libraries(ecsim PRIVATE ecsim_core)
target_compile_options(ecsim PRIVATE -Wall -Wextra -Wpedantic)

include(CTest)
if(BUILD_TESTING)
    add_executable(topology_file tests/topology_file.c)
    target_link_libraries(topology_file PRIVATE ecsim_core)
    add_test(NAME topology_file COMMAND topology_file
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/topologies/daisy-chain.xml"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/topologies/star.xml"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/topologies/compact.xml")
    foreach(suite register_behavior mailbox_behavior pdo_dc_behavior watchdog_behavior)
        add_executable(${suite} tests/${suite}.c)
        target_link_libraries(${suite} PRIVATE ecsim_core)
        target_compile_options(${suite} PRIVATE -Wall -Wextra -Wpedantic)
        add_test(NAME ${suite} COMMAND ${suite})
    endforeach()
endif()

option(ECSIM_BUILD_IGH_OP_SMOKE "Build opt-in live IgH OP smoke application" OFF)
if(ECSIM_BUILD_IGH_OP_SMOKE)
    find_path(IGH_INCLUDE_DIR ecrt.h REQUIRED)
    find_library(IGH_LIBRARY ethercat REQUIRED)
    add_executable(igh_op_smoke examples/igh/drive_to_op.c)
    target_include_directories(igh_op_smoke PRIVATE "${IGH_INCLUDE_DIR}")
    target_link_libraries(igh_op_smoke PRIVATE ecsim_core "${IGH_LIBRARY}")
    target_compile_options(igh_op_smoke PRIVATE -Wall -Wextra -Wpedantic)
endif()
