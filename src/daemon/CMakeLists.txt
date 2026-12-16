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
    Fingerprint.cpp
    DisplayManager.cpp
    LogindDBusTypes.cpp
    Greeter.cpp
    ReuseInventory.cpp
    Seat.cpp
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

find_program(FLLM_CONNECTION_RUSTC rustc REQUIRED)
set(connection_status_library "${CMAKE_CURRENT_BINARY_DIR}/libfllm_connection_status.a")
add_custom_command(OUTPUT "${connection_status_library}"
    COMMAND "${FLLM_CONNECTION_RUSTC}" --edition=2021 --crate-type=staticlib
        -C opt-level=2 -C panic=abort -C relocation-model=pic
        "${CMAKE_SOURCE_DIR}/src/common/connection_status.rs" -o "${connection_status_library}"
    DEPENDS "${CMAKE_SOURCE_DIR}/src/common/connection_status.rs"
        "${CMAKE_CURRENT_SOURCE_DIR}/fingerprint.rs"
        "${CMAKE_SOURCE_DIR}/data/pam/arch/plasmalogin"
        "${CMAKE_SOURCE_DIR}/data/pam/arch/plasmalogin-fingerprint" VERBATIM)
add_custom_target(fllm-connection-status-build DEPENDS "${connection_status_library}")

add_executable(fllm ${DAEMON_SOURCES} $<TARGET_OBJECTS:plasmalogin-common>)
add_dependencies(fllm fllm-connection-status-build)
target_link_libraries(fllm
                      plasmalogin-common
                      Qt6::DBus
                      Qt6::Network
                      Qt6::Qml
                      ${PAM_LIBRARIES}
                      KF6::CoreAddons
                      KF6::ConfigCore
                      KF6::ConfigGui
                      "${connection_status_library}"
                      PkgConfig::LIBSYSTEMD)

install(TARGETS fllm DESTINATION "${CMAKE_INSTALL_BINDIR}")
