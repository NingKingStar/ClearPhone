import QtQuick

Item {
    id: control
    property var model: []
    property int currentIndex: 0
    signal selected(int index)

    implicitHeight: flow.implicitHeight
    implicitWidth: flow.implicitWidth

    Flow {
        id: flow
        anchors.left: parent.left
        anchors.right: parent.right
        spacing: 6

        Repeater {
            model: control.model
            delegate: Rectangle {
                width: label.implicitWidth + 20
                height: 30
                radius: 8
                color: index === control.currentIndex ? "#12151C" : "#F6F7FB"
                border.width: 1
                border.color: index === control.currentIndex ? "#12151C" : "#1212151C"
                scale: mouse.pressed ? 0.97 : 1

                Behavior on scale {
                    NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                }

                Text {
                    id: label
                    anchors.centerIn: parent
                    text: modelData
                    color: index === control.currentIndex ? "#FFFFFF" : "#4E5563"
                    font.pixelSize: 12
                    font.weight: index === control.currentIndex ? Font.DemiBold : Font.Medium
                }

                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: control.selected(index)
                }
            }
        }
    }
}
