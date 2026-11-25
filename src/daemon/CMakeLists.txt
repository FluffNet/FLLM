# Modified by FluffNet LLC, 2026-10-30.
include_directories(
    "${CMAKE_SOURCE_DIR}/src/auth"
)

configure_file(config.h.in config.h IMMEDIATE @ONLY)
set(DAEMON_SOURCES
    ${CMAKE_SOURCE_DIR}/src/auth/Auth.cpp
    ${CMAKE_SOURCE_DIR}/src/auth/AuthPrompt.cpp
    ${CMAKE_SOURCE_DIR}/src/auth/AuthRequest.cpp

    UserLockout.cpp
    UserKeyboardConfig.cpp
    DaemonApp.cpp
    Display.cpp
    DisplayManager.cpp
    LogindDBusTypes.cpp
    Greeter.cpp
    ReuseInventory.cpp
    Seat.cpp
    LogindSeat.cpp
    LogindSeat.h
    SeatManager.cpp
    SocketServer.cpp
)

## KConfig is handled via the common object library

qt_add_dbus_adaptor(DAEMON_SOURCES "${CMAKE_SOURCE_DIR}/data/interfaces/org.freedesktop.DisplayManager.xml"          "DisplayManager.h" PLASMALOGIN::DisplayManager)
qt_add_dbus_adaptor(DAEMON_SOURCES "${CMAKE_SOURCE_DIR}/data/interfaces/org.freedesktop.DisplayManager.Seat.xml"     "DisplayManager.h" PLASMALOGIN::DisplayManagerSeat)
qt_add_dbus_adaptor(DAEMON_SOURCES "${CMAKE_SOURCE_DIR}/data/interfaces/org.freedesktop.DisplayManager.Session.xml"  "DisplayManager.h" PLASMALOGIN::DisplayManagerSession)

set_source_files_properties("${CMAKE_SOURCE_DIR}/data/interfaces/org.freedesktop.login1.Manager.xml" PROPERTIES
   INCLUDE "LogindDBusTypes.h"
)
set_source_files_properties("${CMAKE_SOURCE_DIR}/data/interfaces/org.freedesktop.login1.Seat.xml" PROPERTIES
   INCLUDE "LogindDBusTypes.h"
)

set_source_files_properties("${CMAKE_SOURCE_DIR}/data/interfaces/org.freedesktop.login1.Session.xml" PROPERTIES
   INCLUDE "LogindDBusTypes.h"
)

qt_add_dbus_interface(DAEMON_SOURCES "${CMAKE_SOURCE_DIR}/data/interfaces/org.freedesktop.login1.Manager.xml"  "Login1Manager")
qt_add_dbus_interface(DAEMON_SOURCES "${CMAKE_SOURCE_DIR}/data/interfaces/org.freedesktop.login1.Seat.xml"  "Login1Seat")
qt_add_dbus_interface(DAEMON_SOURCES "${CMAKE_SOURCE_DIR}/data/interfaces/org.freedesktop.login1.Session.xml"  "Login1Session")

add_executable(fllm ${DAEMON_SOURCES} $<TARGET_OBJECTS:plasmalogin-common>)
target_link_libraries(fllm
                      plasmalogin-common
                      Qt6::DBus
                      Qt6::Network
                      Qt6::Qml
                      ${PAM_LIBRARIES}
                      KF6::CoreAddons
                      KF6::ConfigCore
                      KF6::ConfigGui
                      PkgConfig::LIBSYSTEMD)

install(TARGETS fllm DESTINATION "${CMAKE_INSTALL_BINDIR}")

if(BUILD_TESTING)
    add_subdirectory(${CMAKE_SOURCE_DIR}/tests/seat-watcher ${CMAKE_CURRENT_BINARY_DIR}/seat-tests)
    add_subdirectory(${CMAKE_SOURCE_DIR}/tests/display-lifetime ${CMAKE_CURRENT_BINARY_DIR}/display-tests)
    add_subdirectory(${CMAKE_SOURCE_DIR}/tests/display-inventory ${CMAKE_CURRENT_BINARY_DIR}/inventory-tests)
endif()
# Keep systemd's login observation in the daemon only, not the keyboard/UI core.
set(active_desktop_library "${CMAKE_CURRENT_BINARY_DIR}/libfllm_active_desktop.a")
add_custom_command(OUTPUT "${active_desktop_library}"
    COMMAND "${FLLM_CORE_RUSTC}" --edition=2021 --crate-type=staticlib -D warnings -C opt-level=2 -C panic=abort -C relocation-model=pic
        "${CMAKE_CURRENT_SOURCE_DIR}/active_desktop.rs" -o "${active_desktop_library}"
    DEPENDS active_desktop.rs VERBATIM)
add_custom_target(fllm-active-desktop-build DEPENDS "${active_desktop_library}")
add_library(fllm-active-desktop STATIC IMPORTED GLOBAL)
set_target_properties(fllm-active-desktop PROPERTIES IMPORTED_LOCATION "${active_desktop_library}")
add_dependencies(fllm-active-desktop fllm-active-desktop-build)
target_link_libraries(fllm fllm-active-desktop PkgConfig::LIBSYSTEMD)
if(BUILD_TESTING)
    set(active_desktop_tests "${CMAKE_CURRENT_BINARY_DIR}/active-desktop-tests")
    add_custom_command(OUTPUT "${active_desktop_tests}"
        COMMAND "${FLLM_CORE_RUSTC}" --edition=2021 --test -D warnings "${CMAKE_CURRENT_SOURCE_DIR}/active_desktop.rs" -L "${CMAKE_BINARY_DIR}/src/rust" -l static=fllm_core -l xkbcommon -l z -o "${active_desktop_tests}"
        DEPENDS active_desktop.rs VERBATIM)
    add_custom_target(fllm-active-desktop-tests ALL DEPENDS "${active_desktop_tests}")
    add_dependencies(fllm-active-desktop-tests fllm-core-build)
    add_test(NAME active-desktop-observation COMMAND "${active_desktop_tests}")
endif()
