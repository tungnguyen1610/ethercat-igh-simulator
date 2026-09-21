cmake_minimum_required(VERSION 3.16)
project(ecsim C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(ecsim_core STATIC
    src/core/slave.c
    src/core/topology.c
    src/esc/registers.c
    src/esc/al.c
    src/esc/sii.c
    src/protocol/ethercat.c
)
target_include_directories(ecsim_core PUBLIC include)
target_compile_options(ecsim_core PRIVATE -Wall -Wextra -Wpedantic)

add_executable(ecsim src/main.c src/transport/tap.c)
target_link_libraries(ecsim PRIVATE ecsim_core)
target_compile_options(ecsim PRIVATE -Wall -Wextra -Wpedantic)

include(CTest)
if(BUILD_TESTING)
    add_executable(register_behavior tests/register_behavior.c)
    target_link_libraries(register_behavior PRIVATE ecsim_core)
    target_compile_options(register_behavior PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME register_behavior COMMAND register_behavior)
endif()
