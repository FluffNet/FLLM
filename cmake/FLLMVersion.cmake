# Modified by FluffNet LLC, 2026-10-30.
# Package metadata is the single source of truth for the FLLM release.
if(NOT CMAKE_SCRIPT_MODE_FILE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/../.PKGINFO")
endif()
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/../.PKGINFO" version_lines
    REGEX "^pkgver = ")
list(LENGTH version_lines version_count)
if(NOT version_count EQUAL 1)
    message(FATAL_ERROR ".PKGINFO must contain exactly one pkgver field.")
endif()
if(NOT version_lines MATCHES "^pkgver = ([0-9]+[.][0-9]+)-([1-9][0-9]*)$")
    message(FATAL_ERROR "FLLM pkgver must have the form YYYY.MM-release, for example 2026.11-7.")
endif()
# CMake project(VERSION) accepts only the numeric application portion.
set(PROJECT_VERSION "${CMAKE_MATCH_1}")
set(FLLM_PACKAGE_RELEASE "${CMAKE_MATCH_2}")
set(FLLM_VERSION "${PROJECT_VERSION}-${FLLM_PACKAGE_RELEASE}")
