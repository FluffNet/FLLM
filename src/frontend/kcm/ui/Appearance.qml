// Modified by FluffNet LLC, 2026-10-30.
/*
SPDX-FileCopyrightText: 2020 David Redondo <kde@david-redondo.de>
SPDX-FileCopyrightText: 2025 Oliver Beard <olib141@outlook.com>

SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts

import org.kde.kcmutils as KCM
import org.kde.kirigami as Kirigami

// TODO: Port to Kirigami.Form with kcm_wallpaper

Kirigami.Page {
    // The following two must be set for correct alignment with wallpaper config
    id: appearanceRoot
    property alias parentLayout: parentLayout
    // Plugins expect these two properties
    property var wallpaper: kcm.wallpaperIntegration
    property var configDialog: kcm

    title: i18nc("@title", "Appearance")

    padding: 6  // Layout_ChildMarginWidth from Breeze

    QQC2.ScrollView {
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth

        Flickable {
            id: appearanceScroll
            contentWidth: width
            contentHeight: appearanceContent.implicitHeight
            flickableDirection: Flickable.VerticalFlick
            boundsBehavior: Flickable.StopAtBounds

            // The desktop ScrollView already supplies Kirigami wheel handling.

            ColumnLayout {
                id: appearanceContent
                width: appearanceScroll.width
                spacing: Kirigami.Units.smallSpacing

                Kirigami.FormLayout {
                    id: parentLayout // Don't change needed for correct alignment with wallpaper config

                    QQC2.CheckBox {
                        Kirigami.FormData.label: i18n("Clock")
                        text: i18n("Show clock")

                        checked: kcm.settings.showClock
                        onToggled: kcm.settings.showClock = checked

                        KCM.SettingStateBinding {
                            configObject: kcm.settings
                            settingName: "ShowClock"
                        }
                    }

                    QQC2.ComboBox {
                        Kirigami.FormData.label: i18n("Time format:")
                        model: [
                            {
                                label: i18n("Follow user's time locale"),
                                value: "locale"
                            },
                            {
                                label: i18n("24-hour"),
                                value: "24h"
                            },
                            {
                                label: i18n("12-hour"),
                                value: "12h"
                            }
                        ]
                        textRole: "label"
                        valueRole: "value"
                        currentIndex: Math.max(0, model.findIndex(option => option.value === kcm.settings.clockFormat))
                        onActivated: kcm.settings.clockFormat = currentValue
                        KCM.SettingStateBinding {
                            configObject: kcm.settings
                            settingName: "ClockFormat"
                        }
                    }

                    QQC2.SpinBox {
                        Kirigami.FormData.label: i18n("Hide controls after (seconds):")
                        from: 5
                        to: 3600
                        editable: true
                        value: kcm.settings.controlsTimeout
                        onValueModified: kcm.settings.controlsTimeout = value
                        KCM.SettingStateBinding {
                            configObject: kcm.settings
                            settingName: "ControlsTimeout"
                        }
                    }

                    QQC2.SpinBox {
                        Kirigami.FormData.label: i18n("Turn off displays after controls hide (seconds, 0 to disable):")
                        from: 0
                        to: 3600
                        editable: true
                        value: kcm.settings.screenOffTimeout
                        onValueModified: kcm.settings.screenOffTimeout = value
                        KCM.SettingStateBinding {
                            configObject: kcm.settings
                            settingName: "ScreenOffTimeout"
                        }
                    }

                    Item {
                        Kirigami.FormData.isSection: true
                    }

                    QQC2.ComboBox {
                        Kirigami.FormData.label: i18n("Wallpaper type:")
                        model: kcm.availableWallpaperPlugins()
                        textRole: "name"
                        valueRole: "id"
                        currentIndex: model.findIndex(wallpaper => wallpaper["id"] === kcm.settings.wallpaperPluginId)
                        displayText: model[currentIndex]["name"]

                        onActivated: {
                            kcm.settings.wallpaperPluginId = model[index]["id"];
                        }

                        KCM.SettingStateBinding {
                            configObject: kcm.settings
                            settingName: "WallpaperPluginId"
                        }
                    }
                }

                WallpaperConfig {
                    // Keep the plugin's gallery usable when the form grows in narrow
                    // windows or with long translations. The outer page can scroll.
                    Layout.minimumHeight: implicitHeight
                    sourceFile: kcm.wallpaperConfigFile
                    onConfigurationChanged: kcm.updateState()
                    onConfigurationForceChanged: kcm.forceUpdateState()
                    // Cancel out page margins so it touches the edges
                    Layout.margins: -appearanceRoot.padding
                }
            }
        }
    }
}
