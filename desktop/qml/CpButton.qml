import QtQuick
import QtQuick.Controls

Button {
    id: control
    property bool primary: false
    property bool danger: false
    property bool quiet: false

    implicitHeight: 38
    implicitWidth: 96
    hoverEnabled: true
    font.pixelSize: 13
    font.weight: Font.DemiBold

    contentItem: Text {
        text: control.text
        color: control.enabled
            ? (control.quiet ? "#54514c" : (control.primary || control.danger ? "#ffffff" : "#262522"))
            : "#9d9992"
        font: control.font
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        radius: 10
        color: {
            if (!control.enabled)
                return "#e9e6e0"
            if (control.primary)
                return control.down ? "#102b20" : (control.hovered ? "#245b42" : "#173c2c")
            if (control.danger)
                return control.down ? "#7e2820" : (control.hovered ? "#ac4034" : "#99362d")
            if (control.quiet)
                return control.down ? "#dedbd4" : (control.hovered ? "#e9e6e0" : "transparent")
            return control.down ? "#dedbd4" : (control.hovered ? "#f0eee8" : "#ffffff")
        }
        border.width: control.quiet || !control.enabled ? 0 : 1
        border.color: control.primary ? "#173c2c" : control.danger ? "#99362d" : "#d9d6cf"
        Behavior on color { ColorAnimation { duration: 90 } }
    }
}
