import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: setup
    signal toastRequested(string message, bool error)
    signal viewerRequested()

    property string activeTab: "direct"
    property string linkMode: "direct"
    property string lanMode: "scan"
    property string directMode: "wireless"
    property bool addingDevice: false
    property bool rememberDevice: true
    property bool autoConnectDevice: false
    property bool trustNearby: false
    property bool pairingOpen: false
    property bool advancedOpen: false
    property string selectedProfileId: ""
    property var selectedProfile: ({})
    property var deviceChoices: []
    property int selectedDeviceIndex: -1
    property string selectedDeviceSerial: ""
    property var interfaceChoices: []
    property int selectedInterfaceIndex: 0
    property string pairEndpoint: ""
    property string mainEndpoint: ""
    property double clockTick: Date.now()
    property int approvalSeconds: 30

    readonly property bool directActive: direct.running || direct.paused
    readonly property bool waiting: mirror.state === "waiting" && mirror.pairCode.length > 0
    readonly property bool connecting: mirror.state === "connecting"
                                       || mirror.state === "recovering"
    readonly property var nearbyInfo: {
        const request = mirror.nearbyRequest
        if (!request || Object.keys(request).length === 0) {
            return ({ id: "", name: "", peer: "", check: "", canRemember: false })
        }
        return request
    }
    readonly property bool hasApproval: nearbyInfo.check.length > 0

    function showToast(message, error) {
        if (message && message.length > 0)
            setup.toastRequested(message, error === true)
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
            setup.selectedProfileId = ""
            setup.selectedProfile = ({})
            return
        }
        let found = false
        for (let index = 0; index < profiles.length; ++index) {
            if (profiles[index].id === setup.selectedProfileId) {
                found = true
                setup.selectedProfile = profiles[index]
                break
            }
        }
        if (!found) {
            setup.selectedProfileId = profiles[0].id
            setup.selectedProfile = profiles[0]
        }
        if (!setup.addingDevice && setup.selectedProfile.mode !== "lan")
            setup.directMode = setup.selectedProfile.mode
    }

    function refreshDeviceChoices() {
        const devices = direct.devices
        const choices = []
        for (let index = 0; index < devices.length; ++index) {
            const device = devices[index]
            if (device.state !== "device" || device.mode !== setup.directMode)
                continue
            let label = device.model && device.model.length > 0 ? device.model : "Android 设备"
            label += setup.directMode === "wireless" ? " · 同网无线" : " · USB"
            if (devices.length > 1)
                label += " · " + String(device.serial).slice(-10)
            choices.push({ serial: device.serial, label: label,
                           mode: device.mode, model: device.model })
        }
        let selected = -1
        for (let index = 0; index < choices.length; ++index) {
            if (choices[index].serial === setup.selectedDeviceSerial)
                selected = index
        }
        if (selected < 0 && choices.length === 1)
            selected = 0
        setup.deviceChoices = choices
        setup.selectedDeviceIndex = selected
        setup.selectedDeviceSerial = selected >= 0 ? choices[selected].serial : ""
    }

    function selectDevice(index) {
        setup.addingDevice = true
        setup.selectedDeviceIndex = index
        setup.selectedDeviceSerial = index >= 0 && index < setup.deviceChoices.length
                ? setup.deviceChoices[index].serial : ""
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
        setup.interfaceChoices = choices
        setup.selectedInterfaceIndex = selected
    }

    function selectInterface(index) {
        setup.selectedInterfaceIndex = index
        if (index >= 0 && index < setup.interfaceChoices.length)
            app.selectedInterface = setup.interfaceChoices[index].address
    }

    function settingIndex(setting) {
        const values = ["auto", "native", "4k", "2k", "1080p", "720p"]
        return Math.max(0, values.indexOf(setting))
    }

    function fpsIndex(fps) {
        return fps === 120 ? 0 : (fps === 30 ? 2 : 1)
    }

    function directResolutionIndex(setting) {
        const values = ["native", "4k", "2k", "1080p", "720p"]
        const index = values.indexOf(setting)
        return index >= 0 ? index : 3
    }

    function optionIndex(option) {
        return option === "ALT" ? 1 : (option === "ALT_SHIFT" ? 2 : 0)
    }

    function expiresText() {
        if (mirror.expiresAt <= 0)
            return ""
        const seconds = Math.max(0, Math.ceil((mirror.expiresAt - setup.clockTick) / 1000))
        return "本机配对码在 " + seconds + " 秒后失效"
    }

    function selectTab(tab) {
        setup.activeTab = tab
        if (tab === "direct")
            setup.linkMode = "direct"
        else if (tab === "lan")
            setup.linkMode = "lan"
    }

    function profileName(profile) {
        if (!profile)
            return "添加新手机"
        if (profile.name && profile.name.length > 0)
            return profile.name
        if (profile.label && profile.label.length > 0)
            return profile.label.split(" · ")[0]
        return "Android 设备"
    }

    function selectedDisplayName() {
        if (!setup.addingDevice && setup.selectedProfile && setup.selectedProfile.id)
            return setup.profileName(setup.selectedProfile)
        if (setup.selectedDeviceIndex >= 0
                && setup.selectedDeviceIndex < setup.deviceChoices.length)
            return setup.deviceChoices[setup.selectedDeviceIndex].model || "Android 设备"
        return "添加新手机"
    }

    function selectedSubtitle() {
        if (!setup.addingDevice && setup.selectedProfile && setup.selectedProfile.detail)
            return setup.selectedProfile.detail
        if (setup.selectedDeviceIndex >= 0
                && setup.selectedDeviceIndex < setup.deviceChoices.length)
            return setup.deviceChoices[setup.selectedDeviceIndex].label
        return app.directQuality + " · " + app.directFps + " 帧 · 首选"
               + (app.directAudio === "pc" ? "电脑" : "手机") + " · 首次连接需确认"
    }

    function linkSummary() {
        if (setup.directActive)
            return direct.paused ? "直控通道已暂停"
                                 : direct.frameReady ? "直控已连接" : "正在启动直控…"
        if (setup.waiting)
            return "等待附近手机发现"
        if (mirror.connected)
            return "本地 TLS 已连接"
        if (!setup.addingDevice && setup.selectedProfile && setup.selectedProfile.id)
            return setup.selectedProfile.mode === "lan" ? "受信局域网手机" : "设备身份已记住"
        return "等待设备授权"
    }

    function primaryLabel() {
        if (direct.running || direct.paused)
            return direct.paused ? "恢复直控" : direct.frameReady ? "回到直控窗口" : "正在启动直控…"
        if (mirror.connected)
            return "回到手机画面"
        if (setup.waiting)
            return "停止等待"
        if (setup.connecting)
            return "取消请求 / 连接"
        if (setup.activeTab === "adv")
            return "返回手机直控"
        if (setup.activeTab === "lan")
            return setup.lanMode === "paste" ? "核验 CP02 并连接" : "生成备用二维码"
        if (setup.selectedProfile && setup.selectedProfile.id && !setup.addingDevice)
            return setup.selectedProfile.mode === "lan" ? "打开局域网投屏" : "连接已保存设备"
        return "开始手机直控"
    }

    function primaryEnabled() {
        return (!direct.running || direct.paused || direct.frameReady)
    }

    function triggerPrimary() {
        if (direct.running || direct.paused) {
            if (direct.paused && direct.canRetry)
                direct.retry()
            else
                direct.bringDirect()
            return
        }
        if (mirror.connected) {
            setup.viewerRequested()
            return
        }
        if (setup.waiting || setup.connecting) {
            mirror.disconnectSession()
            return
        }
        if (setup.activeTab === "adv") {
            setup.selectTab("direct")
            return
        }
        if (setup.activeTab === "lan") {
            if (setup.lanMode === "paste")
                setup.connectByPhoneCode()
            else
                setup.startNearby()
            return
        }
        if (setup.selectedProfile && setup.selectedProfile.id && !setup.addingDevice) {
            if (setup.selectedProfile.mode === "lan") {
                setup.linkMode = "lan"
                setup.activeTab = "lan"
                setup.lanMode = "scan"
                setup.startNearby()
            } else {
                setup.connectSelectedProfile()
            }
            return
        }
        if (setup.selectedDeviceSerial.length > 0) {
            setup.startDirectControl()
            return
        }
        setup.addingDevice = true
        setup.pairingOpen = true
        setup.showToast("请选择设备，或展开“首次配对 / 手动连接”完成授权。", true)
    }

    function refreshAll() {
        direct.refreshDevices()
        app.refreshInterfaces()
        mirror.refreshControlStatus()
    }

    function startDirectControl() {
        if (setup.selectedDeviceSerial.length === 0) {
            setup.showToast("请选择一台已授权的设备。", true)
            return
        }
        const started = app.startDirect({
            serial: setup.selectedDeviceSerial,
            mode: setup.directMode,
            res: app.directQuality,
            fps: app.directFps,
            audio: app.directAudio,
            remember: setup.rememberDevice,
            auto: setup.rememberDevice && setup.autoConnectDevice
        })
        if (started) {
            // Keep the explicitly chosen device and transport across a stop.
            setup.rememberDevice = false
            setup.autoConnectDevice = false
        }
    }

    function pairWireless() {
        const endpoint = setup.pairEndpoint.trim()
        if (endpoint.length === 0 || wirelessCode.text.length !== 6) {
            setup.showToast("请输入临时配对 IP:端口和 6 位配对码。", true)
            return
        }
        if (direct.wirelessPair(endpoint, wirelessCode.text)) {
            wirelessCode.text = ""
            setup.showToast("系统配对请求已发送，请留意手机确认。")
        } else {
            setup.showToast(direct.error.length > 0 ? direct.error : direct.notice, true)
        }
    }

    function connectWireless() {
        const endpoint = setup.mainEndpoint.trim()
        if (endpoint.length === 0) {
            setup.showToast("请输入无线调试主页面的 IP:端口。", true)
            return
        }
        if (direct.wirelessConnect(endpoint))
            setup.showToast("无线调试设备已连接。")
        else
            setup.showToast(direct.error.length > 0 ? direct.error : direct.notice, true)
    }

    function startNearby() {
        if (setup.selectedInterfaceIndex < 0
                || setup.selectedInterfaceIndex >= setup.interfaceChoices.length) {
            setup.showToast("没有找到可用的专用 IPv4 网卡。", true)
            return
        }
        const address = setup.interfaceChoices[setup.selectedInterfaceIndex].address
        if (!app.startReverse(address, true))
            setup.showToast(app.notice, true)
    }

    function connectByPhoneCode() {
        if (phonePairField.text.trim().length === 0) {
            setup.showToast("请粘贴手机显示的完整 CP02 配对码。", true)
            return
        }
        if (app.connectPhone(phonePairField.text))
            phonePairField.text = ""
        else
            setup.showToast(app.notice, true)
    }

    function showDirectAdd() {
        setup.linkMode = "direct"
        setup.activeTab = "direct"
        setup.addingDevice = true
        setup.pairingOpen = false
    }

    function handleProfileActivated(index) {
        const profiles = app.profiles
        if (index < 0 || index >= profiles.length)
            return
        setup.selectedProfileId = profiles[index].id
        setup.selectedProfile = profiles[index]
    }

    function chooseProfile(index) {
        setup.handleProfileActivated(index)
        setup.addingDevice = false
        const profile = setup.profileById(app.profiles[index] ? app.profiles[index].id : "")
        if (profile && profile.id) {
            if (profile.mode !== "lan") {
                setup.directMode = profile.mode
                setup.refreshDeviceChoices()
            }
            setup.selectTab(profile.mode === "lan" ? "lan" : "direct")
        }
    }

    function connectSelectedProfile() {
        const profile = setup.selectedProfile
        if (!profile || !profile.id)
            return
        if (profile.mode === "lan") {
            setup.linkMode = "lan"
            setup.activeTab = "lan"
            setup.lanMode = "scan"
            setup.addingDevice = false
            return
        }
        if (!app.connectProfile(profile.id))
            setup.showToast(app.notice, true)
    }

    Component.onCompleted: {
        setup.syncProfiles()
        setup.syncInterfaces()
        setup.refreshDeviceChoices()
    }

    Connections {
        target: app
        function onProfilesChanged() { setup.syncProfiles() }
        function onInterfacesChanged() { setup.syncInterfaces() }
    }

    Connections {
        target: direct
        function onDevicesChanged() { setup.refreshDeviceChoices() }
    }

    Connections {
        target: mirror
        function onNearbyRequestChanged() {
            if (mirror.nearbyRequest.id)
                setup.selectTab("lan")
            setup.trustNearby = Boolean(mirror.nearbyRequest.canRemember)
            setup.approvalSeconds = 30
        }
        function onStateChanged() {
            if (mirror.state === "waiting") {
                setup.activeTab = "lan"
                setup.linkMode = "lan"
            }
        }
    }

    Timer {
        interval: 1000
        repeat: true
        running: setup.waiting || setup.hasApproval
        onTriggered: {
            setup.clockTick = Date.now()
            if (setup.hasApproval)
                setup.approvalSeconds = Math.max(0, setup.approvalSeconds - 1)
        }
    }

    component TabButton: Item {
        id: tabButton
        property string key: ""
        property string label: ""
        Layout.preferredWidth: tabLabel.implicitWidth + 2
        Layout.fillHeight: true

        Text {
            id: tabLabel
            anchors.verticalCenter: parent.verticalCenter
            text: tabButton.label
            color: setup.activeTab === tabButton.key ? "#12151C" : "#848B99"
            font.pixelSize: 13
            font.weight: Font.DemiBold
            Behavior on color { ColorAnimation { duration: 180 } }
        }

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 2
            radius: 1
            visible: setup.activeTab === tabButton.key
            color: "#12151C"
        }

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: setup.selectTab(tabButton.key)
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.preferredWidth: Math.max(250, Math.min(314, setup.width * 0.39))
            Layout.fillHeight: true
            color: "#ECEFF4"

            Rectangle {
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 1
                color: "#1212151C"
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                anchors.topMargin: 16
                anchors.bottomMargin: 16
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    SectionTitle {
                        text: "DEVICE"
                    }

                    Item { Layout.fillWidth: true }

                    Repeater {
                        model: Math.min(app.profiles.length, 3)
                        delegate: Rectangle {
                            readonly property var profile: app.profiles[index] || ({})
                            Layout.preferredHeight: 25
                            Layout.preferredWidth: Math.min(68, label.implicitWidth + 16)
                            radius: 13
                            color: !setup.addingDevice && profile.id === setup.selectedProfileId ? "#FFFFFF" : "transparent"
                            border.width: !setup.addingDevice && profile.id === setup.selectedProfileId ? 1 : 0
                            border.color: "#2412151C"

                            Text {
                                id: label
                                anchors.centerIn: parent
                                width: parent.width - 12
                                text: setup.profileName(profile)
                                color: !setup.addingDevice && profile.id === setup.selectedProfileId
                                       ? "#12151C" : "#848B99"
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                                horizontalAlignment: Text.AlignHCenter
                                elide: Text.ElideRight
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: setup.chooseProfile(index)
                            }
                        }
                    }

                    Rectangle {
                        Layout.preferredWidth: 25
                        Layout.preferredHeight: 25
                        radius: 13
                        color: addMouse.containsMouse ? "#FFFFFF" : "transparent"
                        border.width: addMouse.containsMouse ? 1 : 0
                        border.color: "#2412151C"
                        Text {
                            anchors.centerIn: parent
                            text: "+"
                            color: "#4E5563"
                            font.pixelSize: 17
                        }
                        MouseArea {
                            id: addMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                setup.addingDevice = true
                                setup.selectTab("direct")
                                setup.pairingOpen = true
                            }
                        }
                    }
                }

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    ColumnLayout {
                        anchors.centerIn: parent
                        width: Math.min(parent.width, 236)
                        spacing: 14
                        visible: !setup.waiting && !setup.hasApproval

                        Rectangle {
                            id: sculpture
                            Layout.alignment: Qt.AlignHCenter
                            Layout.preferredWidth: 118
                            Layout.preferredHeight: 216
                            radius: 26
                            gradient: Gradient {
                                GradientStop { position: 0.0; color: "#FFFFFF" }
                                GradientStop { position: 0.52; color: "#F1F3F8" }
                                GradientStop { position: 1.0; color: "#DDE2EC" }
                            }
                            border.width: 1
                            border.color: "#1212151C"
                            scale: sculptureMouse.pressed ? 0.97
                                   : (sculptureMouse.containsMouse ? 1.025 : 1)

                            Behavior on scale {
                                NumberAnimation { duration: 260; easing.type: Easing.OutCubic }
                            }

                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: 6
                                radius: 20
                                color: app.dualScreen ? "#F6F7FB" : "#111319"
                                border.width: 1
                                border.color: app.dualScreen ? "#1212151C" : "#20FFFFFF"
                                Behavior on color { ColorAnimation { duration: 260 } }

                                Rectangle {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    anchors.top: parent.top
                                    anchors.topMargin: 8
                                    width: 26
                                    height: 4
                                    radius: 2
                                    color: app.dualScreen ? "#1212151C" : "#24FFFFFF"
                                }

                                Column {
                                    anchors.centerIn: parent
                                    spacing: 5
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: "15:24"
                                        color: app.dualScreen ? "#12151C" : "#EEF1F6"
                                        font.family: "Microsoft YaHei UI"
                                        font.pixelSize: 25
                                        font.weight: Font.Light
                                    }
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: app.dualScreen ? "两端同时亮屏" : "单端息屏直控"
                                        color: app.dualScreen ? "#848B99" : "#8C93A2"
                                        font.pixelSize: 10
                                    }
                                }

                                Row {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    anchors.bottom: parent.bottom
                                    anchors.bottomMargin: 12
                                    spacing: 5
                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 6
                                        height: 6
                                        radius: 3
                                        color: "#15803D"
                                    }
                                    Text {
                                        text: setup.linkSummary()
                                        color: app.dualScreen ? "#4E5563" : "#B8C0CD"
                                        font.pixelSize: 9
                                    }
                                }
                            }

                            MouseArea {
                                id: sculptureMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: setup.triggerPrimary()
                            }
                        }

                        Column {
                            Layout.fillWidth: true
                            spacing: 4
                            Text {
                                width: parent.width
                                text: setup.selectedDisplayName()
                                color: "#12151C"
                                font.pixelSize: 15
                                font.weight: Font.DemiBold
                                horizontalAlignment: Text.AlignHCenter
                                elide: Text.ElideRight
                            }
                            Text {
                                width: parent.width
                                text: setup.selectedSubtitle()
                                color: "#848B99"
                                font.pixelSize: 11
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.WordWrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }
                        }
                    }

                    ColumnLayout {
                        anchors.centerIn: parent
                        width: Math.min(parent.width, 224)
                        spacing: 10
                        visible: setup.waiting && !setup.hasApproval

                        Rectangle {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.preferredWidth: 166
                            Layout.preferredHeight: 166
                            radius: 20
                            color: "#FFFFFF"
                            border.width: 1
                            border.color: "#1212151C"

                            Image {
                                anchors.centerIn: parent
                                width: 146
                                height: 146
                                source: "image://qr/" + encodeURIComponent(mirror.pairCode)
                                cache: false
                                sourceSize.width: 292
                                sourceSize.height: 292
                                fillMode: Image.PreserveAspectFit
                                smooth: false
                            }
                        }

                        Row {
                            Layout.alignment: Qt.AlignHCenter
                            spacing: 6
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 6
                                height: 6
                                radius: 3
                                color: "#15803D"
                            }
                            Text {
                                text: "等待附近手机发现"
                                color: "#12151C"
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: setup.expiresText()
                            color: "#848B99"
                            font.family: "Consolas"
                            font.pixelSize: 11
                            horizontalAlignment: Text.AlignHCenter
                        }

                        CpButton {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 34
                            text: "复制 CP03R"
                            onClicked: direct.copyText(mirror.pairCode)
                        }
                    }

                    ColumnLayout {
                        anchors.centerIn: parent
                        width: Math.min(parent.width, 230)
                        spacing: 10
                        visible: setup.hasApproval

                        SectionTitle {
                            Layout.fillWidth: true
                            text: "INCOMING · " + setup.approvalSeconds + "s"
                            color: "#997126"
                            horizontalAlignment: Text.AlignHCenter
                        }

                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: setup.nearbyInfo.name + " 请求连接"
                            color: "#12151C"
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                        }

                        Text {
                            Layout.fillWidth: true
                            text: "请核对手机显示一致的确认标识"
                            color: "#848B99"
                            font.pixelSize: 11
                            horizontalAlignment: Text.AlignHCenter
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 56
                            radius: 14
                            color: "#FFFFFF"
                            border.width: 1
                            border.color: "#47997126"

                            Text {
                                anchors.centerIn: parent
                                text: setup.nearbyInfo.check
                                color: "#997126"
                                font.family: "Consolas"
                                font.pixelSize: 20
                                font.weight: Font.DemiBold
                                font.letterSpacing: 1.8
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                text: "记住此手机"
                                color: "#4E5563"
                                font.pixelSize: 11
                            }
                            CpToggle {
                                checked: setup.trustNearby
                                enabled: setup.nearbyInfo.canRemember
                                onToggled: setup.trustNearby = checked
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            CpButton {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 36
                                text: "拒绝"
                                onClicked: app.answerNearby(setup.nearbyInfo.id, false,
                                                            setup.trustNearby)
                            }
                            CpButton {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 36
                                text: "允许连接"
                                primary: true
                                onClicked: app.answerNearby(setup.nearbyInfo.id, true,
                                                            setup.trustNearby)
                            }
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    visible: !setup.hasApproval

                    CpButton {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 42
                        text: setup.primaryLabel()
                        primary: true
                        enabled: setup.primaryEnabled()
                        onClicked: setup.triggerPrimary()
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Text {
                            text: setup.activeTab === "direct"
                                  ? (setup.pairingOpen ? "收起首次配对" : "首次配对 / 手动连接")
                                  : "重新检测"
                            color: setup.activeTab === "direct" ? "#4E5563" : "#997126"
                            font.pixelSize: 11
                            font.weight: Font.DemiBold

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (setup.activeTab === "direct")
                                        setup.pairingOpen = !setup.pairingOpen
                                    else
                                        setup.refreshAll()
                                }
                            }
                        }

                        Item { Layout.fillWidth: true }

                        Text {
                            text: hotkey.keyName.length > 0
                                  ? hotkey.keyName + " 隐藏画面" : "连接后隐藏画面"
                            color: "#848B99"
                            font.family: "Consolas"
                            font.pixelSize: 10
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: "#FFFFFF"

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 46
                    color: "transparent"

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 1
                        color: "#1312151C"
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 24
                        anchors.rightMargin: 20
                        spacing: 12

                        TabButton { key: "direct"; label: "手机直控" }
                        TabButton { key: "lan"; label: "局域网投屏" }
                        CpButton {
                            text: "电脑直控"
                            Layout.preferredWidth: 88
                            Layout.preferredHeight: 32
                            onClicked: pcHost.openPanel(app.selectedInterface)
                        }
                        TabButton { key: "adv"; label: "显示与热键" }
                        Item { Layout.fillWidth: true }
                    }
                }

                StackLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: setup.activeTab === "direct" ? 0
                                  : (setup.activeTab === "lan" ? 1 : 2)

                    Flickable {
                        id: directScroll
                        clip: true
                        contentWidth: width
                        contentHeight: directColumn.implicitHeight + 36
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        ColumnLayout {
                            id: directColumn
                            x: 24
                            y: 18
                            width: parent.width - 48
                            spacing: 14

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "连接通道"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                    Item { Layout.fillWidth: true }
                                    Text { text: "从不同网切换为 USB"; color: "#848B99"; font.pixelSize: 11 }
                                }
                                CpSegmented {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 36
                                    model: ["同网无线", "USB 备用"]
                                    currentIndex: setup.directMode === "usb" ? 1 : 0
                                    onSelected: function(index) {
                                        setup.addingDevice = true
                                        setup.directMode = index === 1 ? "usb" : "wireless"
                                        setup.refreshDeviceChoices()
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#1312151C" }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Text { text: "目标设备"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    CpCombo {
                                        Layout.fillWidth: true
                                        model: setup.deviceChoices
                                        textRole: "label"
                                        currentIndex: setup.selectedDeviceIndex
                                        onActivated: function(index) { setup.selectDevice(index) }
                                    }
                                    CpButton {
                                        Layout.preferredWidth: 52
                                        Layout.preferredHeight: 38
                                        text: "刷新"
                                        quiet: true
                                        onClicked: direct.refreshDevices()
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: direct.error.length > 0 ? direct.error
                                          : (direct.notice.length > 0 ? direct.notice
                                             : (setup.directMode === "usb"
                                                ? "解锁手机后在设备上确认 USB 调试授权。"
                                                : "不会自动把无线连接切换为 USB。"))
                                    color: direct.error.length > 0 ? "#C2352C" : "#848B99"
                                    font.pixelSize: 11
                                    wrapMode: Text.WordWrap
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#1312151C" }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "投屏画质"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                    Item { Layout.fillWidth: true }
                                    Text { text: "按比例编码，不上采样"; color: "#848B99"; font.pixelSize: 11 }
                                }
                                CpChipRuler {
                                    id: directRes
                                    objectName: "directQualityRuler"
                                    Layout.fillWidth: true
                                    model: ["原生", "4K", "2K", "1080p", "720p"]
                                    currentIndex: setup.directResolutionIndex(app.directQuality)
                                    onSelected: function(index) {
                                        app.directQuality =
                                                ["native", "4k", "2k", "1080p", "720p"][index]
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#1312151C" }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 16

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Text { text: "帧率上限"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                    CpSegmented {
                                        id: directFps
                                        objectName: "directFpsSegment"
                                        Layout.fillWidth: true
                                        model: ["120", "60", "30"]
                                        currentIndex: setup.fpsIndex(app.directFps)
                                        onSelected: function(index) {
                                            app.directFps = [120, 60, 30][index]
                                        }
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: "仅上限；下次开始直控生效"
                                        color: "#848B99"
                                        font.pixelSize: 10
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Text { text: "首选声音输出"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                    CpSegmented {
                                        id: directAudio
                                        objectName: "directAudioSegment"
                                        Layout.fillWidth: true
                                        model: ["手机", "电脑"]
                                        enabled: !direct.bridgeRequest && !direct.checkingAudio
                                                 && (!direct.running || direct.paused || direct.frameReady)
                                        opacity: enabled ? 1 : 0.6
                                        currentIndex: app.directAudio === "pc" ? 1 : 0
                                        onSelected: function(index) {
                                            app.directAudio = index === 1 ? "pc" : "phone"
                                        }
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: direct.checkingAudio ? "正在检查电脑音频输出…"
                                              : direct.running && !direct.paused
                                              ? (direct.frameReady ? "也可在直控窗口底部切换声音输出"
                                                 : app.directAudio === "pc" ? "正在检查电脑音频输出…" : "正在启动直控…")
                                              : app.directAudio === "pc" ? "连接后仅电脑播放，手机停止播放"
                                                                         : "连接后声音由手机播放"
                                        color: "#848B99"
                                        font.pixelSize: 10
                                        wrapMode: Text.WordWrap
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#1312151C" }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Text { text: "视频编码"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                CpSegmented {
                                    objectName: "directCodecSegment"
                                    Layout.fillWidth: true
                                    model: ["H.264", "HEVC / H.265"]
                                    enabled: !direct.running || direct.paused
                                    currentIndex: app.directHevc ? 1 : 0
                                    onSelected: function(index) { app.directHevc = index === 1 }
                                }
                                Text { text: "HEVC 不可用时尝试 H.264"; color: "#848B99"; font.pixelSize: 11 }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { text: "自适应码率"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                    Text {
                                        Layout.fillWidth: true
                                        text: app.directAdaptive ? "按连接延迟调节，切换时音画会短暂停顿" : "固定码率，网络波动时保持设定画质"
                                        color: "#848B99"
                                        font.pixelSize: 11
                                        wrapMode: Text.WordWrap
                                    }
                                }
                                CpToggle {
                                    objectName: "directAdaptiveToggle"
                                    Accessible.name: "自适应码率"
                                    enabled: !direct.running || direct.paused
                                    checked: app.directAdaptive
                                    onToggled: app.directAdaptive = checked
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#1312151C" }

                            RowLayout {
                                Layout.fillWidth: true
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { text: "降低显卡占用"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                    Text {
                                        Layout.fillWidth: true
                                        text: "开启后下次连接用 CPU 解码，处理器负载会增加"
                                        color: "#848B99"
                                        font.pixelSize: 11
                                        wrapMode: Text.WordWrap
                                    }
                                }
                                CpToggle {
                                    objectName: "directSoftwareDecodingToggle"
                                    Accessible.name: "降低显卡占用"
                                    checked: app.directSoftwareDecoding
                                    onToggled: app.directSoftwareDecoding = checked
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#1312151C" }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "直控亮屏"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                    Item { Layout.fillWidth: true }
                                    Text { text: "下一次开始直控生效"; color: "#848B99"; font.pixelSize: 11 }
                                }
                                CpSegmented {
                                    id: directDualScreen
                                    objectName: "directDualScreenSegment"
                                    Layout.fillWidth: true
                                    model: ["单端息屏", "两端同亮"]
                                    currentIndex: app.dualScreen ? 1 : 0
                                    onSelected: function(index) {
                                        app.dualScreen = index === 1
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: app.dualScreen
                                          ? "电脑和手机同时可见，解锁后需手动恢复连接。"
                                          : "电脑直控时手机熄屏，按一次电源键即可接管。"
                                    color: "#848B99"
                                    font.pixelSize: 10
                                    wrapMode: Text.WordWrap
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#1312151C" }

                            RowLayout {
                                Layout.fillWidth: true
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { text: "记住此设备"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                    Text { text: "仅保存已核验的设备身份"; color: "#848B99"; font.pixelSize: 11 }
                                }
                                CpToggle {
                                    checked: setup.rememberDevice
                                    onToggled: {
                                        setup.rememberDevice = checked
                                        if (!checked)
                                            setup.autoConnectDevice = false
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { text: "启动时自动连接"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                    Text { text: "仅核对已授权身份，不绕过系统确认"; color: "#848B99"; font.pixelSize: 11 }
                                }
                                CpToggle {
                                    checked: setup.autoConnectDevice
                                    enabled: setup.rememberDevice
                                    onToggled: setup.autoConnectDevice = checked
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#1312151C" }

                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    Layout.fillWidth: true
                                    text: "首次配对 / 手动连接"
                                    color: "#12151C"
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                }
                                Text {
                                    text: setup.pairingOpen ? "收起" : "展开"
                                    color: "#997126"
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                }
                                TapHandler {
                                    onTapped: setup.pairingOpen = !setup.pairingOpen
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                visible: setup.pairingOpen
                                spacing: 8

                                Text {
                                    Layout.fillWidth: true
                                    text: "Android 12+：在手机“开发者选项 → 无线调试”选择“使用配对码配对”。"
                                    color: "#848B99"
                                    font.pixelSize: 11
                                    wrapMode: Text.WordWrap
                                }
                                CpField {
                                    Layout.fillWidth: true
                                    placeholderText: "临时配对 IP:端口"
                                    text: setup.pairEndpoint
                                    onTextChanged: setup.pairEndpoint = text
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
                                        Layout.preferredWidth: 64
                                        text: "配对"
                                        primary: true
                                        onClicked: setup.pairWireless()
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: "6 位系统码只用一次且永不落盘；配对后仍找不到设备时填写无线调试主页面 IP:端口。"
                                    color: "#848B99"
                                    font.pixelSize: 10
                                    wrapMode: Text.WordWrap
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 7
                                    CpField {
                                        Layout.fillWidth: true
                                        placeholderText: "主页面 IP:端口"
                                        text: setup.mainEndpoint
                                        onTextChanged: setup.mainEndpoint = text
                                    }
                                    CpButton {
                                        Layout.preferredWidth: 64
                                        text: "连接"
                                        onClicked: setup.connectWireless()
                                    }
                                }
                            }

                            Item { Layout.preferredHeight: 6 }
                        }
                    }

                    Flickable {
                        id: lanScroll
                        clip: true
                        contentWidth: width
                        contentHeight: lanColumn.implicitHeight + 36
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        ColumnLayout {
                            id: lanColumn
                            x: 24
                            y: 18
                            width: parent.width - 48
                            spacing: 14

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "局域网连接方式"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                    Item { Layout.fillWidth: true }
                                    Text { text: "免开 ADB · 本地 TLS 1.3"; color: "#848B99"; font.pixelSize: 11 }
                                }
                                CpSegmented {
                                    Layout.fillWidth: true
                                    model: ["附近发现 / 二维码", "粘贴手机 CP02"]
                                    currentIndex: setup.lanMode === "paste" ? 1 : 0
                                    onSelected: function(index) {
                                        setup.lanMode = index === 1 ? "paste" : "scan"
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#1312151C" }

                            ColumnLayout {
                                Layout.fillWidth: true
                                visible: setup.lanMode === "scan"
                                spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        text: mirror.phones.length ? "在线手机 · 请核对两端确认码" : "等待手机打开轻投屏…"
                                        color: "#545C68"
                                        font.pixelSize: 12
                                    }
                                }
                                Repeater {
                                    model: mirror.phones
                                    delegate: RowLayout {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData.label
                                            textFormat: Text.PlainText
                                            elide: Text.ElideRight
                                        }
                                        CpButton {
                                            text: "请求投屏"
                                            enabled: !setup.connecting && !setup.waiting && !setup.directActive
                                            onClicked: {
                                                if (!mirror.invitePhone(modelData.address))
                                                    setup.showToast("手机离线或已有请求，请稍后重试。", true)
                                            }
                                        }
                                    }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "备用二维码网卡"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                    Item { Layout.fillWidth: true }
                                    Text { text: "请避开 VPN"; color: "#848B99"; font.pixelSize: 11 }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    CpCombo {
                                        Layout.fillWidth: true
                                        model: setup.interfaceChoices
                                        textRole: "label"
                                        currentIndex: setup.selectedInterfaceIndex
                                        onActivated: function(index) { setup.selectInterface(index) }
                                    }
                                    CpButton {
                                        Layout.preferredWidth: 52
                                        text: "刷新"
                                        quiet: true
                                        onClicked: app.refreshInterfaces()
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: setup.connecting ? "等待对端确认或系统授权，可随时取消。" : setup.waiting
                                          ? "正在等待附近手机。手机端选择这台电脑后，请在左侧核对确认码。"
                                          : "在线时双方均可发起。二维码仅用于备用配对。"
                                    color: "#848B99"
                                    font.pixelSize: 11
                                    wrapMode: Text.WordWrap
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                visible: setup.lanMode === "paste"
                                spacing: 8
                                Text { text: "粘贴手机配对码 CP02"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                Text { text: "电脑不会在核验本地 TLS 指纹前发送任何凭据。"; color: "#848B99"; font.pixelSize: 11; wrapMode: Text.WordWrap }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    CpField {
                                        id: phonePairField
                                        Layout.fillWidth: true
                                        placeholderText: "CP02|..."
                                        echoMode: TextInput.Password
                                        onAccepted: setup.connectByPhoneCode()
                                    }
                                    CpButton {
                                        Layout.preferredWidth: 64
                                        text: "连接"
                                        primary: true
                                        onClicked: setup.connectByPhoneCode()
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#1312151C" }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "投屏画质"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: mirror.connected ? "连接后实时生效" : "连接前可预设"
                                        color: "#997126"
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                    }
                                }
                                CpChipRuler {
                                    Layout.fillWidth: true
                                    model: ["智能流畅", "原生", "4K", "2K", "1080p", "720p"]
                                    currentIndex: setup.settingIndex(mirror.qualitySetting)
                                    onSelected: function(index) {
                                        mirror.qualitySetting =
                                            ["auto", "native", "4k", "2k", "1080p", "720p"][index]
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#1312151C" }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Text { text: "目标帧率上限"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                CpSegmented {
                                    Layout.fillWidth: true
                                    model: ["120 帧", "60 帧", "30 帧"]
                                    currentIndex: setup.fpsIndex(mirror.fpsLimit)
                                    onSelected: function(index) {
                                        mirror.fpsLimit = [120, 60, 30][index]
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#1312151C" }

                            RowLayout {
                                Layout.fillWidth: true
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { text: "电脑同步播放媒体声音"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                    Text {
                                        text: mirror.connected && !mirror.audioAllowed
                                              ? "请在手机共享页允许媒体声音"
                                              : "需手机端勾选；仅媒体/游戏声音，不采集麦克风"
                                        color: mirror.connected && !mirror.audioAllowed ? "#997126" : "#848B99"
                                        font.pixelSize: 11
                                        wrapMode: Text.WordWrap
                                    }
                                }
                                CpToggle {
                                    checked: mirror.audioActive
                                    enabled: mirror.connected && mirror.audioAllowed
                                    onToggled: mirror.setAudioEnabled(checked)
                                }
                            }

                            Item { Layout.preferredHeight: 6 }
                        }
                    }

                    Flickable {
                        id: advanceScroll
                        clip: true
                        contentWidth: width
                        contentHeight: advancedColumn.implicitHeight + 36
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        ColumnLayout {
                            id: advancedColumn
                            x: 24
                            y: 18
                            width: parent.width - 48
                            spacing: 14

                            RowLayout {
                                Layout.fillWidth: true
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    Text { text: "每次连接前询问"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                    Text {
                                        Layout.fillWidth: true
                                        text: "开启后，已记住的手机发起投屏或请求恢复直控时，也要在电脑确认。首次配对始终需要确认。"
                                        color: "#687080"
                                        font.pixelSize: 11
                                        wrapMode: Text.WordWrap
                                    }
                                }
                                CpToggle {
                                    checked: app.askBeforeConnect
                                    onToggled: app.askBeforeConnect = checked
                                }
                            }
                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#1312151C" }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 9
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "直控亮屏策略"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                    Item { Layout.fillWidth: true }
                                    Text { text: "下一次开始直控生效"; color: "#848B99"; font.pixelSize: 11 }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10

                                    Rectangle {
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 126
                                        radius: 14
                                        color: !app.dualScreen ? "#FFFFFF" : "#F6F7FB"
                                        border.width: !app.dualScreen ? 1.5 : 1
                                        border.color: !app.dualScreen ? "#12151C" : "#1212151C"

                                        ColumnLayout {
                                            anchors.fill: parent
                                            anchors.margins: 13
                                            spacing: 6

                                            Row {
                                                Layout.preferredHeight: 34
                                                spacing: 7
                                                Rectangle { width: 36; height: 24; y: 8; radius: 5; color: "#FFFFFF"; border.width: 1.5; border.color: "#12151C" }
                                                Rectangle { width: 14; height: 28; y: 5; radius: 4; color: "#12151C"; border.width: 1; border.color: "#1212151C" }
                                            }
                                            Text { text: "单端息屏直控"; color: "#12151C"; font.pixelSize: 12; font.weight: Font.DemiBold }
                                            Text { Layout.fillWidth: true; text: "电脑直控时熄灭手机屏幕，省电防窥"; color: "#848B99"; font.pixelSize: 10; wrapMode: Text.WordWrap }
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: app.dualScreen = false
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 126
                                        radius: 14
                                        color: app.dualScreen ? "#FFFFFF" : "#F6F7FB"
                                        border.width: app.dualScreen ? 1.5 : 1
                                        border.color: app.dualScreen ? "#12151C" : "#1212151C"

                                        ColumnLayout {
                                            anchors.fill: parent
                                            anchors.margins: 13
                                            spacing: 6

                                            Row {
                                                Layout.preferredHeight: 34
                                                spacing: 7
                                                Rectangle { width: 36; height: 24; y: 8; radius: 5; color: "#FFFFFF"; border.width: 1.5; border.color: "#12151C" }
                                                Rectangle {
                                                    width: 14; height: 28; y: 5; radius: 4
                                                    color: app.dualScreen ? "#14997126" : "#12151C"
                                                    border.width: 1.5; border.color: "#997126"
                                                }
                                            }
                                            Text { text: "两端同时亮屏"; color: "#12151C"; font.pixelSize: 12; font.weight: Font.DemiBold }
                                            Text { Layout.fillWidth: true; text: "电脑和手机同时可见；解锁后需手动恢复连接"; color: "#848B99"; font.pixelSize: 10; wrapMode: Text.WordWrap }
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: app.dualScreen = true
                                        }
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: app.dualScreen
                                          ? "已选择：两端同时亮屏。只有下一次直连才启用，不会在本次会话中偷偷切换。"
                                          : "已选择：单端息屏直控。按手机电源键接管，电脑窗口保留。点击“切回电脑”恢复直控。"
                                    color: "#848B99"
                                    font.pixelSize: 11
                                    wrapMode: Text.WordWrap
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#1312151C" }

                            RowLayout {
                                id: adminRow
                                readonly property bool supported: typeof hotkey.alwaysAdmin === "boolean"
                                                                  && typeof hotkey.elevated === "boolean"
                                                                  && typeof hotkey.setAlwaysAdmin === "function"
                                visible: supported
                                Layout.fillWidth: true
                                spacing: 12
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    spacing: 4
                                    Text {
                                        id: adminTitle
                                        Layout.fillWidth: true
                                        text: "始终以管理员身份运行"
                                        color: "#12151C"
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                        wrapMode: Text.WordWrap
                                    }
                                    Text {
                                        objectName: "adminStatus"
                                        Layout.fillWidth: true
                                        text: adminRow.supported && hotkey.elevated
                                              ? "当前以管理员身份运行" : "当前以普通权限运行"
                                        color: adminRow.supported && hotkey.elevated ? "#997126" : "#687080"
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                        wrapMode: Text.WordWrap
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: "右键单击托盘图标，选择「退出」后重新启动生效。开启后，整个应用每次启动都会申请管理员权限，请按 Windows 提示确认。"
                                        color: "#687080"
                                        font.pixelSize: 11
                                        wrapMode: Text.WordWrap
                                    }
                                }
                                CpToggle {
                                    objectName: "alwaysAdminToggle"
                                    Accessible.name: adminTitle.text
                                    enabled: adminRow.supported
                                    checked: adminRow.supported && hotkey.alwaysAdmin
                                    onToggled: {
                                        if (adminRow.supported)
                                            hotkey.setAlwaysAdmin(checked)
                                    }
                                }
                            }

                            Rectangle {
                                visible: adminRow.supported
                                Layout.fillWidth: true
                                Layout.preferredHeight: 1
                                color: "#1312151C"
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 9
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "全局一键隐藏热键"; color: "#12151C"; font.pixelSize: 13; font.weight: Font.DemiBold }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: hotkey.statusText
                                        color: hotkey.warning.length > 0 ? "#997126" : "#15803D"
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                    }
                                }
                                CpSegmented {
                                    Layout.fillWidth: true
                                    model: ["自动", "Alt+W", "Alt+Shift+W"]
                                    currentIndex: setup.optionIndex(hotkey.selectedOption)
                                    onSelected: function(index) {
                                        hotkey.setOption(["AUTO", "ALT", "ALT_SHIFT"][index])
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: "隐藏或恢复电脑端画面，保持连接。单端息屏时隐藏不会点亮手机，按手机电源键可接管。"
                                    color: "#848B99"
                                    font.pixelSize: 11
                                    wrapMode: Text.WordWrap
                                }
                                Text {
                                    visible: hotkey.warning.length > 0
                                    Layout.fillWidth: true
                                    text: hotkey.warning
                                    color: "#997126"
                                    font.pixelSize: 11
                                    wrapMode: Text.WordWrap
                                }
                            }

                            Item { Layout.preferredHeight: 6 }
                        }
                    }
                }
            }
        }
    }
}
