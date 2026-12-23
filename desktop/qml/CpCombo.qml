import QtQuick
import QtQuick.Controls

ComboBox {
    id: control

    implicitHeight: 38
    implicitWidth: 180
    hoverEnabled: true
    font.pixelSize: 12
    font.weight: Font.Medium

    contentItem: Text {
        leftPadding: 12
        rightPadding: 30
        text: control.displayText
        color: control.enabled ? "#12151C" : "#989FAC"
        font: control.font
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    indicator: Item {
        x: control.width - width - 8
        width: 24
        height: control.height

        Canvas {
            anchors.centerIn: parent
            width: 12
            height: 8
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.strokeStyle = control.enabled ? "#4E5563" : "#A0A6B2"
                ctx.lineWidth = 1.5
                ctx.lineCap = "round"
                ctx.beginPath()
                ctx.moveTo(2, 2)
                ctx.lineTo(6, 6)
                ctx.lineTo(10, 2)
                ctx.stroke()
            }
        }
    }

    background: Rectangle {
        radius: 10
        color: control.enabled ? (control.hovered ? "#FFFFFF" : "#F6F7FB") : "#ECEFF4"
        border.width: 1
        border.color: control.popup.visible ? "#12151C" : "#2412151C"
        Behavior on border.color { ColorAnimation { duration: 160 } }
    }

    delegate: ItemDelegate {
        width: control.width
        height: 36
        highlighted: control.highlightedIndex === index
        contentItem: Text {
            leftPadding: 10
            text: modelData !== undefined
                  ? (control.textRole ? modelData[control.textRole] : modelData)
                  : (control.textRole ? model[control.textRole] : model[control.valueRole])
            color: "#12151C"
            font.pixelSize: 12
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: 8
            color: parent.highlighted ? "#F1F3F7" : "#FFFFFF"
        }
    }

    popup: Popup {
        y: control.height + 5
        width: control.width
        implicitHeight: Math.min(contentItem.implicitHeight + 10, 280)
        padding: 5

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            ScrollIndicator.vertical: ScrollIndicator {}
        }

        background: Rectangle {
            radius: 12
            color: "#FFFFFF"
            border.width: 1
            border.color: "#2412151C"
        }
    }
}
