# Modified by FluffNet LLC, 2026-10-29.
set(PLASMALOGIN_SYSTEM_CONFIG_FILE  "${CMAKE_INSTALL_PREFIX}/lib/FLLM/defaults.conf"      CACHE PATH  "Path of the system plasma-login config file")
set(PLASMALOGIN_SYSTEM_CONFIG_DIR   "${CMAKE_INSTALL_PREFIX}/lib/FLLM/FLLM.conf.d" CACHE PATH  "Path of the system plasma-login config directory")
set(PLASMALOGIN_CONFIG_FILE         "${CONFIG_FILE}"          CACHE PATH  "Path of the plasma-login config file")
set(PLASMALOGIN_CONFIG_DIR          "${CONFIG_DIR}"        CACHE PATH  "Path of the plasma-login config directory")

configure_file(config.h.in config.h IMMEDIATE @ONLY)

# Covered by greeter/Messages.sh as we only have one string in here
add_definitions(-DTRANSLATION_DOMAIN="plasma_login")

add_library(settings STATIC
    config.h
    plasmaloginsettings.cpp
    plasmaloginsettingsdefaults.cpp
    wallpaperintegration.cpp
    wallpapersettings.cpp
    models/sessionmodel.cpp models/sessionmodel.h
    models/usermodel.cpp models/usermodel.h
)
set_property(TARGET settings PROPERTY POSITION_INDEPENDENT_CODE ON)
target_include_directories(settings PRIVATE "${CMAKE_SOURCE_DIR}/src/common")

kconfig_add_kcfg_files(settings GENERATE_MOC plasmaloginsettingsbase.kcfgc)
target_link_libraries(settings
    fllm-core
    Qt6::Quick
    KF6::ConfigQml
    KF6::I18n
    KF6::Package
)

if(BUILD_TESTING)
    add_subdirectory(${CMAKE_SOURCE_DIR}/tests/settings-models ${CMAKE_CURRENT_BINARY_DIR}/model-tests)
endif()
if(BUILD_TESTING)
    add_subdirectory(${CMAKE_SOURCE_DIR}/tests/settings-sources ${CMAKE_CURRENT_BINARY_DIR}/source-tests)
endif()
