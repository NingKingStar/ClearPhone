import QtQuick
import QtQuick.Controls

TextField {
    id: control

    implicitHeight: 38
    selectByMouse: true
    color: "#12151C"
    placeholderTextColor: "#848B99"
    selectionColor: "#12151C"
    selectedTextColor: "#FFFFFF"
    font.pixelSize: 12
    leftPadding: 12
    rightPadding: 12

    background: Rectangle {
        radius: 9
        color: control.enabled ? "#F6F7FB" : "#ECEFF4"
        border.width: 1
        border.color: control.activeFocus ? "#12151C" : "#2412151C"
        Behavior on border.color { ColorAnimation { duration: 160 } }
    }
}
