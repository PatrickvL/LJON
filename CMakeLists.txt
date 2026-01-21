cmake_minimum_required(VERSION 3.14)
project(ljon VERSION 1.0.0 LANGUAGES CXX)

# Header-only library interface target
add_library(ljon INTERFACE)
add_library(ljon::ljon ALIAS ljon)

target_include_directories(ljon INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<INSTALL_INTERFACE:include>
)

target_compile_features(ljon INTERFACE cxx_std_17)

# Optional: Build example
option(LJON_BUILD_EXAMPLES "Build LJON examples" OFF)

if(LJON_BUILD_EXAMPLES)
    add_executable(ljon_example ljon_example.cpp)
    target_link_libraries(ljon_example PRIVATE ljon)
    set_target_properties(ljon_example PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
    )
endif()

# Installation
include(GNUInstallDirs)

install(FILES ljon_parser.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/ljon
)

install(FILES example.ljon README.md LICENSE
    DESTINATION ${CMAKE_INSTALL_DOCDIR}
)

install(TARGETS ljon
    EXPORT ljonTargets
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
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

write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/ljonConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/ljonConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/ljonConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ljon
)
