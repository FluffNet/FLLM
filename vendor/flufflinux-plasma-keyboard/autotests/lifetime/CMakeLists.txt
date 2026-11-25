# SPDX-License-Identifier: GPL-2.0-or-later
add_executable(input-lifetime-client ../input-lifetime-client.cpp ../../src/inputmethod.cpp ../../src/inputmethod_p.h ../../src/inputplugin.cpp ../../src/inputplugin.h)
ecm_add_qtwayland_client_protocol(input-lifetime-client PROTOCOL ${WaylandProtocols_DATADIR}/unstable/input-method/input-method-unstable-v1.xml BASENAME input-method-unstable-v1)
ecm_add_qtwayland_client_protocol(input-lifetime-client PROTOCOL "${Wayland_DATADIR}/wayland.xml" BASENAME wayland)
ecm_qt_declare_logging_category(input-lifetime-client HEADER logging.h IDENTIFIER PlasmaKeyboard CATEGORY_NAME "org.kde.plasma.keyboard.test" DEFAULT_SEVERITY Warning)
target_include_directories(input-lifetime-client PRIVATE ../../src)
target_link_libraries(input-lifetime-client PRIVATE fllm-core KF6::CoreAddons Qt6::Gui Qt6::GuiPrivate Qt6::WaylandClient Qt6::WaylandClientPrivate Wayland::Client PkgConfig::XKBCommon)
