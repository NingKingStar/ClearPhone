import QtQuick
import ClearPhone.Native 1.0

Item {
    id: root

    property bool hasFrame: mirror.videoLive && !mirror.frame.isNull()
    property bool pointerDown: false
    property string gestureMode: ""
    property point origin: Qt.point(0, 0)
    property point latest: Qt.point(0, 0)

    function normalized(x, y) {
        const frameRect = video.contentRect
        if (frameRect.width <= 0 || frameRect.height <= 0)
            return null
        if (x < frameRect.x || y < frameRect.y
                || x > frameRect.x + frameRect.width
                || y > frameRect.y + frameRect.height)
            return null
        return Qt.point(
            Math.max(0, Math.min(1, (x - frameRect.x) / frameRect.width)),
            Math.max(0, Math.min(1, (y - frameRect.y) / frameRect.height))
        )
    }

    function sendGesture(kind, point, includeOrigin) {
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

    function finishGesture(mouse) {
        if (!pointerDown)
            return
        const point = normalized(mouse.x, mouse.y)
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
        radius: 16
        color: "#12171c"
        clip: true

        VideoItem {
            id: video
            anchors.fill: parent
            frame: mirror.frame
        }

        Rectangle {
            anchors.fill: parent
            visible: !root.hasFrame
            color: "#12171c"

            Column {
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 320)
                spacing: 12

                Item {
                    width: 54
                    height: 54
                    anchors.horizontalCenter: parent.horizontalCenter
                    Rectangle {
                        anchors.centerIn: parent
                        width: 34
                        height: 48
                        radius: 8
                        color: "transparent"
                        border.width: 2
                        border.color: "#aeb4ba"
                    }
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 8
                        width: 12
                        height: 2
                        radius: 1
                        color: "#aeb4ba"
                    }
                }
                Text {
                    width: parent.width
                    text: mirror.hintTitle
                    color: "#f2f3f4"
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                    horizontalAlignment: Text.AlignHCenter
                }
                Text {
                    width: parent.width
                    text: mirror.hintText
                    color: "#aeb3b8"
                    font.pixelSize: 13
                    lineHeight: 1.35
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                }
            }
        }

        Rectangle {
            visible: mirror.paused && mirror.connected
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: 12
            width: pauseLabel.implicitWidth + 20
            height: 30
            radius: 15
            color: "#d4a64fd9"
            Text {
                id: pauseLabel
                anchors.centerIn: parent
                text: mirror.locked ? "已暂停" : mirror.grantRequired ? "等待重新授权" : "正在恢复"
                color: "#fff6df"
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }
        }

        Rectangle {
            visible: root.pointerDown
            x: video.contentRect.x + root.latest.x * video.contentRect.width - width / 2
            y: video.contentRect.y + root.latest.y * video.contentRect.height - height / 2
            width: 22
            height: 22
            radius: 11
            color: "#20ffffff"
            border.width: 2
            border.color: "#f4ffffff"
        }
    }

    MouseArea {
        id: surface
        anchors.fill: parent
        enabled: root.hasFrame && mirror.touchAllowed
        preventStealing: true
        acceptedButtons: Qt.LeftButton

        onPressed: function(mouse) {
            if (root.pointerDown)
                root.cancelGesture()
            const point = root.normalized(mouse.x, mouse.y)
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
            const point = root.normalized(mouse.x, mouse.y)
            if (!point)
                return
            root.latest = point
            if (root.gestureMode === "") {
                const frameRect = video.contentRect
                const dx = (point.x - root.origin.x) * frameRect.width
                const dy = (point.y - root.origin.y) * frameRect.height
                if (Math.hypot(dx, dy) >= mirror.touchSlop && mirror.liveDragAllowed) {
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
            root.finishGesture(mouse)
        }

        onCanceled: root.cancelGesture()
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
            if (!mirror.touchAllowed)
                root.cancelGesture()
        }
        function onVideoChanged() {
            if (!mirror.videoLive)
                root.cancelGesture()
        }
    }
}
