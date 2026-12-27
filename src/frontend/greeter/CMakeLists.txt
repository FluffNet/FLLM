# Modified by FluffNet LLC, 2026-10-30.
# Due to copy pasted code from QtGreet
remove_definitions(-DQT_NO_CAST_FROM_ASCII)
remove_definitions(-DQT_NO_CAST_FROM_BYTEARRAY=0)
remove_definitions(-DQT_USE_QSTRINGBUILDER)

set(LOGIN_GREETER_SRCS
    DisplayScaleBridge.h
    DisplayScaleBridge.cpp
    LockoutController.cpp
    KeyboardController.cpp
    main.cpp
    stateconfig.cpp
    backend/GreeterProxy.cpp
    mockbackend/MockGreeterProxy.cpp
    blurscreenbridge.cpp
    SessionInfo.h
    WindowInput.cpp
    greetereventfilter.cpp
)

add_definitions(-DTRANSLATION_DOMAIN="plasma_login")

ecm_qt_declare_logging_category(LOGIN_GREETER_SRCS HEADER debug.h
                                IDENTIFIER LOGOUT_GREETER
                                CATEGORY_NAME kde.login_greeter
                                DEFAULT_SEVERITY Debug
                                DESCRIPTION "login greeter debug"
                                EXPORT PLASMAWORKSPACE
                            )

add_executable(plasma-login-greeter ${LOGIN_GREETER_SRCS})

set_source_files_properties(qml/GreeterState.qml qml/GreeterForeground.qml
    PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

ecm_add_qml_module(plasma-login-greeter URI "org.kde.plasma.login" GENERATE_PLUGIN_SOURCE)
ecm_target_qml_sources(plasma-login-greeter
    SOURCES
    qml/GreeterForeground.qml
    qml/LoginScreen.qml
    qml/LockoutMessage.qml
    qml/UserClock.qml
    qml/FailurePresentation.qml
    qml/Main.qml
    qml/Login.qml
    qml/PasswordRow.qml
    qml/ProfileDelegate.qml
    qml/SessionButton.qml
    qml/KeyboardButton.qml
    qml/KeyboardIndicator.qml
    qml/SessionActions.qml
    qml/Footer.qml
    qml/GreeterState.qml

    RESOURCES
    qml/faces/.face.icon
)

kconfig_add_kcfg_files(plasma-login-greeter GENERATE_MOC stateconfig.kcfgc)

pkg_check_modules(XKBCOMMON REQUIRED IMPORTED_TARGET xkbcommon)

find_package(Qt6WaylandClientPrivate ${QT_MIN_VERSION} REQUIRED NO_MODULE)

target_link_libraries(plasma-login-greeter PRIVATE
    Qt6::WaylandClientPrivate
    PkgConfig::XKBCOMMON
    settings
    fllm-connection-status PkgConfig::LIBSYSTEMD
    fllm-memory
    Qt::Quick
    Qt::DBus
    KF6::I18n
    KF6::I18nQml
    Plasma::PlasmaQuick
    KF6::Package
    KF6::WindowSystem
    KF6::ConfigCore
    X11::X11
    LayerShellQt::Interface
    PW::KWorkspace
    KF6::Screen
    KF6::ScreenDpms
    plasmalogin-common
)

ecm_finalize_qml_module(plasma-login-greeter)

install(TARGETS plasma-login-greeter DESTINATION ${KDE_INSTALL_LIBEXECDIR})

ecm_install_configured_files(INPUT plasma-login.service.in DESTINATION ${KDE_INSTALL_SYSTEMDUSERUNITDIR})
ki18n_install(po)
