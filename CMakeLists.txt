cmake_minimum_required(VERSION 3.14)
project(ljon VERSION 0.2.0 LANGUAGES CXX)

include(GNUInstallDirs)

# Header-only library interface target
add_library(ljon INTERFACE)
add_library(ljon::ljon ALIAS ljon)

target_include_directories(ljon INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/ljon>
)

target_compile_features(ljon INTERFACE cxx_std_17)

# Examples and tests default to ON only when LJON is the top-level project
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(LJON_IS_TOP_LEVEL ON)
else()
    set(LJON_IS_TOP_LEVEL OFF)
endif()

option(LJON_BUILD_EXAMPLES "Build LJON examples" OFF)
option(LJON_BUILD_TESTS "Build LJON tests" ${LJON_IS_TOP_LEVEL})

if(LJON_BUILD_EXAMPLES)
    add_executable(ljon_example ljon_example.cpp)
    target_link_libraries(ljon_example PRIVATE ljon)
endif()

if(LJON_BUILD_TESTS)
    enable_testing()
    add_executable(ljon_tests tests/ljon_tests.cpp)
    target_link_libraries(ljon_tests PRIVATE ljon)
    if(MSVC)
        target_compile_options(ljon_tests PRIVATE /W4 /utf-8)
    else()
        target_compile_options(ljon_tests PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
    endif()
    add_test(NAME ljon_tests
        COMMAND ljon_tests ${CMAKE_CURRENT_SOURCE_DIR}/example.ljon)
endif()

# Installation
install(FILES ljon_parser.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/ljon
)

install(FILES example.ljon README.md LICENSE ljon_v0.2_specification.md
    DESTINATION ${CMAKE_INSTALL_DOCDIR}
)

install(TARGETS ljon
    EXPORT ljonTargets
)

install(EXPORT ljonTargets
    FILE ljonTargets.cmake
    NAMESPACE ljon::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ljon
)

# Package configuration
include(CMakePackageConfigHelpers)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/ljonConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/ljonConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ljon
)

# 0.x: a minor version may change the format, so only the same minor matches
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/ljonConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMinorVersion
    ARCH_INDEPENDENT
)

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/ljonConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/ljonConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ljon
)
