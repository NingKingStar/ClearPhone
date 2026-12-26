import QtQuick
import QtQuick.Controls as Controls
import ClearPhone.Native 1.0

Item {
    id: root

    readonly property size frameSize: video.frameSize
    readonly property real navigationHeight: 34
    readonly property bool hasFrame: mirror.videoLive && mirror.frameAvailable
    readonly property bool touchReady: mirror.touchAllowed && !mirror.paused && !mirror.locked
                                      && !mirror.grantRequired
    readonly property bool canInteract: hasFrame && touchReady
    readonly property bool canNavigate: hasFrame && mirror.navAllowed && !mirror.paused
                                        && !mirror.locked && !mirror.grantRequired
    readonly property real dragThreshold: Math.max(4, Math.ceil(mirror.touchSlop * 1.25))
    property bool pointerDown: false
    property string gestureMode: ""
    property bool controlHintVisible: false
    property point origin: Qt.point(0, 0)
    property point latest: Qt.point(0, 0)

    function framePoint(x, y, clampOutside) {
        const frameRect = video.contentRect
        if (frameRect.width <= 0 || frameRect.height <= 0)
            return null
        const outside = x < frameRect.x || y < frameRect.y
                || x > frameRect.x + frameRect.width
                || y > frameRect.y + frameRect.height
        if (outside && !clampOutside)
            return null
        const px = Math.max(frameRect.x, Math.min(frameRect.x + frameRect.width, x))
        const py = Math.max(frameRect.y, Math.min(frameRect.y + frameRect.height, y))
        return Qt.point(
            Math.max(0, Math.min(1, (px - frameRect.x) / frameRect.width)),
            Math.max(0, Math.min(1, (py - frameRect.y) / frameRect.height))
        )
    }

    function sendGesture(kind, point, includeOrigin) {
        if (!point)
            return
        const message = { kind: kind, x: point.x, y: point.y }
        if (includeOrigin) {
            message.fromX = origin.x
            message.fromY = origin.y
        }
        mirror.sendTouch(message)
    }

    function stopTimers() {
        holdTimer.stop()
        keepTimer.stop()
        moveTimer.stop()
    }

    function updateControlHint() {
        if (hasFrame && !mirror.touchAllowed && !mirror.paused && !mirror.locked
                && !mirror.grantRequired) {
            if (!controlHintTimer.running && !controlHintVisible)
                controlHintTimer.restart()
        } else {
            controlHintTimer.stop()
            controlHintVisible = false
        }
    }

    function cancelGesture() {
        if (!pointerDown)
            return
        const hadLease = gestureMode === "drag" || gestureMode === "hold"
        stopTimers()
        if (hadLease)
            mirror.sendTouch({ kind: "cancel" })
        pointerDown = false
        gestureMode = ""
        mirror.setInteracting(false)
    }

    function finishGesture(x, y) {
        if (!pointerDown)
            return
        const point = framePoint(x, y, true)
        if (point)
            latest = point
        stopTimers()
        if (gestureMode === "") {
            if (mirror.tapAllowed)
                sendGesture("tap", origin, false)
        } else {
            sendGesture("up", latest, false)
        }
        pointerDown = false
        gestureMode = ""
        mirror.setInteracting(false)
    }

    Rectangle {
        anchors.fill: parent
        radius: 0
        color: "#0A0B0E"
        clip: true

        Item {
            id: stage
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: parent.height - root.navigationHeight
            clip: true

            VideoItem {
                id: video
                objectName: "video"
                anchors.fill: parent
                frame: mirror.frame
            }

            Rectangle {
                anchors.fill: parent
                visible: !root.hasFrame && !(mirror.connected && mirror.paused)
                color: "#0A0B0E"

                Column {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 48, 340)
                    spacing: 12

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 42
                        height: 58
                        radius: 11
                        color: "transparent"
                        border.width: 1.5
                        border.color: "#7D8594"

                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 8
                            width: 14
                            height: 2
                            radius: 1
                            color: "#7D8594"
                        }
                    }
                    Text {
                        width: parent.width
                        text: mirror.hintTitle.length > 0 ? mirror.hintTitle : "正在接收手机画面"
                        color: "#F3F4F6"
                        font.pixelSize: 18
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                    }
                    Text {
                        width: parent.width
                        text: mirror.hintText
                        color: "#9298A6"
                        font.pixelSize: 13
                        lineHeight: 1.4
                        wrapMode: Text.WordWrap
                        horizontalAlignment: Text.AlignHCenter
                    }
                }
            }

            Rectangle {
                visible: mirror.paused && mirror.connected
                anchors.top: parent.top
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.topMargin: 10
                width: pauseLabel.implicitWidth + 24
                height: 28
                radius: 14
                color: "#14997126"
                border.width: 1
                border.color: "#47997126"
                Text {
                    id: pauseLabel
                    anchors.centerIn: parent
                    text: mirror.locked ? "手机已锁屏" : (mirror.grantRequired ? "等待重新授权" : "正在恢复")
                    color: "#E3C287"
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                }
            }

            Rectangle {
                objectName: "touchHint"
                visible: root.controlHintVisible
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.leftMargin: Math.max(12, video.contentRect.x + 12)
                anchors.bottomMargin: 12
                width: Math.min(parent.width - anchors.leftMargin * 2,
                                controlHintLabel.implicitWidth + 26)
                height: 34
                radius: 17
                color: "#E614171F"
                border.width: 1
                border.color: "#20FFFFFF"
                Text {
                    id: controlHintLabel
                    anchors.centerIn: parent
                    width: parent.width - 22
                    text: mirror.controlHint.length > 0
                          ? mirror.controlHint + " · 点此重新检测"
                          : "触控未就绪 · 在手机允许电脑控制并开启“轻投屏触控”，点此重试"
                    color: "#F3F4F6"
                    font.pixelSize: 11
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: mirror.refreshControlStatus()
                }
            }

            Rectangle {
                visible: root.pointerDown
                x: video.contentRect.x + root.latest.x * video.contentRect.width - width / 2
                y: video.contentRect.y + root.latest.y * video.contentRect.height - height / 2
                width: 24
                height: 24
                radius: 12
                color: "#22F1F4FA"
                border.width: 1.5
                border.color: "#E8F1F4FA"
            }

            Rectangle {
                visible: mirror.connected && (mirror.locked || mirror.grantRequired || mirror.paused)
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 286)
                height: stateCopy.implicitHeight + 36
                radius: 16
                color: "#E6121419"
                border.width: 1
                border.color: "#20FFFFFF"

                Column {
                    id: stateCopy
                    anchors.centerIn: parent
                    width: parent.width - 38
                    spacing: 8

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 28
                        height: 28
                        radius: 14
                        color: "#14997126"
                        Text {
                            anchors.centerIn: parent
                            text: "!"
                            color: "#E3C287"
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                        }
                    }
                    Text {
                        width: parent.width
                        text: mirror.grantRequired ? "等待手机重新授权共享"
                              : (mirror.locked ? "手机已锁屏 · 画面静默" : "正在恢复手机画面")
                        color: "#F3F4F6"
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                    }
                    Text {
                        width: parent.width
                        text: mirror.grantRequired
                              ? "原电脑仍已配对，请在手机点“重新授权屏幕”，或从顶栏改用直控。"
                              : (mirror.locked
                                 ? "安全通道保持中；解锁手机后将自动恢复画面，锁屏期间不采集内容。"
                                 : "正在恢复加密视频通道，请稍候。")
                        color: "#A8AFBD"
                        font.pixelSize: 12
                        lineHeight: 1.45
                        wrapMode: Text.WordWrap
                        horizontalAlignment: Text.AlignHCenter
                    }
                }
            }
        }

        Rectangle {
            id: navigation
            objectName: "viewerNavigation"
            z: 2
            visible: root.hasFrame && video.contentRect.width > 0
            x: stage.x + video.contentRect.x
            y: stage.y + video.contentRect.y + video.contentRect.height
            width: video.contentRect.width
            height: root.navigationHeight
            color: "#0A0B0E"

            Rectangle {
                anchors.fill: parent
                topLeftRadius: 0
                topRightRadius: 0
                bottomLeftRadius: 14
                bottomRightRadius: 14
                color: "#F014171F"
                border.width: 1
                border.color: "#14FFFFFF"

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    height: 1
                    color: "#10FFFFFF"
                }
            }

            Row {
                id: navigationRow
                anchors.fill: parent

                Repeater {
                    model: [
                        { icon: "recents", label: "最近任务", action: "recents" },
                        { icon: "home", label: "桌面", action: "home" },
                        { icon: "back", label: "返回", action: "back" }
                    ]
                    delegate: Item {
                        objectName: "viewerNav_" + modelData.action
                        width: navigationRow.width / 3
                        height: navigationRow.height
                        opacity: root.canNavigate ? 1 : 0.32

                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: 2
                            radius: 10
                            color: navigationMouse.pressed
                                   ? "#28FFFFFF"
                                   : (navigationMouse.containsMouse ? "#14FFFFFF" : "transparent")
                            Behavior on color { ColorAnimation { duration: 140 } }
                        }

                        ViewerGlyph {
                            anchors.centerIn: parent
                            width: 20
                            height: 16
                            icon: modelData.icon
                            glyphColor: navigationMouse.pressed || navigationMouse.containsMouse ? "#FFFFFF" : "#C5CCD8"
                            glyphWidth: 1.6
                            scale: navigationMouse.pressed ? 0.94 : 1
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
                            id: navigationMouse
                            objectName: "viewerNavButton_" + modelData.action
                            anchors.fill: parent
                            hoverEnabled: true
                            preventStealing: true
                            enabled: root.canNavigate
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            Accessible.role: Accessible.Button
                            Accessible.name: modelData.label
                            Controls.ToolTip.text: modelData.label
                            Controls.ToolTip.delay: 600
                            Controls.ToolTip.visible: containsMouse && !pressed
                            onClicked: mirror.sendNav(modelData.action)
                        }
                    }
                }
            }
        }

        MouseArea {
            id: surface
            objectName: "viewerSurface"
            z: 1
            anchors.fill: stage
            enabled: root.canInteract
            preventStealing: true
            acceptedButtons: Qt.LeftButton
            cursorShape: enabled ? Qt.CrossCursor : Qt.ArrowCursor

            onPressed: function(mouse) {
                if (root.pointerDown)
                    root.cancelGesture()
                const point = root.framePoint(mouse.x, mouse.y, false)
                if (!point)
                    return
                root.pointerDown = true
                root.gestureMode = ""
                root.origin = point
                root.latest = point
                mirror.setInteracting(true)
                holdTimer.restart()
            }

            onPositionChanged: function(mouse) {
                if (!root.pointerDown)
                    return
                const point = root.framePoint(mouse.x, mouse.y, true)
                if (!point)
                    return
                root.latest = point
                if (root.gestureMode === "") {
                    const frameRect = video.contentRect
                    const dx = (point.x - root.origin.x) * frameRect.width
                    const dy = (point.y - root.origin.y) * frameRect.height
                    if (Math.hypot(dx, dy) >= root.dragThreshold && mirror.liveDragAllowed) {
                        holdTimer.stop()
                        root.gestureMode = "drag"
                        root.sendGesture("drag-start", point, true)
                        keepTimer.start()
                    }
                } else if (!moveTimer.running) {
                    moveTimer.start()
                }
            }

            onReleased: function(mouse) {
                root.finishGesture(mouse.x, mouse.y)
            }

            onCanceled: root.cancelGesture()
        }
    }

    Timer {
        id: holdTimer
        interval: Math.max(250, mirror.longPressMs)
        repeat: false
        onTriggered: {
            if (!root.pointerDown || root.gestureMode !== "" || !mirror.liveDragAllowed)
                return
            root.gestureMode = "hold"
            root.sendGesture("hold-start", root.origin, false)
            keepTimer.start()
        }
    }

    Timer {
        id: keepTimer
        interval: 140
        repeat: true
        onTriggered: {
            if (root.gestureMode === "drag" || root.gestureMode === "hold")
                root.sendGesture("keep", root.latest, false)
        }
    }

    Timer {
        id: controlHintTimer
        interval: 900
        repeat: false
        onTriggered: {
            if (root.hasFrame && !mirror.touchAllowed && !mirror.paused && !mirror.locked
                    && !mirror.grantRequired)
                root.controlHintVisible = true
        }
    }

    Timer {
        id: moveTimer
        interval: 16
        repeat: false
        onTriggered: {
            if (root.gestureMode === "drag" || root.gestureMode === "hold")
                root.sendGesture("move", root.latest, false)
        }
    }

    Connections {
        target: mirror
        function onControlStatusChanged() {
            root.updateControlHint()
            if (!mirror.touchAllowed || mirror.paused || mirror.locked || mirror.grantRequired)
                root.cancelGesture()
        }
        function onVideoChanged() {
            root.updateControlHint()
            if (!mirror.videoLive)
                root.cancelGesture()
        }
    }
}
