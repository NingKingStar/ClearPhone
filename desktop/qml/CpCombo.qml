import QtQuick
import QtQuick.Controls

ComboBox {
    id: control

    implicitHeight: 40
    implicitWidth: 180
    hoverEnabled: true
    font.pixelSize: 13
    font.weight: Font.Medium

    contentItem: Text {
        leftPadding: 12
        rightPadding: 32
        text: control.displayText
        color: control.enabled ? "#22211f" : "#96928b"
        font: control.font
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    indicator: Text {
        x: control.width - width - 11
        y: 0
        height: control.height
        text: "⌄"
        color: control.enabled ? "#5d5a55" : "#aaa69f"
        font.pixelSize: 18
        verticalAlignment: Text.AlignVCenter
    }

    background: Rectangle {
        radius: 10
        color: control.enabled ? (control.hovered ? "#f7f5f1" : "#ffffff") : "#ece9e3"
        border.width: 1
        border.color: control.popup.visible ? "#655f57" : "#d9d6cf"
    }

    delegate: ItemDelegate {
        width: control.width
        height: 38
        highlighted: control.highlightedIndex === index
        contentItem: Text {
            text: modelData !== undefined
                ? (control.textRole ? modelData[control.textRole] : modelData)
                : (control.textRole ? model[control.textRole] : model[control.valueRole])
            color: "#262522"
            font.pixelSize: 13
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            color: parent.highlighted ? "#eeece6" : "#ffffff"
        }
    }

    popup: Popup {
        y: control.height + 5
        width: control.width
        implicitHeight: Math.min(contentItem.implicitHeight + 8, 280)
        padding: 4

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            ScrollIndicator.vertical: ScrollIndicator { }
        }

        background: Rectangle {
            radius: 11
            color: "#ffffff"
            border.width: 1
            border.color: "#cfcbc3"
        }
    }
}
