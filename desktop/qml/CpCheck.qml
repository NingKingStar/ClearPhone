import QtQuick
import QtQuick.Controls

CheckBox {
    id: control

    implicitHeight: 30
    spacing: 8
    hoverEnabled: true
    font.pixelSize: 12

    indicator: Rectangle {
        x: control.leftPadding
        y: (control.height - height) / 2
        implicitWidth: 18
        implicitHeight: 18
        radius: 5
        color: control.checked ? "#173c2c" : "#ffffff"
        border.width: 1
        border.color: control.checked ? "#173c2c" : "#c9c5bd"

        Text {
            anchors.centerIn: parent
            visible: control.checked
            text: "✓"
            color: "#ffffff"
            font.pixelSize: 12
            font.bold: true
        }
    }

    contentItem: Text {
        leftPadding: control.indicator.width + control.spacing
        text: control.text
        color: control.enabled ? "#4d4a46" : "#99958e"
        font: control.font
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
