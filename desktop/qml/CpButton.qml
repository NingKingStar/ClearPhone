import QtQuick
import QtQuick.Controls

Button {
    id: control
    property bool primary: false
    property bool danger: false
    property bool quiet: false
    property bool dark: false

    implicitHeight: 40
    implicitWidth: 96
    hoverEnabled: true
    font.pixelSize: 13
    font.weight: Font.DemiBold
    scale: down ? 0.97 : 1

    Behavior on scale {
        NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
    }

    contentItem: Text {
        text: control.text
        color: control.enabled
            ? (control.dark
               ? (control.primary || control.danger ? "#FFFFFF" : "#EEF1F5")
               : (control.quiet ? "#4E5563"
                  : (control.primary || control.danger ? "#FFFFFF" : "#12151C")))
            : (control.dark ? "#626B79" : "#A0A6B2")
        font: control.font
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        radius: control.primary ? 12 : 10
        gradient: Gradient {
            GradientStop {
                position: 0.0
                color: control.primary
                       ? (control.hovered ? "#292E3A" : "#21252F")
                       : (control.dark
                          ? (control.hovered ? "#1C2029" : "#151820")
                          : (control.hovered ? "#F7F8FB" : "#FFFFFF"))
            }
            GradientStop {
                position: 1.0
                color: control.primary
                       ? "#12151C"
                       : (control.dark
                          ? (control.hovered ? "#151820" : "#101217")
                          : (control.hovered ? "#F1F3F8" : "#FFFFFF"))
            }
        }
        opacity: control.enabled ? 1 : 0.48
        border.width: control.quiet ? 0 : 1
        border.color: control.primary
                      ? "#0CFFFFFF"
                      : (control.danger
                         ? "#47C2352C"
                         : (control.dark ? "#1FFFFFFF" : "#2412151C"))
        Behavior on border.color { ColorAnimation { duration: 160 } }
    }
}
