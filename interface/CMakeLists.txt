cmake_minimum_required(VERSION 3.15)
project(PrismQuantaInterface CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(pq_interface_lib STATIC
    Config.cpp
    pq_daemon_core.cpp
)
target_include_directories(pq_interface_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

if(MSVC)
    target_compile_options(pq_interface_lib PRIVATE /W4)
else()
    target_compile_options(pq_interface_lib PRIVATE -Wall -Wextra)
endif()

add_executable(prismquanta_interface prismquanta_interface.cpp)
target_link_libraries(prismquanta_interface PRIVATE pq_interface_lib)

add_executable(pq_daemon pq_daemon.cpp)
target_link_libraries(pq_daemon PRIVATE pq_interface_lib)

enable_testing()
add_executable(interface_unit_tests test_interface.cpp)
target_link_libraries(interface_unit_tests PRIVATE pq_interface_lib)
add_test(
    NAME interface_unit_tests
    COMMAND interface_unit_tests ${CMAKE_CURRENT_SOURCE_DIR}/..
)

add_custom_target(clean-artifacts
    COMMAND ${CMAKE_COMMAND} -E rm -rf
        $<TARGET_FILE:prismquanta_interface>
        $<TARGET_FILE:pq_daemon>
        $<TARGET_FILE:interface_unit_tests>
        $<TARGET_FILE:pq_interface_lib>
        ${CMAKE_BINARY_DIR}/Testing
    COMMENT "Removing compiled interface binaries, libraries, and test logs"
)
