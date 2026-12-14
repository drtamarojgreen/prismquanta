cmake_minimum_required(VERSION 3.16)
project(PrismQuantaInstaller VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(PLATFORM_SOURCES
    src/platform/PlatformPathUtils.cpp
)

if(WIN32)
    list(APPEND PLATFORM_SOURCES src/platform/PlatformWindows.cpp)
else()
    list(APPEND PLATFORM_SOURCES src/platform/PlatformPosix.cpp)
endif()

set(INSTALLER_CORE_SOURCES
    ${PLATFORM_SOURCES}
    src/catalog/ProjectCatalog.cpp
    src/probe/SystemProbe.cpp
    src/builder/Manifest.cpp
    src/builder/BuildEngine.cpp
    src/tui/TerminalScreen.cpp
    src/tui/InstallerTui.cpp
)

add_library(prismquanta_installer_lib STATIC ${INSTALLER_CORE_SOURCES})
target_include_directories(prismquanta_installer_lib PUBLIC src)

if(MSVC)
    target_compile_options(prismquanta_installer_lib PRIVATE /W4 /utf-8)
else()
    target_compile_options(prismquanta_installer_lib PRIVATE -Wall -Wextra)
endif()

if(WIN32)
    target_link_libraries(prismquanta_installer_lib PUBLIC advapi32 user32)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(prismquanta_installer_lib PUBLIC Threads::Threads)
endif()

add_executable(prismquanta_installer src/main.cpp)
target_link_libraries(prismquanta_installer PRIVATE prismquanta_installer_lib)

if(MINGW)
    target_link_options(prismquanta_installer PRIVATE -static-libgcc -static-libstdc++)
endif()

enable_testing()

add_executable(installer_unit_tests
    tests/test_main.cpp
    tests/test_catalog.cpp
    tests/test_manifest.cpp
    tests/test_path_utils.cpp
    tests/test_build_plan.cpp
)
target_link_libraries(installer_unit_tests PRIVATE prismquanta_installer_lib)
add_test(NAME installer_unit_tests COMMAND installer_unit_tests)

add_executable(installer_sdd_tests
    tests/sdd/sdd_runner.cpp
    tests/sdd/fact_utils.cpp
    tests/sdd/cards/SelftestCards.cpp
    tests/sdd/cards/CatalogCards.cpp
    tests/sdd/cards/PlatformPlanCards.cpp
    tests/sdd/cards/ManifestAndResourceCards.cpp
    tests/sdd/cards/StructureCards.cpp
)
target_include_directories(installer_sdd_tests PRIVATE tests/sdd)
target_link_libraries(installer_sdd_tests PRIVATE prismquanta_installer_lib)

add_test(
    NAME installer_sdd_suites
    COMMAND installer_sdd_tests
        --repo ${CMAKE_CURRENT_SOURCE_DIR}/..
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/sdd/facts/catalog_and_sorrel.facts
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/sdd/facts/windows_installer.facts
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/sdd/facts/linux_installer.facts
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/sdd/facts/resources_and_manifest.facts
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/sdd/facts/installer_structure.facts
)

add_custom_target(clean-artifacts
    COMMAND ${CMAKE_COMMAND} -E rm -rf
        $<TARGET_FILE:prismquanta_installer>
        $<TARGET_FILE:installer_unit_tests>
        $<TARGET_FILE:installer_sdd_tests>
        $<TARGET_FILE:prismquanta_installer_lib>
        ${CMAKE_BINARY_DIR}/Testing
    COMMENT "Removing compiled installer binaries, libraries, and test logs"
)
