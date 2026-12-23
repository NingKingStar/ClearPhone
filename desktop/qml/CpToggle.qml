import QtQuick
import QtQuick.Controls

CheckBox {
    id: control
    hoverEnabled: true
    spacing: 0
    implicitHeight: 26
    implicitWidth: 46

    indicator: Rectangle {
        x: 0
        y: (control.height - height) / 2
        implicitWidth: 44
        implicitHeight: 24
        radius: 12
        color: control.checked ? "#12151C" : "#D7DCE6"

        Behavior on color { ColorAnimation { duration: 220 } }

        Rectangle {
            width: 18
            height: 18
            radius: 9
            y: 3
            x: control.checked ? parent.width - width - 3 : 3
            color: "#FFFFFF"
            scale: control.pressed ? 1.08 : 1
            Behavior on x {
                NumberAnimation { duration: 260; easing.type: Easing.OutCubic }
            }
            Behavior on scale {
                NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
            }
        }
    }

    contentItem: Item {}
}
