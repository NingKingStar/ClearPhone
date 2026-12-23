import QtQuick
import QtQuick.Controls

CheckBox {
    id: control
    hoverEnabled: true
    spacing: 9
    implicitHeight: 30
    font.pixelSize: 12

    indicator: Rectangle {
        x: control.leftPadding
        y: (control.height - height) / 2
        implicitWidth: 18
        implicitHeight: 18
        radius: 5
        color: control.checked ? "#12151C" : "#F6F7FB"
        border.width: 1
        border.color: "#2412151C"

        Text {
            anchors.centerIn: parent
            visible: control.checked
            text: "✓"
            color: "#FFFFFF"
            font.pixelSize: 11
            font.bold: true
        }
    }

    contentItem: Text {
        leftPadding: control.indicator.width + control.spacing
        text: control.text
        color: control.enabled ? "#4E5563" : "#A0A6B2"
        font: control.font
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
