# Modified by FluffNet LLC, 2026-10-29.
# SPDX-FileCopyrightText: 2026 Aleix Pol <aleixpol@kde.org>
# SPDX-License-Identifier: BSD-2-Clause

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Test WaylandCompositor)
include(ECMAddTests)

file(GENERATE
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/mockinputmethodcompositor_config.h
    CONTENT "#pragma once\n#define PLASMA_KEYBOARD_BINARY_PATH \"$<TARGET_FILE:plasma-keyboard>\"\n#define INPUT_LIFETIME_CLIENT_PATH \"$<TARGET_FILE:input-lifetime-client>\"\n"
)

ecm_add_test(mockinputmethodcompositor.cpp LINK_LIBRARIES
    KF6::ConfigCore
    PkgConfig::XKBCommon
    Qt::Core
    Qt::Gui
    Qt::GuiPrivate
    Qt::Test
    Qt::WaylandCompositor
    Wayland::Server
)

qt6_generate_wayland_protocol_server_sources(mockinputmethodcompositor
    FILES
        ${WaylandProtocols_DATADIR}/unstable/input-method/input-method-unstable-v1.xml
        ${Wayland_DATADIR}/wayland.xml
)

add_executable(diacritics-data-test diacriticsdata.cpp ../src/overlay/diacriticsdataloader.cpp)
target_include_directories(diacritics-data-test PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/../src)
target_compile_definitions(diacritics-data-test PRIVATE DIACRITICS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../src/overlay/diacritics")
target_link_libraries(diacritics-data-test PRIVATE Qt6::Test fllm-core)
add_test(NAME diacritics-data COMMAND diacritics-data-test)
add_executable(text-trigger-test texttriggers.cpp ../src/overlay/prefixquerytrigger.cpp ../src/overlay/textexpansiontrigger.cpp ../src/overlay/overlaytrigger.cpp)
target_link_libraries(text-trigger-test PRIVATE Qt6::Test Qt6::Gui KF6::I18n fllm-core)
add_test(NAME text-trigger-policy COMMAND text-trigger-test)

add_executable(input-policy-test inputpolicy.cpp)
target_link_libraries(input-policy-test PRIVATE Qt6::Test Qt6::Gui fllm-core)
add_test(NAME input-policy COMMAND input-policy-test)

add_subdirectory(lifetime)
add_test(NAME keyboard-grab-lifetime COMMAND mockinputmethodcompositor testGrabLifetime testContextResourcesReleased)
set_tests_properties(keyboard-grab-lifetime PROPERTIES ENVIRONMENT "FLLM_TEST_INPUT_LIFETIME=grab")
add_test(NAME keyboard-callback-lifetime COMMAND mockinputmethodcompositor testGrabLifetime)
set_tests_properties(keyboard-callback-lifetime PROPERTIES ENVIRONMENT "FLLM_TEST_INPUT_LIFETIME=drop")

add_subdirectory(settings)
