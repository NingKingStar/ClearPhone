import QtQuick
import QtQuick.Layouts

Window {
    id: dock
    visible: direct.dockVisible
    x: direct.dockX
    y: direct.dockY
    width: 204
    height: 58
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
    color: "transparent"

    Rectangle {
        anchors.fill: parent
        radius: 16
        color: "#f21b1c20"
        border.width: 1
        border.color: "#2dffffff"

        RowLayout {
            anchors.fill: parent
            anchors.margins: 5
            spacing: 3

            Repeater {
                model: [
                    { glyph: "≡", label: "最近任务", action: "recents" },
                    { glyph: "○", label: "桌面", action: "home" },
                    { glyph: "◀", label: "返回", action: "back" },
                    { glyph: "⚙", label: "回到直控窗口", action: "window" }
                ]
                delegate: Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    Rectangle {
                        anchors.fill: parent
                        radius: 12
                        color: button.pressed ? "#30ffffff" : (button.hovered ? "#20ffffff" : "transparent")
                    }
                    Text {
                        anchors.centerIn: parent
                        text: modelData.glyph
                        color: "#f6f6f7"
                        font.pixelSize: modelData.action === "window" ? 18 : 20
                    }
                    MouseArea {
                        id: button
                        anchors.fill: parent
                        hoverEnabled: true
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
