// Modified by FluffNet LLC, 2026-10-30.
// SPDX-FileCopyrightText: 2014 David Edmundson <davidedmundson@kde.org>
// SPDX-FileCopyrightText: 2014 Aleix Pol Gonzalez <aleixpol@blue-systems.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: LGPL-2.0-or-later
import QtQuick
import org.kde.breeze.components as BreezeComponents
import org.kde.plasma.components as PlasmaComponents
import org.kde.kirigami as Kirigami

BreezeComponents.UserDelegate {
    id: avatar
    readonly property alias accountNameFont: accountNameLabel.font
    readonly property real statusOverflow: Math.max(0, statusLabel.y + statusLabel.implicitHeight - height)
    property int connectionState: 0
    readonly property string connectionStatus: {
        switch (connectionState) {
        case 1: return i18nd("plasma_login", "Signed in");
        case 2: return i18nd("plasma_login", "Connected remotely");
        default: return "";
        }
    }
    Accessible.description: connectionStatus
    readonly property bool defaultAvatar: avatarPath.toString() === "qrc:/qt/qml/org/kde/plasma/login/.face.icon"
    // Retain UserDelegate's account/accessibility contract for Breeze UserList,
    // but replace its visual children so its built-in ring is not rendered.
    Component.onCompleted: {
        for (const child of children) {
            if (child !== contents) child.visible = false;
        }
    }
    Item {
        id: contents
        anchors.fill: parent
        Item {
            id: faceSlot
            anchors.top: parent.top
            anchors.horizontalCenter: parent.horizontalCenter
            width: avatar.isCurrent ? avatar.faceSize : avatar.faceSize - Kirigami.Units.gridUnit
            height: width
            Behavior on width { NumberAnimation { duration: Kirigami.Units.longDuration } }
            Item {
                anchors.centerIn: parent
                width: parent.width * 1.1
                height: width
                Image {
                    id: photo
                    visible: false
                    source: avatar.defaultAvatar ? "" : avatar.avatarPath
                    onStatusChanged: circle.requestPaint()
                }
                // Canvas clipping also works with Qt Quick's software renderer.
                Canvas {
                    id: circle
                    anchors.fill: parent
                    antialiasing: true
                    property url imageSource: photo.source
                    onImageSourceChanged: {
                        if (imageSource.toString().length) loadImage(imageSource);
                        requestPaint();
                    }
                    onAvailableChanged: {
                        if (available && imageSource.toString().length) loadImage(imageSource);
                    }
                    onImageLoaded: requestPaint()
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                    onPaint: {
                        const context = getContext("2d");
                        context.reset();
                        if (photo.status !== Image.Ready || !isImageLoaded(imageSource)) return;
                        const side = Math.min(photo.implicitWidth, photo.implicitHeight);
                        if (side <= 0) return;
                        context.beginPath();
                        context.arc(width / 2, height / 2, width / 2, 0, Math.PI * 2);
                        context.clip();
                        context.drawImage(imageSource, (photo.implicitWidth - side) / 2,
                                          (photo.implicitHeight - side) / 2, side, side,
                                          0, 0, width, height);
                    }
                }
                Kirigami.Icon {
                    anchors.fill: parent
                    // Render the vector at the requested size instead of enlarging
                    // Canvas's intrinsic-size rasterization of the 22px SVG.
                    source: avatar.defaultAvatar ? avatar.avatarPath : avatar.iconSource
                    color: GreeterForeground.color
                    visible: photo.status === Image.Error || photo.status === Image.Null
                }
            }
        }
        PlasmaComponents.Label {
            id: accountNameLabel
            color: GreeterForeground.color
            anchors.top: faceSlot.bottom
            anchors.topMargin: Kirigami.Units.gridUnit
            anchors.horizontalCenter: parent.horizontalCenter
            width: avatar.constrainText ? parent.width : undefined
            text: avatar.name
            textFormat: Text.PlainText
            font.pointSize: avatar.fontSize + 4
            font.underline: avatar.activeFocus
            wrapMode: Text.WordWrap
            maximumLineCount: avatar.constrainText ? 3 : 1
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
        }
        PlasmaComponents.Label {
            id: statusLabel
            objectName: "connectionStatusLabel"
            anchors.top: accountNameLabel.bottom
            anchors.topMargin: avatar.constrainText ? Kirigami.Units.smallSpacing : 0
            anchors.horizontalCenter: parent.horizontalCenter
            width: avatar.constrainText ? parent.width : undefined
            visible: text.length > 0
            text: avatar.connectionStatus
            textFormat: Text.PlainText
            color: GreeterForeground.color
            font.pointSize: avatar.fontSize
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
        }
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            onClicked: avatar.clicked()
        }
    }
}
