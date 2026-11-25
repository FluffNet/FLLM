# SPDX-License-Identifier: GPL-2.0-or-later
add_executable(keyboard-settings-test probe.cpp ../../kcm/plasmakeyboardkcm.cpp)
kconfig_add_kcfg_files(keyboard-settings-test GENERATE_MOC ../../src/plasmakeyboardsettings.kcfgc)
target_include_directories(keyboard-settings-test PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ../../kcm)
target_compile_definitions(keyboard-settings-test PRIVATE FLLM_KEYBOARD_SETTINGS_TEST QT_NO_KEYWORDS)
target_link_libraries(keyboard-settings-test PRIVATE Qt6::Test Qt6::Quick KF6::CoreAddons KF6::I18n KF6::KCMUtilsQuick KF6::ConfigCore KF6::ConfigGui fllm-core)
add_test(NAME keyboard-settings COMMAND keyboard-settings-test)
set_tests_properties(keyboard-settings PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
