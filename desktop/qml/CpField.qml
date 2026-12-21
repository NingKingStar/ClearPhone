import QtQuick
import QtQuick.Controls

TextField {
    id: control

    implicitHeight: 40
    selectByMouse: true
    color: "#242321"
    placeholderTextColor: "#98948d"
    selectionColor: "#b9dac6"
    selectedTextColor: "#17231d"
    font.pixelSize: 13
    leftPadding: 12
    rightPadding: 12

    background: Rectangle {
        radius: 10
        color: control.enabled ? "#ffffff" : "#ece9e3"
        border.width: 1
        border.color: control.activeFocus ? "#4e6d5d" : "#d9d6cf"
    }
}
