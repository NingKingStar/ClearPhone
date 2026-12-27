import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window

ApplicationWindow {
    id: root

    readonly property real availableWidth: Screen.desktopAvailableWidth > 0
                                          ? Screen.desktopAvailableWidth : 1280
    readonly property real availableHeight: Screen.desktopAvailableHeight > 0
                                            ? Screen.desktopAvailableHeight : 800
    readonly property bool isMaximized: visibility === Window.Maximized
                                        || visibility === Window.FullScreen
    readonly property bool viewing: mirror.connected && !setupOpen
    readonly property bool compactHeader: width < 640
    readonly property bool pausedState: mirror.paused || direct.paused
    readonly property bool activeState: mirror.connected || direct.running
    readonly property string stateText: pausedState ? "已暂停"
                                          : (activeState ? "已连接" : "就绪")
    readonly property color statusColor: pausedState ? "#997126"
                                         : (activeState ? "#15803D" : "#A4ABB8")

    width: 796
    height: 560
    minimumWidth: viewing ? 160 : 440
    minimumHeight: viewing ? 200 : 480
    property bool packageCheck: false
    visible: !packageCheck
    color: "transparent"
    title: "ClearPhone 轻投屏"
    flags: Qt.Window | Qt.FramelessWindowHint

    property bool setupOpen: true
    property bool wasConnected: false
    property string toastText: ""
    property bool toastError: false
    property int toastSequence: 0

    function showToast(message, error) {
        if (!message || message.length === 0)
            return
        toastText = message
        toastError = error === true
        toastSequence += 1
        toastTimer.restart()
    }

    function fitWindow(viewerMode) {
        if (isMaximized || visibility === Window.Minimized || visibility === Window.Hidden)
            return
        const maximumWidth = Math.max(440, availableWidth - 24)
        const maximumHeight = Math.max(480, availableHeight - 24)
        const targetWidth = Math.min(viewerMode ? 472 : 796, maximumWidth)
        const targetHeight = Math.min(viewerMode ? 848 : 560, maximumHeight)
        width = targetWidth
        height = targetHeight
        x = Math.max(0, Math.round((availableWidth - width) / 2))
        y = Math.max(0, Math.round((availableHeight - height) / 2))
    }

    function toggleMaximized() {
        if (viewing && viewer.frameSize.width > 0) {
            hotkey.zoomViewer()
            return
        }
        if (visibility === Window.Maximized || visibility === Window.FullScreen)
            showNormal()
        else
            showMaximized()
    }

    function closeWindow() {
        if (hotkey.trayAvailable)
            hide()
        else
            hotkey.quitApplication()
    }

    function toggleViewer() {
        if (mirror.connected) {
            if (visibility === Window.Hidden || visibility === Window.Minimized) {
                showNormal()
                raise()
                requestActivate()
            } else {
                hide()
            }
            return
        }
        if (direct.running && !direct.paused && direct.frameReady)
            direct.toggleDirect()
    }

    function disconnectAndUseDirect() {
        mirror.disconnectSession()
        setupOpen = true
        setupView.showDirectAdd()
    }

    function updateAspect() {
        hotkey.setViewerFrame(viewing ? viewer.frameSize : Qt.size(0, 0),
                              viewerHeader.height + viewer.navigationHeight)
    }

    onViewingChanged: {
        fitWindow(viewing)
        Qt.callLater(updateAspect)
    }

    Component.onCompleted: fitWindow(false)

    component TitleButton: Rectangle {
        id: titleButton
        property string icon: "minimize"
        property bool danger: false
        property bool showText: false
        property string label: ""
        signal activated()

        width: showText ? Math.max(44, titleButtonText.implicitWidth + 20) : 30
        height: 30
        radius: 8
        color: mouse.pressed ? "#1CFFFFFF"
               : (mouse.containsMouse ? (root.viewing ? "#14FFFFFF" : "#0F12151C") : "transparent")
        scale: mouse.pressed ? 0.94 : 1
        Behavior on color { ColorAnimation { duration: 140 } }
        Behavior on scale {
            NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
        }

        ViewerGlyph {
            id: titleGlyph
            visible: !titleButton.showText
            anchors.centerIn: parent
            width: 18
            height: 15
            icon: titleButton.icon
            glyphColor: titleButton.danger
                         ? (root.viewing ? "#F08A82" : "#C2352C")
                         : (root.viewing ? "#C5CCD8" : "#4E5563")
            glyphWidth: 1.5
        }

        Text {
            id: titleButtonText
            visible: titleButton.showText
            anchors.centerIn: parent
            text: titleButton.label
            color: titleButton.danger
                   ? (root.viewing ? "#F08A82" : "#C2352C")
                   : (root.viewing ? "#C5CCD8" : "#4E5563")
            font.pixelSize: 11
            font.weight: Font.Medium
        }

        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: titleButton.activated()
        }
    }

    Timer {
        id: toastTimer
        interval: 6500
        repeat: false
        onTriggered: {
            root.toastText = ""
            root.toastError = false
        }
    }

    Timer {
        interval: 1200
        repeat: false
        running: !root.packageCheck
        onTriggered: {
            direct.refreshDevices()
            app.tryAutoConnect()
        }
    }

    onClosing: function(close) {
        if (hotkey.trayAvailable) {
            close.accepted = false
            hide()
        }
    }

    Connections {
        target: app
        function onNoticeChanged() {
            if (app.notice.length > 0)
                root.showToast(app.notice, app.noticeIsError)
        }
    }

    Dialog {
        id: directConsent
        objectName: "directConsent"
        width: Math.min(360, root.width - 24)
        anchors.centerIn: parent
        modal: true
        closePolicy: Popup.NoAutoClose
        readonly property string ticket: direct.bridgeRequest
        title: ticket === "waiting" ? "等待手机确认 ADB 直控" : "上次的手机请求恢复 ADB 直控"

        component ConsentButton: CpButton {
            id: decision
            required property bool allow
            property string pressedTicket: ""

            function submit(request) {
                if (!request || request !== directConsent.ticket || !directConsent.opened
                        || !visible || !enabled || !root.visible || root.visibility === Window.Minimized
                        || (allow && request === "waiting"))
                    return
                directConsent.cancelPress()
                direct.answerDirect(request, allow)
            }

            // Accessible activation is one atomic action, with no physical
            // press or release. Never use the current ID as a click fallback.
            Accessible.name: text
            Accessible.onPressAction: decision.submit(directConsent.ticket)

            // clicked is delivered on release. Never retarget a held mouse
            // button or space bar when the next poll replaces the request.
            Keys.onPressed: function(event) {
                if (event.isAutoRepeat)
                    event.accepted = true
            }
            Keys.onReleased: function(event) {
                if (event.isAutoRepeat)
                    event.accepted = true
            }
            onPressed: pressedTicket = directConsent.ticket
            onCanceled: pressedTicket = ""
            onClicked: {
                const request = pressedTicket
                pressedTicket = ""
                submit(request)
            }
        }

        function cancelPress() {
            declineButton.pressedTicket = ""
            allowButton.pressedTicket = ""
        }

        contentItem: RowLayout {
            ConsentButton {
                id: declineButton
                objectName: "declineDirect"
                allow: false
                text: directConsent.ticket === "waiting" ? "取消请求" : "拒绝"
            }
            ConsentButton {
                id: allowButton
                objectName: "allowDirect"
                allow: true
                visible: directConsent.ticket !== "waiting"
                text: "允许直控"
                primary: true
            }
        }
        onAboutToHide: cancelPress()
        onTicketChanged: {
            cancelPress()
            if (!ticket) {
                close()
                return
            }
            if (!root.visible || root.visibility === Window.Minimized)
                root.showNormal()
            root.raise()
            open()
        }
    }

    onVisibilityChanged: function(visibility) {
        if (visibility === Window.Hidden || visibility === Window.Minimized)
            directConsent.cancelPress()
    }

    Connections {
        target: direct
        function onMessage(text) {
            if (text && text.length > 0)
                root.showToast(text)
        }
    }

    Connections {
        target: hotkey
        function onViewerToggleRequested() {
            root.toggleViewer()
        }
    }

    Connections {
        target: mirror
        function onNearbyRequestChanged() {
            if (mirror.nearbyRequest.id) {
                root.setupOpen = true
                if (!root.visible || root.visibility === Window.Minimized)
                    root.showNormal()
                root.raise()
                root.requestActivate()
            }
        }
        function onStateChanged() {
            if (mirror.state === "disconnected") {
                root.setupOpen = true
                root.wasConnected = false
            } else if (mirror.state === "waiting" || mirror.state === "connecting"
                       || mirror.state === "recovering") {
                root.setupOpen = true
            }
        }
        function onControlStatusChanged() {
            if (mirror.connected && !root.wasConnected) {
                if (!root.visible || root.visibility === Window.Minimized)
                    root.showNormal()
                root.wasConnected = true
                root.setupOpen = false
            } else if (!mirror.connected) {
                root.wasConnected = false
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: root.isMaximized ? 0 : 18
        color: root.viewing ? "#0A0B0E" : "#F6F7FA"
        border.width: root.isMaximized ? 0 : 1
        border.color: root.viewing ? "#1FFFFFFF" : "#2412151C"
        clip: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            Rectangle {
                Layout.fillWidth: true
                id: viewerHeader
                Layout.preferredHeight: 48
                Layout.maximumHeight: 48
                color: root.viewing ? "#101217" : "#F6F7FA"

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: root.viewing ? "#14FFFFFF" : "#1312151C"
                }

                MouseArea {
                    anchors.fill: parent
                    onPressed: {
                        if (!root.isMaximized)
                            root.startSystemMove()
                    }
                    onDoubleClicked: root.toggleMaximized()
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: root.viewing ? 6 : 16
                    anchors.rightMargin: root.viewing ? 6 : 10
                    spacing: root.viewing ? 3 : 8
                    z: 2

                    Item {
                        visible: !root.viewing || root.width >= 325
                        Layout.preferredWidth: 24
                        Layout.preferredHeight: 24

                        // Scheme B: Dual-Plane Mirror app mark
                        Rectangle {
                            anchors.fill: parent
                            radius: 6
                            gradient: Gradient {
                                GradientStop { position: 0.0; color: root.viewing ? "#252A36" : "#FFFFFF" }
                                GradientStop { position: 1.0; color: root.viewing ? "#14171F" : "#E4E8F0" }
                            }
                            border.width: 1
                            border.color: root.viewing ? "#26FFFFFF" : "#1F12151C"
                        }

                        // Rear PC monitor plane
                        Rectangle {
                            x: 7.5
                            y: 5.5
                            width: 12.5
                            height: 9.5
                            radius: 2
                            gradient: Gradient {
                                GradientStop { position: 0.0; color: root.viewing ? "#3A4252" : "#262B37" }
                                GradientStop { position: 1.0; color: root.viewing ? "#232833" : "#10131A" }
                            }
                            border.width: root.viewing ? 1 : 0
                            border.color: "#2EFFFFFF"

                            Rectangle {
                                x: 4.5
                                y: 3.7
                                width: 2.2
                                height: 0.8
                                radius: 0.4
                                color: "#4DFFFFFF"
                            }

                            Rectangle {
                                x: 7.6
                                y: 3.0
                                width: 2.6
                                height: 2.6
                                radius: 1.3
                                color: "#C5973D"
                            }
                        }

                        // Subtle stand bar
                        Rectangle {
                            x: 11.8
                            y: 16.0
                            width: 4.6
                            height: 0.9
                            radius: 0.45
                            color: root.viewing ? "#4DFFFFFF" : "#3812151C"
                        }

                        // Front frosted platinum phone plane
                        Rectangle {
                            x: 4.0
                            y: 6.8
                            width: 7.6
                            height: 12.0
                            radius: 2
                            gradient: Gradient {
                                GradientStop { position: 0.0; color: "#FFFFFF" }
                                GradientStop { position: 1.0; color: "#DCE2EC" }
                            }
                            border.width: 1
                            border.color: "#3312151C"

                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: 1.5
                                width: 2.6
                                height: 0.8
                                radius: 0.4
                                color: "#3612151C"
                            }
                        }
                    }

                    Text {
                        visible: !root.viewing || root.width >= 500
                        Layout.maximumWidth: 100
                        text: "ClearPhone"
                        color: root.viewing ? "#F3F4F6" : "#12151C"
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }

                    Text {
                        visible: !root.compactHeader
                        text: app.version
                        color: root.viewing ? "#858D9C" : "#848B99"
                        font.family: "Consolas"
                        font.pixelSize: 10
                    }

                    Rectangle {
                        Layout.preferredHeight: 24
                        visible: !root.viewing || root.width >= 420
                        Layout.preferredWidth: statusRow.implicitWidth + 18
                        radius: 12
                        color: root.viewing ? "#14FFFFFF" : "#E6E9F0"
                        border.width: 1
                        border.color: root.viewing ? "#14FFFFFF" : "#1212151C"

                        Row {
                            id: statusRow
                            anchors.centerIn: parent
                            spacing: 6

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 6
                                height: 6
                                radius: 3
                                color: root.statusColor
                            }

                            Text {
                                text: root.stateText
                                color: root.viewing ? "#CBD1DB" : "#4E5563"
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                            }

                            Text {
                                visible: root.viewing && mirror.videoLive && !root.compactHeader
                                text: mirror.displayFps + " fps"
                                color: root.viewing ? "#8992A2" : "#848B99"
                                font.family: "Consolas"
                                font.pixelSize: 11
                            }
                        }
                    }

                    Item { Layout.fillWidth: true; Layout.minimumWidth: 0 }

                    TitleButton {
                        visible: root.viewing && mirror.grantRequired
                        showText: true
                        label: root.compactHeader ? "直控" : "改用直控"
                        onActivated: root.disconnectAndUseDirect()
                    }

                    TitleButton {
                        visible: root.viewing
                        showText: true
                        label: root.width < 225 ? "设置" : "控制台"
                        onActivated: root.setupOpen = true
                    }

                    TitleButton {
                        visible: root.viewing
                        showText: true
                        label: "断开"
                        danger: true
                        onActivated: mirror.disconnectSession()
                    }

                    TitleButton {
                        visible: !root.viewing || root.width >= 225
                        icon: root.isMaximized ? "restore" : "maximize"
                        onActivated: root.toggleMaximized()
                    }

                    TitleButton {
                        visible: !root.viewing || root.width >= 195
                        icon: "minimize"
                        onActivated: root.showMinimized()
                    }

                    TitleButton {
                        visible: !root.viewing || root.width >= 310
                        icon: "tray"
                        onActivated: root.closeWindow()
                    }

                    TitleButton {
                        visible: !root.viewing || root.width >= 280
                        icon: "close"
                        onActivated: hotkey.quitApplication()
                    }
                }
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: root.viewing ? 1 : 0

                SetupView {
                    id: setupView
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    onToastRequested: function(message, error) {
                        root.showToast(message, error)
                    }
                    onViewerRequested: root.setupOpen = false
                }

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    VideoFrame {
                        id: viewer
                        onFrameSizeChanged: Qt.callLater(root.updateAspect)
                        anchors.fill: parent
                    }
                }
            }
        }

        Rectangle {
            z: 90
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 16
            visible: root.toastText.length > 0
            width: Math.min(parent.width - 28, toastLabel.implicitWidth + 30)
            height: 36
            radius: 18
            color: root.toastError ? "#F3C2352C" : "#F0121419"
            border.width: 1
            border.color: root.toastError ? "#47C2352C" : "#20FFFFFF"

            Text {
                id: toastLabel
                anchors.centerIn: parent
                width: Math.min(implicitWidth, parent.parent.width - 64)
                text: root.toastText
                color: "#FFFFFF"
                font.pixelSize: 12
                elide: Text.ElideRight
            }

            MouseArea {
                anchors.fill: parent
                onClicked: root.toastText = ""
            }
        }

        MouseArea {
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 5
            z: 100
            enabled: !root.isMaximized
            cursorShape: Qt.SizeHorCursor
            onPressed: root.startSystemResize(Qt.LeftEdge)
        }

        MouseArea {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 5
            z: 100
            enabled: !root.isMaximized
            cursorShape: Qt.SizeHorCursor
            onPressed: root.startSystemResize(Qt.RightEdge)
        }

        MouseArea {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 5
            z: 100
            enabled: !root.isMaximized
            cursorShape: Qt.SizeVerCursor
            onPressed: root.startSystemResize(Qt.BottomEdge)
        }

        MouseArea {
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            width: 12
            height: 12
            z: 101
            enabled: !root.isMaximized
            cursorShape: Qt.SizeBDiagCursor
            onPressed: root.startSystemResize(Qt.LeftEdge | Qt.BottomEdge)
        }

        MouseArea {
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            width: 12
            height: 12
            z: 101
            enabled: !root.isMaximized
            cursorShape: Qt.SizeFDiagCursor
            onPressed: root.startSystemResize(Qt.RightEdge | Qt.BottomEdge)
        }
    }

    DirectDock {}
}
