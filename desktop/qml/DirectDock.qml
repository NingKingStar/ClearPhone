import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts

Window {
    id: dock
    objectName: "directDock"
    property string audioError: ""
    Timer { id: errorTimer; interval: 5000; onTriggered: dock.audioError = "" }
    Connections {
        target: direct
        function onAudioFailed(text) {
            if (direct.frameReady) {
                dock.audioError = "电脑声音切换失败，仍由手机播放"
                errorTimer.restart()
            }
        }
        function onAudioPreferenceChanged() { dock.audioError = "" }
    }
    readonly property string controlTitle: direct.checkingAudio ? "正在切换到电脑播放…"
           : audioError.length ? audioError
           : direct.keyboardFailed ? "轻投屏 · 键盘连接失败，请重新直控"
           : direct.frameReady && !direct.keyboardReady ? "轻投屏 · 正在连接键盘"
           : "轻投屏 · 直接控制"
    readonly property string fpsText: (direct.renderFps < 0 ? "—" : direct.renderFps) + " FPS"
    title: !direct.frameReady || direct.phoneActive || !direct.dockVisible ? controlTitle
           : width < 360 ? fpsText + " · " + controlTitle
           : controlTitle + " · 渲染 " + fpsText
    transientParent: null
    minimumWidth: 160
    minimumHeight: 180
    color: "black"
    Component.onCompleted: direct.setViewer(dock)
    // Keep composition local until Windows commits text. The native SDL
    // child above this item continues to handle all pointer gestures.
    TextInput {
        id: keyboard
        objectName: "directKeyboard"
        width: 1
        height: 1
        x: dock.width / 2
        y: dock.height / 2
        opacity: 0
        enabled: direct.keyboardReady && direct.frameReady && direct.dockVisible
                 && !direct.phoneActive && !direct.paused
        focus: enabled
        inputMethodHints: Qt.ImhNoPredictiveText
        onActiveFocusChanged: {
            if (!activeFocus) {
                direct.cancelTyping()
                clear()
            }
        }
        onTextEdited: {
            if (activeFocus && text.length)
                direct.sendText(text)
            clear()
        }
        Keys.onPressed: function(event) {
            if (inputMethodComposing)
                return
            if (event.modifiers & (Qt.AltModifier | Qt.MetaModifier))
                return
            if ((event.modifiers & Qt.ControlModifier)
                || [Qt.Key_Return, Qt.Key_Enter, Qt.Key_Backspace, Qt.Key_Delete,
                    Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down, Qt.Key_Home,
                    Qt.Key_End, Qt.Key_Tab, Qt.Key_Escape].includes(event.key)) {
                direct.sendKey(event.key, event.modifiers)
                event.accepted = true
            }
        }
    }
    onClosing: function(event) {
        event.accepted = false
        direct.stop()
    }

    Rectangle {
        anchors.fill: parent
        visible: direct.phoneActive
        color: "#14171F"

        Column {
            anchors.centerIn: parent
            spacing: 12

            ViewerGlyph {
                anchors.horizontalCenter: parent.horizontalCenter
                icon: "phone"
                width: 36
                height: 30
                glyphColor: "#C5CCD8"
            }

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "正在使用手机"
                color: "#E7EAF0"
                font.pixelSize: 14
            }

            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 128
                height: 38
                radius: 12
                color: resume.pressed ? "#CBD2DD" : resume.containsMouse ? "#FFFFFF" : "#E7EAF0"
                Row {
                    anchors.centerIn: parent
                    spacing: 6
                    ViewerGlyph {
                        anchors.verticalCenter: parent.verticalCenter
                        icon: "monitor"
                        width: 22
                        height: 18
                        glyphColor: "#14171F"
                    }
                    Text {
                        text: "切回电脑"
                        color: "#14171F"
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                    }
                }
                MouseArea {
                    id: resume
                    objectName: "resumeComputer"
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    Accessible.role: Accessible.Button
                    Accessible.name: "切回电脑"
                    Accessible.onPressAction: direct.takeOverComputer()
                    onClicked: direct.takeOverComputer()
                }
            }
        }
    }

    Rectangle {
        visible: !direct.phoneActive
        objectName: "navigation"
        anchors.horizontalCenter: parent.horizontalCenter
        width: direct.dockWidth
        height: direct.dockHeight
        y: direct.dockY
        color: "#14171F"
        clip: true

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 2
            anchors.rightMargin: 2
            spacing: 0

            Repeater {
                model: [
                    { icon: "recents", label: "多任务", action: "recents" },
                    { icon: "home", label: "桌面", action: "home" },
                    { icon: "back", label: "返回", action: "back" },
                    { icon: "speaker", label: "声音输出", action: "audio" },
                    { icon: "window", label: "直控", action: "window" }
                ]
                delegate: Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 2
                        radius: 10
                        color: button.pressed
                               ? "#28FFFFFF"
                               : (button.containsMouse ? "#14FFFFFF" : "transparent")
                        Behavior on color { ColorAnimation { duration: 150 } }
                    }

                    Row {
                        visible: modelData.action === "audio"
                        anchors.centerIn: parent
                        spacing: 3
                        ViewerGlyph {
                            visible: parent.parent.width >= 53
                            anchors.verticalCenter: parent.verticalCenter
                            icon: "speaker"
                            width: 16
                            height: 14
                            glyphColor: route.glyphColor
                        }
                        Text {
                            id: route
                            readonly property color glyphColor: button.containsMouse ? "#FFFFFF" : "#C5CCD8"
                            color: glyphColor
                            text: direct.checkingAudio ? "…" : direct.audioPreference === "pc" ? "电脑" : "手机"
                            font.pixelSize: 11
                        }
                    }

                    ViewerGlyph {
                        visible: modelData.action !== "audio"
                        anchors.centerIn: parent
                        width: 20
                        height: 16
                        icon: modelData.icon
                        glyphColor: button.pressed || button.containsMouse ? "#FFFFFF" : "#C5CCD8"
                        glyphWidth: 1.6
                        scale: button.pressed ? 0.94 : 1
                        Behavior on scale {
                            NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                        }
                    }

                    Rectangle {
                        visible: index > 0
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        width: 1
                        height: 14
                        color: "#12FFFFFF"
                    }

                    MouseArea {
                        id: button
                        anchors.fill: parent
                        hoverEnabled: true
                        preventStealing: true
                        cursorShape: Qt.PointingHandCursor
                        Accessible.role: Accessible.Button
                        objectName: modelData.action === "audio" ? "directAudioToggle" : ""
                        enabled: modelData.action !== "audio" || (direct.frameReady && !direct.checkingAudio)
                        Accessible.name: modelData.action !== "audio" ? modelData.label
                                         : direct.audioPreference === "pc" ? "切换到手机播放" : "切换到电脑播放"
                        Controls.ToolTip.text: Accessible.name
                        Controls.ToolTip.delay: 600
                        Controls.ToolTip.visible: containsMouse && !pressed
                        onClicked: {
                            if (modelData.action === "audio")
                                direct.setAudioPreference(direct.audioPreference === "pc" ? "phone" : "pc")
                            else if (modelData.action === "window")
                                direct.bringDirect()
                            else
                                direct.sendNav(modelData.action)
                        }
                    }
                }
            }
        }
    }
}
