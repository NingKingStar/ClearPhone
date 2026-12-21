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

    width: Math.min(460, Math.max(400, availableWidth - 24))
    height: Math.min(760, Math.max(520, availableHeight - 24))
    minimumWidth: 400
    minimumHeight: 520
    visible: true
    color: "transparent"
    title: "ClearPhone 轻投屏"
    flags: Qt.Window | Qt.FramelessWindowHint

    property bool setupOpen: !mirror.connected
    property string linkMode: "direct"
    property string lanMode: "scan"
    property string directMode: "wireless"
    property bool addingDevice: false
    property bool rememberDevice: true
    property bool autoConnectDevice: false
    property bool trustNearby: false
    property string selectedProfileId: ""
    property var selectedProfile: ({})
    property var deviceChoices: []
    property int selectedDeviceIndex: -1
    property string selectedDeviceSerial: ""
    property var interfaceChoices: []
    property int selectedInterfaceIndex: 0
    property string pairEndpoint: ""
    property string mainEndpoint: ""
    property string phonePairCode: ""
    property string toastText: ""
    property bool toastError: false
    property int toastSequence: 0
    property double clockTick: Date.now()
    property bool minimizedForDirect: false

    readonly property bool directActive: direct.running || direct.paused
    readonly property bool setupVisible: !mirror.connected || setupOpen
    readonly property var nearbyInfo: {
        const request = mirror.nearbyRequest
        if (!request || Object.keys(request).length === 0) {
            return ({
                id: "",
                name: "",
                peer: "",
                check: "",
                canRemember: false
            })
        }
        return request
    }

    function showToast(message, error) {
        if (!message || message.length === 0)
            return
        root.toastText = message
        root.toastError = error === true
        root.toastSequence += 1
        toastTimer.restart()
    }

    function profileById(id) {
        const profiles = app.profiles
        for (let index = 0; index < profiles.length; ++index) {
            if (profiles[index].id === id)
                return profiles[index]
        }
        return ({})
    }

    function syncProfiles() {
        const profiles = app.profiles
        if (profiles.length === 0) {
            root.selectedProfileId = ""
            root.selectedProfile = ({})
            return
        }
        let found = false
        for (let index = 0; index < profiles.length; ++index) {
            if (profiles[index].id === root.selectedProfileId) {
                found = true
                root.selectedProfile = profiles[index]
                break
            }
        }
        if (!found) {
            root.selectedProfileId = profiles[0].id
            root.selectedProfile = profiles[0]
        }
    }

    function refreshDeviceChoices() {
        const devices = direct.devices
        const choices = []
        for (let index = 0; index < devices.length; ++index) {
            const device = devices[index]
            if (device.state !== "device" || device.mode !== root.directMode)
                continue
            let label = device.model && device.model.length > 0 ? device.model : "Android 设备"
            label += root.directMode === "wireless" ? " · 同网无线" : " · USB"
            if (devices.length > 1)
                label += " · " + String(device.serial).slice(-10)
            choices.push({
                serial: device.serial,
                label: label,
                mode: device.mode,
                model: device.model
            })
        }
        let selected = -1
        for (let index = 0; index < choices.length; ++index) {
            if (choices[index].serial === root.selectedDeviceSerial)
                selected = index
        }
        if (selected < 0 && choices.length === 1)
            selected = 0
        root.deviceChoices = choices
        root.selectedDeviceIndex = selected
        root.selectedDeviceSerial = selected >= 0 ? choices[selected].serial : ""
    }

    function selectDevice(index) {
        root.selectedDeviceIndex = index
        root.selectedDeviceSerial = index >= 0 && index < root.deviceChoices.length
            ? root.deviceChoices[index].serial : ""
    }

    function syncInterfaces() {
        const source = app.interfaces
        const choices = []
        let selected = -1
        for (let index = 0; index < source.length; ++index) {
            choices.push(source[index])
            if (source[index].address === app.selectedInterface)
                selected = index
        }
        if (selected < 0 && choices.length > 0)
            selected = 0
        root.interfaceChoices = choices
        root.selectedInterfaceIndex = selected
    }

    function selectInterface(index) {
        root.selectedInterfaceIndex = index
        if (index >= 0 && index < root.interfaceChoices.length)
            app.selectedInterface = root.interfaceChoices[index].address
    }

    function settingIndex(setting) {
        const values = ["auto", "native", "4k", "2k", "1080p", "720p"]
        return Math.max(0, values.indexOf(setting))
    }

    function fpsIndex(fps) {
        return fps === 120 ? 0 : (fps === 30 ? 2 : 1)
    }

    function optionIndex(option) {
        return option === "ALT" ? 1 : (option === "ALT_SHIFT" ? 2 : 0)
    }

    function expiresText() {
        if (mirror.expiresAt <= 0)
            return ""
        const seconds = Math.max(0, Math.ceil((mirror.expiresAt - root.clockTick) / 1000))
        return "本机配对码在 " + seconds + " 秒后失效"
    }

    function startDirectControl() {
        const resolutions = ["native", "4k", "2k", "1080p", "720p"]
        const fpsValues = [120, 60, 30]
        const audios = ["phone", "pc"]
        if (root.selectedDeviceSerial.length === 0) {
            root.showToast("请选择一台已授权的设备。", true)
            return
        }
        const started = app.startDirect({
            serial: root.selectedDeviceSerial,
            mode: root.directMode,
            res: resolutions[directRes.currentIndex],
            fps: fpsValues[directFps.currentIndex],
            audio: audios[directAudio.currentIndex],
            remember: root.rememberDevice,
            auto: root.rememberDevice && root.autoConnectDevice
        })
        if (started) {
            root.addingDevice = false
            root.rememberDevice = false
            root.autoConnectDevice = false
        }
    }

    function pairWireless() {
        const endpoint = root.pairEndpoint.trim()
        if (endpoint.length === 0 || wirelessCode.text.length !== 6) {
            root.showToast("请输入临时配对 IP:端口和 6 位配对码。", true)
            return
        }
        if (direct.wirelessPair(endpoint, wirelessCode.text)) {
            wirelessCode.text = ""
            root.showToast("系统配对请求已发送，请留意手机确认。")
        } else {
            root.showToast(direct.error.length > 0 ? direct.error : direct.notice, true)
        }
    }

    function connectWireless() {
        const endpoint = root.mainEndpoint.trim()
        if (endpoint.length === 0) {
            root.showToast("请输入无线调试主页面的 IP:端口。", true)
            return
        }
        if (direct.wirelessConnect(endpoint))
            root.showToast("无线调试设备已连接。")
        else
            root.showToast(direct.error.length > 0 ? direct.error : direct.notice, true)
    }

    function startNearby() {
        if (root.selectedInterfaceIndex < 0
                || root.selectedInterfaceIndex >= root.interfaceChoices.length) {
            root.showToast("没有找到可用的专用 IPv4 网卡。", true)
            return
        }
        const address = root.interfaceChoices[root.selectedInterfaceIndex].address
        if (!app.startReverse(address, true))
            root.showToast(app.notice, true)
    }

    function connectByPhoneCode() {
        if (phonePairField.text.trim().length === 0) {
            root.showToast("请粘贴手机显示的完整 CP02 配对码。", true)
            return
        }
        if (app.connectPhone(phonePairField.text)) {
            phonePairField.text = ""
            root.setupOpen = false
        } else {
            root.showToast(app.notice, true)
        }
    }

    function disconnectAndUseDirect() {
        mirror.disconnectSession()
        root.linkMode = "direct"
        root.setupOpen = true
        root.addingDevice = true
    }

    function handleProfileActivated(index) {
        const profiles = app.profiles
        if (index < 0 || index >= profiles.length)
            return
        root.selectedProfileId = profiles[index].id
        root.selectedProfile = profiles[index]
    }

    function connectSelectedProfile() {
        const profile = root.selectedProfile
        if (!profile || !profile.id)
            return
        if (profile.mode === "lan") {
            root.linkMode = "lan"
            root.lanMode = "scan"
            root.addingDevice = false
            return
        }
        if (!app.connectProfile(profile.id))
            root.showToast(app.notice, true)
    }

    Component.onCompleted: {
        root.x = Math.max(0, Math.round((root.availableWidth - root.width) / 2))
        root.y = Math.max(0, Math.round((root.availableHeight - root.height) / 2))
        root.syncProfiles()
        root.syncInterfaces()
        root.refreshDeviceChoices()
    }

    Connections {
        target: app
        function onProfilesChanged() { root.syncProfiles() }
        function onInterfacesChanged() { root.syncInterfaces() }
        function onNoticeChanged() {
            if (app.notice.length > 0)
                root.showToast(app.notice, app.noticeIsError)
        }
    }

    Connections {
        target: direct
        function onDevicesChanged() { root.refreshDeviceChoices() }
        function onFirstFrame() {
            if (root.visible && !mirror.connected) {
                root.minimizedForDirect = true
                root.showMinimized()
            }
        }
        function onViewEnded() {
            if (root.minimizedForDirect) {
                root.minimizedForDirect = false
                root.showNormal()
            }
        }
        function onMessage(text) {
            if (text && text.length > 0)
                root.showToast(text)
        }
    }

    Connections {
        target: mirror
        function onStateChanged() {
            if (mirror.state === "disconnected") {
                root.setupOpen = true
                root.trustNearby = false
            } else if (mirror.state === "waiting" || mirror.state === "connecting"
                       || mirror.state === "recovering") {
                root.setupOpen = true
            }
        }
        function onControlStatusChanged() {
            if (mirror.connected)
                root.setupOpen = false
        }
        function onNearbyRequestChanged() {
            root.trustNearby = false
        }
    }

    Timer {
        id: toastTimer
        interval: 7000
        repeat: false
        onTriggered: {
            root.toastText = ""
            root.toastError = false
        }
    }

    Timer {
        id: clockTimer
        interval: 1000
        repeat: true
        running: mirror.state === "waiting" && mirror.pairCode.length > 0
        onTriggered: root.clockTick = Date.now()
    }

    Timer {
        interval: 1200
        repeat: false
        running: true
        onTriggered: {
            direct.refreshDevices()
            app.tryAutoConnect()
        }
    }

    onClosing: function(close) {
        if (hotkey.trayAvailable) {
            close.accepted = false
            root.hide()
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: 16
        color: "#f5f4f0"
        border.width: 1
        border.color: "#d5d1c9"

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 54
                color: "transparent"

                MouseArea {
                    anchors.fill: parent
                    onPressed: root.startSystemMove()
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 10
                    spacing: 9
                    z: 1

                    Rectangle {
                        Layout.preferredWidth: 30
                        Layout.preferredHeight: 30
                        radius: 9
                        color: "#173c2c"
                        Text {
                            anchors.centerIn: parent
                            text: "轻"
                            color: "#ffffff"
                            font.pixelSize: 14
                            font.weight: Font.Bold
                        }
                    }
                    Text {
                        text: "轻投屏"
                        color: "#1c1c1c"
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                    }
                    Text {
                        text: app.version
                        color: "#8c8983"
                        font.pixelSize: 10
                    }
                    Rectangle {
                        Layout.preferredWidth: 8
                        Layout.preferredHeight: 8
                        radius: 4
                        color: (mirror.paused || direct.paused) ? "#d49a40"
                               : ((mirror.connected || direct.running) ? "#2a9d60" : "#bebbb5")
                    }
                    Text {
                        text: (mirror.paused || direct.paused) ? "已暂停"
                              : ((mirror.connected || direct.running) ? "已连接" : "未连接")
                        color: "#66635e"
                        font.pixelSize: 11
                    }
                    Item { Layout.fillWidth: true }
                    CpButton {
                        Layout.preferredWidth: 32
                        Layout.preferredHeight: 30
                        text: "—"
                        quiet: true
                        onClicked: root.showMinimized()
                    }
                    CpButton {
                        Layout.preferredWidth: 32
                        Layout.preferredHeight: 30
                        text: "▱"
                        quiet: true
                        enabled: hotkey.trayAvailable
                        onClicked: root.hide()
                    }
                    CpButton {
                        Layout.preferredWidth: 32
                        Layout.preferredHeight: 30
                        text: "×"
                        quiet: true
                        onClicked: hotkey.quitApplication()
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                color: "#e2dfd8"
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: root.setupVisible ? 0 : 1

                Item {
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        anchors.topMargin: 12
                        anchors.bottomMargin: 8
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            visible: !mirror.connected && !root.directActive

                            CpButton {
                                Layout.fillWidth: true
                                text: "手机直控"
                                primary: root.linkMode === "direct"
                                quiet: root.linkMode !== "direct"
                                onClicked: {
                                    root.linkMode = "direct"
                                    root.setupOpen = true
                                }
                            }
                            CpButton {
                                Layout.fillWidth: true
                                text: "局域网投屏"
                                primary: root.linkMode === "lan"
                                quiet: root.linkMode !== "lan"
                                onClicked: {
                                    root.linkMode = "lan"
                                    root.setupOpen = true
                                    app.refreshInterfaces()
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            visible: root.nearbyInfo.check.length > 0
                            Layout.preferredHeight: visible ? nearbyApproval.implicitHeight + 28 : 0
                            radius: 13
                            color: "#fff8e8"
                            border.width: 1
                            border.color: "#e2c990"

                            ColumnLayout {
                                id: nearbyApproval
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 8

                                Text {
                                    Layout.fillWidth: true
                                    text: root.nearbyInfo.name + " · " + root.nearbyInfo.peer
                                    color: "#3f321f"
                                    font.pixelSize: 15
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: "仅在手机显示相同确认标识时允许连接。"
                                    color: "#6a5738"
                                    font.pixelSize: 12
                                    wrapMode: Text.WordWrap
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: root.nearbyInfo.check
                                    color: "#463213"
                                    font.family: "Consolas"
                                    font.pixelSize: 17
                                    font.weight: Font.DemiBold
                                    font.letterSpacing: 1.2
                                    horizontalAlignment: Text.AlignHCenter
                                }
                                CpCheck {
                                    Layout.fillWidth: true
                                    visible: root.nearbyInfo.canRemember === true
                                    text: "记住手机，下次等待连接时自动允许"
                                    checked: root.trustNearby
                                    onToggled: root.trustNearby = checked
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    CpButton {
                                        Layout.fillWidth: true
                                        text: "拒绝"
                                        onClicked: app.answerNearby(
                                            root.nearbyInfo.id, false, false)
                                    }
                                    CpButton {
                                        Layout.fillWidth: true
                                        text: "允许连接"
                                        primary: true
                                        onClicked: app.answerNearby(
                                            root.nearbyInfo.id, true, root.trustNearby)
                                    }
                                }
                            }
                        }

                        ScrollView {
                            id: setupScroll
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            contentWidth: availableWidth
                            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                            ScrollBar.vertical.policy: ScrollBar.AsNeeded

                            ColumnLayout {
                                width: setupScroll.availableWidth
                                spacing: 11

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    visible: root.linkMode === "direct"
                                    spacing: 10

                                    RowLayout {
                                        Layout.fillWidth: true
                                        SectionTitle {
                                            Layout.fillWidth: true
                                            text: "手机直控"
                                        }
                                        CpButton {
                                            text: "刷新设备"
                                            quiet: true
                                            onClicked: direct.refreshDevices()
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        visible: root.directActive
                                        radius: 13
                                        color: "#ffffff"
                                        border.width: 1
                                        border.color: "#dcd9d2"
                                        implicitHeight: activeColumn.implicitHeight + 28

                                        ColumnLayout {
                                            id: activeColumn
                                            anchors.fill: parent
                                            anchors.margins: 14
                                            spacing: 9

                                            Text {
                                                Layout.fillWidth: true
                                                text: direct.paused ? "直控已暂停" : "直控窗口已打开"
                                                color: "#232220"
                                                font.pixelSize: 16
                                                font.weight: Font.DemiBold
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                text: direct.error.length > 0 ? direct.error
                                                      : (direct.notice.length > 0 ? direct.notice
                                                         : "点按、拖动和长按由手机直接识别。")
                                                color: direct.error.length > 0 ? "#99362d" : "#66635e"
                                                font.pixelSize: 12
                                                wrapMode: Text.WordWrap
                                            }
                                            Text {
                                                visible: direct.running
                                                text: "当前显示 " + direct.actualFps + " 帧/秒"
                                                color: "#74716b"
                                                font.pixelSize: 11
                                            }
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                CpButton {
                                                    Layout.fillWidth: true
                                                    text: "回到直控窗口"
                                                    enabled: direct.frameReady
                                                    onClicked: direct.bringDirect()
                                                }
                                                CpButton {
                                                    Layout.fillWidth: true
                                                    text: "恢复连接"
                                                    visible: direct.canRetry
                                                    onClicked: direct.retry()
                                                }
                                                CpButton {
                                                    Layout.fillWidth: true
                                                    text: "结束直控"
                                                    danger: true
                                                    onClicked: direct.stop()
                                                }
                                            }
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        visible: !root.directActive && !root.addingDevice
                                                 && app.profiles.length > 0
                                        radius: 13
                                        color: "#ffffff"
                                        border.width: 1
                                        border.color: "#dcd9d2"
                                        implicitHeight: savedColumn.implicitHeight + 28

                                        ColumnLayout {
                                            id: savedColumn
                                            anchors.fill: parent
                                            anchors.margins: 14
                                            spacing: 9

                                            RowLayout {
                                                Layout.fillWidth: true
                                                Text {
                                                    Layout.fillWidth: true
                                                    text: "我的设备"
                                                    color: "#242321"
                                                    font.pixelSize: 15
                                                    font.weight: Font.DemiBold
                                                }
                                                CpButton {
                                                    text: "＋ 添加设备"
                                                    quiet: true
                                                    onClicked: root.addingDevice = true
                                                }
                                            }
                                            CpCombo {
                                                Layout.fillWidth: true
                                                model: app.profiles
                                                textRole: "label"
                                                currentIndex: {
                                                    const profiles = app.profiles
                                                    for (let index = 0; index < profiles.length; ++index) {
                                                        if (profiles[index].id === root.selectedProfileId)
                                                            return index
                                                    }
                                                    return profiles.length > 0 ? 0 : -1
                                                }
                                                onActivated: function(index) {
                                                    root.handleProfileActivated(index)
                                                }
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                text: root.selectedProfile.detail || ""
                                                color: "#6f6c66"
                                                font.pixelSize: 12
                                                wrapMode: Text.WordWrap
                                            }
                                            CpCheck {
                                                visible: root.selectedProfile.mode !== "lan"
                                                text: "启动时自动连接"
                                                checked: root.selectedProfile.auto === true
                                                onToggled: {
                                                    if (root.selectedProfile.id)
                                                        app.setProfileAutomatic(
                                                            root.selectedProfile.id, checked)
                                                }
                                            }
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                CpButton {
                                                    Layout.fillWidth: true
                                                    text: root.selectedProfile.mode === "lan"
                                                          ? "切换到局域网" : "连接"
                                                    primary: true
                                                    onClicked: root.connectSelectedProfile()
                                                }
                                                CpButton {
                                                    text: "忘记"
                                                    danger: true
                                                    onClicked: {
                                                        if (root.selectedProfile.id)
                                                            app.forgetProfile(root.selectedProfile.id)
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        visible: !root.directActive
                                                 && (root.addingDevice || app.profiles.length === 0)
                                        spacing: 10

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            visible: app.profiles.length > 0

                                            CpButton {
                                                Layout.fillWidth: true
                                                text: "同网无线"
                                                primary: root.directMode === "wireless"
                                                quiet: root.directMode !== "wireless"
                                                onClicked: {
                                                    root.directMode = "wireless"
                                                    root.refreshDeviceChoices()
                                                }
                                            }
                                            CpButton {
                                                Layout.fillWidth: true
                                                text: "USB 备用"
                                                primary: root.directMode === "usb"
                                                quiet: root.directMode !== "usb"
                                                onClicked: {
                                                    root.directMode = "usb"
                                                    root.refreshDeviceChoices()
                                                }
                                            }
                                            CpButton {
                                                text: "收起"
                                                quiet: true
                                                onClicked: root.addingDevice = false
                                            }
                                        }

                                        Rectangle {
                                            Layout.fillWidth: true
                                            radius: 13
                                            color: "#ffffff"
                                            border.width: 1
                                            border.color: "#dcd9d2"
                                            implicitHeight: directForm.implicitHeight + 28

                                            ColumnLayout {
                                                id: directForm
                                                anchors.fill: parent
                                                anchors.margins: 14
                                                spacing: 10

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    SectionTitle {
                                                        Layout.fillWidth: true
                                                        text: "连接参数"
                                                    }
                                                    CpButton {
                                                        text: "刷新"
                                                        quiet: true
                                                        onClicked: direct.refreshDevices()
                                                    }
                                                }

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 10
                                                    Text {
                                                        Layout.preferredWidth: 72
                                                        text: "设备"
                                                        color: "#55524d"
                                                        font.pixelSize: 12
                                                    }
                                                    CpCombo {
                                                        Layout.fillWidth: true
                                                        model: root.deviceChoices
                                                        textRole: "label"
                                                        currentIndex: root.selectedDeviceIndex
                                                        onActivated: function(index) {
                                                            root.selectDevice(index)
                                                        }
                                                    }
                                                }

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 10
                                                    Text {
                                                        Layout.preferredWidth: 72
                                                        text: "画质"
                                                        color: "#55524d"
                                                        font.pixelSize: 12
                                                    }
                                                    CpCombo {
                                                        id: directRes
                                                        Layout.fillWidth: true
                                                        model: [
                                                            { text: "原生" },
                                                            { text: "4K" },
                                                            { text: "2K" },
                                                            { text: "1080p" },
                                                            { text: "720p" }
                                                        ]
                                                        textRole: "text"
                                                        currentIndex: 3
                                                    }
                                                }

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 10
                                                    Text {
                                                        Layout.preferredWidth: 72
                                                        text: "帧率上限"
                                                        color: "#55524d"
                                                        font.pixelSize: 12
                                                    }
                                                    CpCombo {
                                                        id: directFps
                                                        Layout.fillWidth: true
                                                        model: ["120 帧", "60 帧", "30 帧"]
                                                        currentIndex: 1
                                                    }
                                                }

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 10
                                                    Text {
                                                        Layout.preferredWidth: 72
                                                        text: "声音播放"
                                                        color: "#55524d"
                                                        font.pixelSize: 12
                                                    }
                                                    CpCombo {
                                                        id: directAudio
                                                        Layout.fillWidth: true
                                                        model: ["手机", "电脑"]
                                                        currentIndex: 0
                                                    }
                                                }

                                                CpCheck {
                                                    Layout.fillWidth: true
                                                    text: "记住此设备"
                                                    checked: root.rememberDevice
                                                    onToggled: {
                                                        root.rememberDevice = checked
                                                        if (!checked)
                                                            root.autoConnectDevice = false
                                                    }
                                                }
                                                CpCheck {
                                                    Layout.fillWidth: true
                                                    enabled: root.rememberDevice
                                                    text: "启动时自动连接"
                                                    checked: root.autoConnectDevice
                                                    onToggled: root.autoConnectDevice = checked
                                                }
                                                CpButton {
                                                    Layout.fillWidth: true
                                                    text: "开始直控"
                                                    primary: true
                                                    enabled: direct.available
                                                             && root.selectedDeviceSerial.length > 0
                                                    onClicked: root.startDirectControl()
                                                }
                                                Text {
                                                    Layout.fillWidth: true
                                                    text: direct.error.length > 0 ? direct.error
                                                          : (direct.notice.length > 0 ? direct.notice
                                                             : "正在查找已授权的设备…")
                                                    color: direct.error.length > 0 ? "#99362d" : "#74716b"
                                                    font.pixelSize: 12
                                                    wrapMode: Text.WordWrap
                                                }
                                            }
                                        }

                                        Rectangle {
                                            Layout.fillWidth: true
                                            visible: root.directMode === "wireless"
                                            radius: 13
                                            color: "#ffffff"
                                            border.width: 1
                                            border.color: "#dcd9d2"
                                            implicitHeight: wirelessColumn.implicitHeight + 28

                                            ColumnLayout {
                                                id: wirelessColumn
                                                anchors.fill: parent
                                                anchors.margins: 14
                                                spacing: 8

                                                SectionTitle {
                                                    Layout.fillWidth: true
                                                    text: "首次配对或手动连接"
                                                }
                                                Text {
                                                    Layout.fillWidth: true
                                                    text: "Android 12+：在手机「开发者选项 → 无线调试」选择“使用配对码配对”。"
                                                    color: "#6b6862"
                                                    font.pixelSize: 12
                                                    wrapMode: Text.WordWrap
                                                }
                                                CpField {
                                                    Layout.fillWidth: true
                                                    placeholderText: "临时配对 IP:端口"
                                                    text: root.pairEndpoint
                                                    onTextChanged: root.pairEndpoint = text
                                                }
                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 7
                                                    CpField {
                                                        id: wirelessCode
                                                        Layout.fillWidth: true
                                                        placeholderText: "6 位系统配对码"
                                                        echoMode: TextInput.Password
                                                        maximumLength: 6
                                                    }
                                                    CpButton {
                                                        text: "配对"
                                                        primary: true
                                                        onClicked: root.pairWireless()
                                                    }
                                                }
                                                Rectangle {
                                                    Layout.fillWidth: true
                                                    Layout.preferredHeight: 1
                                                    color: "#e8e5df"
                                                }
                                                Text {
                                                    Layout.fillWidth: true
                                                    text: "配对后仍找不到设备，请填写“无线调试”主页面顶部的 IP:端口。"
                                                    color: "#6b6862"
                                                    font.pixelSize: 11
                                                    wrapMode: Text.WordWrap
                                                }
                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 7
                                                    CpField {
                                                        Layout.fillWidth: true
                                                        placeholderText: "主页面 IP:端口"
                                                        text: root.mainEndpoint
                                                        onTextChanged: root.mainEndpoint = text
                                                    }
                                                    CpButton {
                                                        text: "连接"
                                                        onClicked: root.connectWireless()
                                                    }
                                                }
                                            }
                                        }

                                        Text {
                                            Layout.fillWidth: true
                                            text: root.directMode === "usb"
                                                  ? "USB 备用：Android 12+，解锁后在手机上确认对本电脑的 USB 调试授权。"
                                                  : "同网无线：手机与电脑连接同一个可信局域网。"
                                            color: "#77736d"
                                            font.pixelSize: 11
                                            wrapMode: Text.WordWrap
                                        }
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    visible: root.linkMode === "lan"
                                    spacing: 10

                                    RowLayout {
                                        Layout.fillWidth: true
                                        visible: !mirror.connected
                                        spacing: 4

                                        CpButton {
                                            Layout.fillWidth: true
                                            text: "附近连接"
                                            primary: root.lanMode === "scan"
                                            quiet: root.lanMode !== "scan"
                                            enabled: !root.directActive
                                            onClicked: root.lanMode = "scan"
                                        }
                                        CpButton {
                                            Layout.fillWidth: true
                                            text: "粘贴配对码"
                                            primary: root.lanMode === "paste"
                                            quiet: root.lanMode !== "paste"
                                            enabled: !root.directActive
                                            onClicked: root.lanMode = "paste"
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        visible: mirror.connected
                                        radius: 13
                                        color: "#ffffff"
                                        border.width: 1
                                        border.color: "#dcd9d2"
                                        implicitHeight: connectedColumn.implicitHeight + 28

                                        ColumnLayout {
                                            id: connectedColumn
                                            anchors.fill: parent
                                            anchors.margins: 14
                                            spacing: 9

                                            Text {
                                                Layout.fillWidth: true
                                                text: mirror.paused ? "投屏已暂停" : "安全连接已建立"
                                                color: "#232220"
                                                font.pixelSize: 16
                                                font.weight: Font.DemiBold
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                text: mirror.videoWidth + " × " + mirror.videoHeight
                                                      + " · 接收 " + mirror.wireFps
                                                      + " · 显示 " + mirror.displayFps + " 帧/秒"
                                                color: "#74716b"
                                                font.pixelSize: 11
                                            }
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                CpButton {
                                                    Layout.fillWidth: true
                                                    text: "回到手机画面"
                                                    primary: true
                                                    onClicked: root.setupOpen = false
                                                }
                                                CpButton {
                                                    Layout.fillWidth: true
                                                    text: "断开"
                                                    danger: true
                                                    onClicked: mirror.disconnectSession()
                                                }
                                            }
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        visible: mirror.state === "waiting" && mirror.pairCode.length > 0
                                        radius: 13
                                        color: "#f5f7f3"
                                        border.width: 1
                                        border.color: "#dce7da"
                                        implicitHeight: waitingColumn.implicitHeight + 28

                                        ColumnLayout {
                                            id: waitingColumn
                                            anchors.fill: parent
                                            anchors.margins: 14
                                            spacing: 9

                                            RowLayout {
                                                Layout.fillWidth: true
                                                Rectangle {
                                                    Layout.preferredWidth: 8
                                                    Layout.preferredHeight: 8
                                                    radius: 4
                                                    color: "#16a34a"
                                                }
                                                Text {
                                                    Layout.fillWidth: true
                                                    text: "等待手机发现"
                                                    color: "#247b43"
                                                    font.pixelSize: 12
                                                    font.weight: Font.DemiBold
                                                }
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                text: "这台电脑"
                                                color: "#213028"
                                                font.pixelSize: 17
                                                font.weight: Font.DemiBold
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                text: mirror.discoveryAvailable
                                                      ? "打开手机轻投屏，在附近电脑列表选择这台电脑。"
                                                      : "附近发现不可用；请使用下方二维码或配对码。"
                                                color: "#56655b"
                                                font.pixelSize: 12
                                                wrapMode: Text.WordWrap
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                text: root.expiresText()
                                                color: "#7a877e"
                                                font.pixelSize: 11
                                            }
                                            Image {
                                                Layout.alignment: Qt.AlignHCenter
                                                Layout.preferredWidth: 176
                                                Layout.preferredHeight: 176
                                                source: "image://qr/" + encodeURIComponent(mirror.pairCode)
                                                cache: false
                                                sourceSize.width: 352
                                                sourceSize.height: 352
                                                fillMode: Image.PreserveAspectFit
                                                smooth: false
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                text: mirror.pairCode
                                                color: "#3e4c43"
                                                font.family: "Consolas"
                                                font.pixelSize: 11
                                                wrapMode: Text.WrapAnywhere
                                                horizontalAlignment: Text.AlignHCenter
                                            }
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                CpButton {
                                                    Layout.fillWidth: true
                                                    text: "复制配对码"
                                                    onClicked: direct.copyText(mirror.pairCode)
                                                }
                                                CpButton {
                                                    Layout.fillWidth: true
                                                    text: "停止等待"
                                                    danger: true
                                                    onClicked: mirror.disconnectSession()
                                                }
                                            }
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        visible: mirror.state === "connecting"
                                                 || mirror.state === "recovering"
                                        radius: 13
                                        color: "#fff8e8"
                                        border.width: 1
                                        border.color: "#e7d6ad"
                                        implicitHeight: statusColumn.implicitHeight + 24

                                        ColumnLayout {
                                            id: statusColumn
                                            anchors.fill: parent
                                            anchors.margins: 12
                                            spacing: 6
                                            Text {
                                                Layout.fillWidth: true
                                                text: mirror.state === "recovering"
                                                      ? "正在恢复原手机连接" : "正在完成安全握手"
                                                color: "#5e4b28"
                                                font.pixelSize: 14
                                                font.weight: Font.DemiBold
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                text: mirror.hintText
                                                color: "#76603a"
                                                font.pixelSize: 12
                                                wrapMode: Text.WordWrap
                                            }
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        visible: !mirror.connected
                                                 && mirror.state !== "waiting"
                                                 && mirror.state !== "connecting"
                                                 && mirror.state !== "recovering"
                                        spacing: 10

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            visible: root.lanMode === "scan"
                                            spacing: 9

                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                Text {
                                                    text: "专用网卡"
                                                    color: "#55524d"
                                                    font.pixelSize: 12
                                                }
                                                CpCombo {
                                                    Layout.fillWidth: true
                                                    model: root.interfaceChoices
                                                    textRole: "label"
                                                    currentIndex: root.selectedInterfaceIndex
                                                    onActivated: function(index) {
                                                        root.selectInterface(index)
                                                    }
                                                }
                                                CpButton {
                                                    text: "刷新"
                                                    quiet: true
                                                    onClicked: app.refreshInterfaces()
                                                }
                                            }
                                            CpButton {
                                                Layout.fillWidth: true
                                                text: "开启附近连接"
                                                primary: true
                                                enabled: !root.directActive
                                                         && root.interfaceChoices.length > 0
                                                onClicked: root.startNearby()
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                text: "1. 手机和电脑连接同一个可信 Wi-Fi 或局域网。\n2. 开启后，手机会自动找到这台电脑。\n3. 核对手机与电脑上的确认标识，再允许连接。"
                                                color: "#706d67"
                                                font.pixelSize: 12
                                                lineHeight: 1.35
                                                wrapMode: Text.WordWrap
                                            }
                                        }

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            visible: root.lanMode === "paste"
                                            spacing: 9

                                            CpField {
                                                id: phonePairField
                                                Layout.fillWidth: true
                                                placeholderText: "粘贴手机显示的 CP02 配对码"
                                                echoMode: TextInput.Password
                                                onAccepted: root.connectByPhoneCode()
                                            }
                                            CpButton {
                                                Layout.fillWidth: true
                                                text: "连接手机"
                                                primary: true
                                                enabled: !root.directActive
                                                onClicked: root.connectByPhoneCode()
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                text: "1. 手机和电脑接入同一个可信局域网。\n2. 在手机轻投屏中复制完整的 CP02 配对码。\n3. 粘贴后连接，并在手机上确认屏幕共享。"
                                                color: "#706d67"
                                                font.pixelSize: 12
                                                lineHeight: 1.35
                                                wrapMode: Text.WordWrap
                                            }
                                        }
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    radius: 13
                                    color: "#ffffff"
                                    border.width: 1
                                    border.color: "#dcd9d2"
                                    implicitHeight: settingsColumn.implicitHeight + 28

                                    ColumnLayout {
                                        id: settingsColumn
                                        anchors.fill: parent
                                        anchors.margins: 14
                                        spacing: 9

                                        SectionTitle {
                                            Layout.fillWidth: true
                                            text: "更多设置"
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 10
                                            Text {
                                                Layout.preferredWidth: 80
                                                text: "投屏画质"
                                                color: "#55524d"
                                                font.pixelSize: 12
                                            }
                                            CpCombo {
                                                Layout.fillWidth: true
                                                enabled: mirror.connected
                                                model: ["智能（优先流畅）", "原生", "4K", "2K（1440p）", "1080p", "720p"]
                                                currentIndex: root.settingIndex(mirror.qualitySetting)
                                                onActivated: function(index) {
                                                    const values = ["auto", "native", "4k", "2k", "1080p", "720p"]
                                                    mirror.qualitySetting = values[index]
                                                }
                                            }
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 10
                                            Text {
                                                Layout.preferredWidth: 80
                                                text: "目标帧率"
                                                color: "#55524d"
                                                font.pixelSize: 12
                                            }
                                            CpCombo {
                                                Layout.fillWidth: true
                                                enabled: mirror.connected
                                                model: ["120 帧", "60 帧", "30 帧"]
                                                currentIndex: root.fpsIndex(mirror.fpsLimit)
                                                onActivated: function(index) {
                                                    const values = [120, 60, 30]
                                                    mirror.fpsLimit = values[index]
                                                }
                                            }
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            visible: root.linkMode === "lan"
                                            spacing: 10
                                            Text {
                                                Layout.preferredWidth: 80
                                                text: "声音播放"
                                                color: "#55524d"
                                                font.pixelSize: 12
                                            }
                                            CpCheck {
                                                Layout.fillWidth: true
                                                text: mirror.connected
                                                      ? (mirror.audioAllowed
                                                         ? "电脑同步播放媒体声音"
                                                         : "请在手机共享页允许媒体声音")
                                                      : "连接后可开启电脑同步播放"
                                                checked: mirror.audioActive
                                                enabled: mirror.connected && mirror.audioAllowed
                                                onClicked: mirror.setAudioEnabled(checked)
                                            }
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 10
                                            Text {
                                                Layout.preferredWidth: 80
                                                text: "隐藏快捷键"
                                                color: "#55524d"
                                                font.pixelSize: 12
                                            }
                                            CpCombo {
                                                Layout.fillWidth: true
                                                model: ["自动", "Alt+W", "Alt+Shift+W"]
                                                currentIndex: root.optionIndex(hotkey.selectedOption)
                                                onActivated: function(index) {
                                                    const values = ["AUTO", "ALT", "ALT_SHIFT"]
                                                    hotkey.setOption(values[index])
                                                }
                                            }
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            text: hotkey.statusText
                                                  + (hotkey.warning.length > 0 ? " · " + hotkey.warning : "")
                                            color: hotkey.warning.length > 0 ? "#a66b1d" : "#74716b"
                                            font.pixelSize: 11
                                            wrapMode: Text.WordWrap
                                        }
                                    }
                                }

                                Item {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 6
                                }
                            }
                        }
                    }
                }

                Item {
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        anchors.topMargin: 9
                        anchors.bottomMargin: 9
                        spacing: 9

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                Layout.fillWidth: true
                                text: mirror.paused ? mirror.hintTitle : "手机画面"
                                color: "#22211f"
                                font.pixelSize: 15
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            Text {
                                visible: mirror.videoLive
                                text: "接收 " + mirror.wireFps + " · 显示 " + mirror.displayFps
                                color: "#77736d"
                                font.pixelSize: 11
                            }
                            CpButton {
                                text: "连接与设置"
                                onClicked: root.setupOpen = true
                            }
                        }

                        VideoFrame {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumHeight: 330
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 7
                            CpButton {
                                Layout.fillWidth: true
                                text: "≡ 最近"
                                enabled: mirror.navAllowed
                                onClicked: mirror.sendNav("recents")
                            }
                            CpButton {
                                Layout.fillWidth: true
                                text: "○ 桌面"
                                enabled: mirror.navAllowed
                                onClicked: mirror.sendNav("home")
                            }
                            CpButton {
                                Layout.fillWidth: true
                                text: "◀ 返回"
                                enabled: mirror.navAllowed
                                onClicked: mirror.sendNav("back")
                            }
                            CpButton {
                                visible: mirror.grantRequired
                                text: "改用直控"
                                onClicked: root.disconnectAndUseDirect()
                            }
                            CpButton {
                                text: "断开"
                                danger: true
                                onClicked: mirror.disconnectSession()
                            }
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 30
                color: "#eeece7"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 10

                    Text {
                        Layout.fillWidth: true
                        text: root.toastText.length > 0
                              ? root.toastText
                              : (mirror.connected ? "本地直连 · 拖动实时跟手，静止按住为长按"
                                 : (direct.running ? "直控窗口由随包 scrcpy 提供"
                                    : "本地直连 · 局域网或 USB 调试"))
                        color: root.toastError ? "#99362d" : "#6f6c66"
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                    Text {
                        text: hotkey.keyName.length > 0 ? hotkey.keyName + " 隐藏" : "托盘隐藏"
                        color: "#8a8781"
                        font.pixelSize: 10
                    }
                }
            }
        }
    }

    DirectDock {}
}
