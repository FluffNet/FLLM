add_definitions(-DTRANSLATION_DOMAIN=\"kscreenlocker\")

add_library(fllm_locker_settings STATIC
    kscreensaversettings.cpp
    shell_integration.cpp
    wallpaper_integration.cpp
    appearancesettings.cpp
)
set_property(TARGET fllm_locker_settings PROPERTY POSITION_INDEPENDENT_CODE ON)

kconfig_add_kcfg_files(fllm_locker_settings GENERATE_MOC kscreensaversettingsbase.kcfgc)
target_link_libraries(fllm_locker_settings
    Qt6::Quick
    KF6::ConfigQml
    KF6::GlobalAccel
    KF6::I18n
    KF6::Package
    KF6::XmlGui
)

install(FILES kscreenlockersettings.kcfg DESTINATION ${KDE_INSTALL_KCFGDIR})
