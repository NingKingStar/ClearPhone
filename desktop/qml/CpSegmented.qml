import QtQuick

Item {
    id: control
    property var model: []
    property int currentIndex: 0
    property bool dark: false
    signal selected(int index)

    implicitHeight: 36
    implicitWidth: 160

    Rectangle {
        anchors.fill: parent
        radius: 10
        color: control.dark ? "#1A1E27" : "#E6E9F0"
        border.width: 1
        border.color: control.dark ? "#1AFFFFFF" : "#1212151C"

        Rectangle {
            y: 3
            height: parent.height - 6
            width: control.model.length > 0
                   ? (parent.width - 6) / control.model.length : 0
            x: 3 + Math.max(0, Math.min(control.model.length - 1, control.currentIndex))
                  * ((parent.width - 6) / Math.max(1, control.model.length))
            radius: 7.5
            color: control.dark ? "#2A303C" : "#FFFFFF"
            border.width: 1
            border.color: control.dark ? "#1FFFFFFF" : "#1212151C"
            Behavior on x {
                NumberAnimation { duration: 280; easing.type: Easing.OutCubic }
            }
        }

        Row {
            anchors.fill: parent
            Repeater {
                model: control.model
                delegate: Item {
                    width: control.width / Math.max(1, control.model.length)
                    height: control.height
                    Text {
                        anchors.centerIn: parent
                        text: modelData
                        color: index === control.currentIndex
                               ? (control.dark ? "#FFFFFF" : "#12151C")
                               : (control.dark ? "#9CA4B3" : "#848B99")
                        font.pixelSize: 12
                        font.weight: index === control.currentIndex ? Font.DemiBold : Font.Medium
                    }
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: control.selected(index)
                    }
                }
            }
        }
    }
}
