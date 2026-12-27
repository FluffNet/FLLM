# SPDX-License-Identifier: GPL-2.0-or-later
set(shell_dir "${KDE_INSTALL_DATADIR}/plasma/shells/org.flufflinux.fllm")
set(lock_dir "${shell_dir}/contents/lockscreen")
set(greeter "../greeter/qml")

install(FILES metadata.json DESTINATION "${shell_dir}")
install(FILES LockScreen.qml LockAttempt.qml qmldir config.xml
    "${greeter}/GreeterForeground.qml"
    "${greeter}/LoginScreen.qml"
    "${greeter}/SessionActions.qml"
    "${greeter}/LockoutMessage.qml"
    "${greeter}/PasswordRow.qml"
    "${greeter}/ProfileDelegate.qml"
    "${greeter}/UserClock.qml"
    "${greeter}/KeyboardIndicator.qml"
    DESTINATION "${lock_dir}")
install(FILES "${greeter}/faces/.face.icon" DESTINATION "${lock_dir}" RENAME avatar.svg)

install(FILES 50-fllm.conf DESTINATION "${KDE_INSTALL_SYSTEMDUSERUNITDIR}/plasma-kwin_wayland.service.d")

ecm_add_qml_module(fllmlocker URI org.flufflinux.fllm.locker GENERATE_PLUGIN_SOURCE)
find_package(Qt6 REQUIRED COMPONENTS Concurrent)
find_package(Qt6WaylandClientPrivate ${QT_MIN_VERSION} REQUIRED NO_MODULE)
target_sources(fllmlocker PRIVATE LockSession.h ../../daemon/UserLockout.cpp
    ../greeter/SessionInfo.h ../greeter/WindowInput.cpp ../greeter/WindowInput.h)
target_include_directories(fllmlocker PRIVATE ../greeter)
target_link_libraries(fllmlocker PRIVATE Qt6::Qml Qt6::Quick Qt6::DBus Qt6::WaylandClientPrivate
    Qt6::Concurrent KF6::CoreAddons PW::KWorkspace fllm-connection-status PkgConfig::LIBSYSTEMD settings)
# Keep the daemon's unused Rust entry points out of the QML plugin.
target_link_options(fllmlocker PRIVATE "LINKER:--exclude-libs,libfllm_connection_status.a" "LINKER:--gc-sections")
ecm_finalize_qml_module(fllmlocker)
