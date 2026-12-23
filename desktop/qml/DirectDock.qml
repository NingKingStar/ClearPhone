import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts

Window {
    id: dock
    objectName: "directDock"
    title: "轻投屏 · 直接控制"
    transientParent: null
    minimumWidth: 160
    minimumHeight: 180
    color: "black"
    Component.onCompleted: direct.setViewer(dock)
    onClosing: function(event) {
        event.accepted = false
        direct.stop()
    }

    Rectangle {
        objectName: "navigation"
        anchors.horizontalCenter: parent.horizontalCenter
        width: direct.dockWidth
        height: direct.dockHeight
        y: direct.dockY
        color: "#14171F"
        clip: true

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 2
            anchors.rightMargin: 2
            spacing: 0

            Repeater {
                model: [
                    { icon: "recents", label: "多任务", action: "recents" },
                    { icon: "home", label: "桌面", action: "home" },
                    { icon: "back", label: "返回", action: "back" },
                    { icon: "window", label: "直控", action: "window" }
                ]
                delegate: Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 2
                        radius: 10
                        color: button.pressed
                               ? "#28FFFFFF"
                               : (button.containsMouse ? "#14FFFFFF" : "transparent")
                        Behavior on color { ColorAnimation { duration: 150 } }
                    }

                    ViewerGlyph {
                        anchors.centerIn: parent
                        width: 20
                        height: 16
                        icon: modelData.icon
                        glyphColor: button.pressed || button.containsMouse ? "#FFFFFF" : "#C5CCD8"
                        glyphWidth: 1.6
                        scale: button.pressed ? 0.94 : 1
                        Behavior on scale {
                            NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                        }
                    }

                    Rectangle {
                        visible: index > 0
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        width: 1
                        height: 14
                        color: "#12FFFFFF"
                    }

                    MouseArea {
                        id: button
                        anchors.fill: parent
                        hoverEnabled: true
                        preventStealing: true
                        cursorShape: Qt.PointingHandCursor
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.label
                        Controls.ToolTip.text: modelData.label
                        Controls.ToolTip.delay: 600
                        Controls.ToolTip.visible: containsMouse && !pressed
                        onClicked: {
                            if (modelData.action === "window")
                                direct.bringDirect()
                            else
                                direct.sendNav(modelData.action)
                        }
                    }
                }
            }
        }
    }
}
