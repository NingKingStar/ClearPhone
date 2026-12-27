#include "DirectController.h"

#include "DeviceStore.h"
#include "DirectAudio.h"
#include "DirectKeyboard.h"
#include "Protocol.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHostAddress>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScreen>
#include <QStandardPaths>
#include <QScopedValueRollback>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QWindow>
#include <QUuid>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include <algorithm>

namespace clearphone {

namespace {

bool keyguardOpen(const QString &text, bool *uninitialized)
{
    static const QRegularExpression screenOff(
        QStringLiteral("(?:^|[ \\t])(?:mAwake|mScreenOnFully)[ \\t]*=[ \\t]*false(?:[ \\t]|$)"),
        QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
    if (screenOff.match(text).hasMatch())
        return false;
    static const QRegularExpression keyguardStart(
        QStringLiteral("^([ \\t]*)KeyguardServiceDelegate\\b[^\\r\\n]*"),
        QRegularExpression::MultilineOption);
    const QRegularExpressionMatch start = keyguardStart.match(text);
    if (!start.hasMatch())
        return false;
    const int baseIndent = start.captured(1).size();
    const QStringList rows = text.mid(start.capturedEnd()).split(QRegularExpression(QStringLiteral("\\r?\\n")));
    QStringList section;
    for (const QString &row : rows) {
        if (!row.trimmed().isEmpty()) {
            int indent = 0;
            while (indent < row.size() && (row.at(indent) == QLatin1Char(' ') || row.at(indent) == QLatin1Char('\t')))
                ++indent;
            if (indent <= baseIndent)
                break;
        }
        section.append(row);
    }
    const QString block = section.join(QLatin1Char('\n'));
    const auto hasLine = [&](const QString &pattern) {
        return QRegularExpression(QStringLiteral("^[ \\t]*") + pattern + QStringLiteral("[ \\t]*$"),
                                  QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption)
            .match(block).hasMatch();
    };
    // Some virtual devices never initialize the policy delegate's user.
    // Its cached occlusion flag then conflicts with the live keyguard state.
    *uninitialized = hasLine("currentUser=-10000") && hasLine("showing=false")
        && hasLine("inputRestricted=false") && hasLine("screenState=SCREEN_STATE_ON")
        && hasLine("interactiveState=INTERACTIVE_STATE_AWAKE")
        && hasLine("showingAndNotOccluded=true");
    return hasLine(QStringLiteral("showing[ \\t]*=[ \\t]*false"))
        && hasLine(QStringLiteral("inputRestricted[ \\t]*=[ \\t]*false"))
        && !hasLine(QStringLiteral("showingAndNotOccluded[ \\t]*=[ \\t]*true"))
        && !hasLine(QStringLiteral("screenState[ \\t]*=[ \\t]*SCREEN_STATE_(?:OFF|TURNING_OFF)"));
}

QString explainScrcpyError(const QString &line)
{
    if (line.contains(QStringLiteral("INJECT_EVENTS"), Qt::CaseInsensitive)
        || line.contains(QStringLiteral("injecting input events requires"), Qt::CaseInsensitive)) {
        return QStringLiteral("手机系统没有授予 scrcpy 直接操控权限。请使用局域网模式或检查调试设置。");
    }
    if (line.contains(QStringLiteral("unauthorized"), Qt::CaseInsensitive)
        || line.contains(QStringLiteral("device not found"), Qt::CaseInsensitive)
        || line.contains(QStringLiteral("no devices"), Qt::CaseInsensitive)) {
        return QStringLiteral("手机断开或撤销了调试授权。请重新确认后再打开。");
    }
    if (line.contains(QStringLiteral("MediaCodec"), Qt::CaseInsensitive)
        || line.contains(QStringLiteral("Encoder error"), Qt::CaseInsensitive)
        || line.contains(QStringLiteral("Could not open"), Qt::CaseInsensitive)
            && line.contains(QStringLiteral("encoder"), Qt::CaseInsensitive)) {
        return QStringLiteral("手机编码器未能以当前参数开始，请先尝试较低的帧率上限。");
    }
    return {};
}

QString commandError(const DirectController *, QProcess &process)
{
    const QString err = QString::fromUtf8(process.readAllStandardError()).trimmed();
    if (!err.isEmpty())
        return err.left(200);
    return QStringLiteral("命令未能完成。");
}

// Only the first global entries matter. Vendor dumps may repeat both
// fields per display, followed by hundreds of KB of unrelated history.
const QString powerProbe = QStringLiteral(
    "dumpsys power 2>/dev/null | awk '"
    "/^[[:space:]]*mWakefulness=[A-Za-z]/ && !w {print; w=1} "
    "/^[[:space:]]*mLastSleepReason=[A-Za-z0-9_]/ && !r {print; r=1} "
    "w && r {exit}' || dumpsys power");

// One full SurfaceFlinger dump can hold up composition for several vsyncs.
// Keep the display boundaries so an external panel cannot supply the state.
const QString panelSummary = QStringLiteral(
    "; dumpsys SurfaceFlinger --displays 2>/dev/null | "
    "grep -E '^[[:space:]]*((Virtual )?Display [0-9]+|connectionType=|powerMode=)' || :");
const QString panelFull = QStringLiteral(
    "; dumpsys SurfaceFlinger | grep isPoweredOn || { dumpsys power; dumpsys display; }");

QString bridgeReply(const QString &out)
{
    static const QRegularExpression field(
        R"(^Result: Bundle\[\{cp=(ask|ready|live|busy|gone|stop|idle|request[0-9a-f]{32})\}\]$)");
    return field.match(out.trimmed()).captured(1);
}

} // namespace

int DirectController::displaySummaryState(const QString &text)
{
    int internal = 0, state = -1;
    bool physical = false, inPanel = false;
    for (const QString &raw : text.split('\n')) {
        const QString line = raw.trimmed();
        // A virtual display can have its own powerMode and no connectionType.
        // End the previous section even when the virtual display is active.
        if (line.startsWith("Display ") || line.startsWith("Virtual Display ")) {
            physical = line.startsWith("Display ");
            inPanel = false;
        } else if (line.startsWith("connectionType=")) {
            inPanel = physical && line == "connectionType=Internal";
            if (inPanel && ++internal > 1)
                return -1;
        } else if (inPanel && line.startsWith("powerMode=")) {
            if (state >= 0 || (line != "powerMode=On" && line != "powerMode=Off"))
                return -1;
            state = line == "powerMode=On" ? 1 : 0;
        }
    }
    return state;
}

int DirectController::readDisplayProbe(const QString &text)
{
    if (m_panelProbe == PanelProbe::Full)
        return displayStateFromDumps(text);
    const int summary = displaySummaryState(text);
    if (m_panelProbe == PanelProbe::Summary) {
        if (summary < 0)
            m_panelProbe = PanelProbe::Full;
        return summary;
    }
    // Android may report logical ON even with a scrcpy panel override.
    // Trust the short dump only after comparing it with a physical OFF.
    const int full = displayStateFromDumps(text);
    if (summary < 0 || (full >= 0 && summary != full))
        m_panelProbe = PanelProbe::Full;
    else if (full == 0)
        m_panelProbe = text.contains("isPoweredOn=0") ? PanelProbe::Summary : PanelProbe::Full;
    return full;
}

int DirectController::displayStateFromDumps(const QString &text)
{
    static const QRegularExpression poweredPattern(QStringLiteral("isPoweredOn=([01])"));
    const QRegularExpressionMatch powered = poweredPattern.match(text);
    if (powered.hasMatch())
        return powered.captured(1) == QStringLiteral("1") ? 1 : 0;
    static const QRegularExpression statePatterns[]{
        QRegularExpression(QStringLiteral("^[ \\t]*mState[ \\t]*=[ \\t]*(ON|OFF)[ \\t]*\\r?$"),
                           QRegularExpression::MultilineOption),
        QRegularExpression(QStringLiteral("^[ \\t]*mScreenState[ \\t]*=[ \\t]*(ON|OFF)[ \\t]*\\r?$"),
                           QRegularExpression::MultilineOption),
        QRegularExpression(QStringLiteral("^[ \\t]*Display State[ \\t]*=[ \\t]*(ON|OFF)[ \\t]*\\r?$"),
                           QRegularExpression::MultilineOption),
    };
    for (const QRegularExpression &pattern : statePatterns) {
        const QRegularExpressionMatch state = pattern.match(text);
        if (state.hasMatch())
            return state.captured(1) == QStringLiteral("ON") ? 1 : 0;
    }
    return -1;
}

int DirectController::wakefulnessFromDumps(const QString &text, QString *sleepReason)
{
    if (sleepReason)
        sleepReason->clear();
    static const QRegularExpression wakePattern(
        QStringLiteral("^[ \\t]*mWakefulness=([A-Za-z]+)"),
        QRegularExpression::MultilineOption);
    const QRegularExpressionMatch wake = wakePattern.match(text);
    if (!wake.hasMatch())
        return -1;
    if (sleepReason) {
        static const QRegularExpression reasonPattern(
            QStringLiteral("^[ \\t]*mLastSleepReason=([A-Za-z0-9_]+)"),
            QRegularExpression::MultilineOption);
        const QRegularExpressionMatch reason = reasonPattern.match(text);
        if (reason.hasMatch())
            *sleepReason = reason.captured(1).toLower();
    }
    return wake.captured(1) == QStringLiteral("Awake") ? 1 : 0;
}

DirectController::DirectController(DeviceStore *store, QObject *parent)
    : QObject(parent)
    , m_store(store)
{
    m_identitySalt.resize(32);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(m_identitySalt.data()), 8);
    m_root = locateRoot();
    const QString directory = QDir(m_root).filePath(QStringLiteral("scrcpy"));
    m_adbPath = QDir(directory).filePath(QStringLiteral("adb.exe"));
    m_scrcpyPath = QDir(directory).filePath(QStringLiteral("scrcpy.exe"));
    m_serverPath = QDir(directory).filePath(QStringLiteral("scrcpy-server"));
    m_available = QFileInfo::exists(m_adbPath) && QFileInfo::exists(m_scrcpyPath)
        && QFileInfo::exists(m_serverPath);
    m_notice = m_available ? QStringLiteral("正在查找已授权的设备…")
                           : QStringLiteral("本机缺少官方 scrcpy 组件，请使用完整 Windows 便携包。");

    connect(&m_bridgeTimer, &QTimer::timeout, this, &DirectController::pollBridge);
    // An idle phone can disappear while the PC is showing a resume prompt.
    // It expires locally even if no further ADB command succeeds.
    m_bridgeApproval.setSingleShot(true);
    m_bridgeApproval.setTimerType(Qt::PreciseTimer);
    m_bridgeApproval.setInterval(30000);
    connect(&m_bridgeApproval, &QTimer::timeout, this, &DirectController::checkBridgeApprovalExpiry);
    // ADB waits pump events. This deadline must also fire inside a stuck poll,
    // during transport recovery, or if the ADB server disappears altogether.
    m_bridgeWatchdog.setSingleShot(true);
    m_bridgeWatchdog.setInterval(5000);
    m_bridgeWatchdog.setTimerType(Qt::PreciseTimer);
    connect(&m_bridgeWatchdog, &QTimer::timeout, this, [this] {
        clearBridge();
        stop();
        setError(QStringLiteral("手机直控状态确认超时，已停止直控和重试。请检查连接后重新发起。"));
    });
    m_reconnect.setSingleShot(true);
    connect(&m_reconnect, &QTimer::timeout, this, [this] {
        const auto id = m_reconnectId;
        if (id.isEmpty() || !m_store || !m_store->find(id).value("auto").toBool()
            || m_busy || m_scrcpy || (m_running && !m_paused))
            return;
        if (m_paused) {
            if (m_standbyPlan.value("profileId") != id)
                return;
            if (!retryWaiting() && m_paused && m_reconnectId == id)
                scheduleReconnect(id);
        } else if (savedProfile({}).value("id") == id) {
            connectSaved();
        }
    });
    m_windowTimer.setInterval(100);
    connect(&m_windowTimer, &QTimer::timeout, this, &DirectController::updateDockWindow);
    m_watchTimer.setInterval(450);
    connect(&m_watchTimer, &QTimer::timeout, this, [this] {
        if (m_renderFps >= 0 && m_fpsDeadline.hasExpired())
            setRenderFps(-1);
        if (!m_frameReady || checkingAudio())
            checkPlayback();
        if (m_frameReady)
            checkPhoneDisplay();
    });
}

DirectController::~DirectController()
{
    close();
}

void DirectController::setVideoPreferences(const QString &resolution, int fps)
{
    m_preferredResolution = resolution;
    m_preferredFps = fps;
    emit profilesChanged();
}

QVariantList DirectController::profiles() const
{
    // Old records contain the route used at the last successful connection.
    // Display and start with the same current preference, including auto-connect.
    QVariantList records = m_store ? m_store->list() : QVariantList{};
    for (auto &value : records) {
        QVariantMap record = value.toMap();
        record.insert(QStringLiteral("audio"), m_audioPreference);
        // Keep legacy per-device values until the user selects a preference.
        if (!m_preferredResolution.isEmpty())
            record.insert(QStringLiteral("res"), m_preferredResolution);
        if (m_preferredFps)
            record.insert(QStringLiteral("fps"), m_preferredFps);
        value = record;
    }
    return records;
}

bool DirectController::setAudioPreference(const QString &audio)
{
    if ((audio != "pc" && audio != "phone") || m_audioPreference == audio
        || m_busy || m_stopping || checkingAudio() || !m_bridgeRequest.isEmpty())
        return false;
    if (m_running && !m_paused) {
        if (!m_frameReady || !m_scrcpy || m_transportLost || m_switching)
            return false;
        if (audio == "pc") {
            startAudio();
            return true;
        }
        stopAudio();
    }
    commitAudio(audio);
    return true;
}

void DirectController::commitAudio(const QString &audio)
{
    m_audioPreference = audio;
    if (m_running && !m_paused)
        m_activePlan.insert("audio", audio);
    if (!m_standbyPlan.isEmpty())
        m_standbyPlan.insert("audio", audio);
    if (!m_bridgePlan.isEmpty())
        m_bridgePlan.insert("audio", audio);
    emit audioPreferenceChanged();
    emit profilesChanged();
    emitStatus();
}

void DirectController::startAudio()
{
    // Both video backends stay connected while this audio-only client changes.
    auto *process = new QProcess(this);
    m_audioProcess = process;
    process->setWorkingDirectory(QDir(m_root).filePath("scrcpy"));
    process->setProcessEnvironment(adbEnvironment());
    process->setProcessChannelMode(QProcess::MergedChannels);
    connect(process, &QProcess::readyRead, this, [this, process] {
        while (m_audioProcess == process && process->canReadLine()) {
            if (DirectAudio::isFailure(QString::fromUtf8(process->readLine()))) {
                failAudio();
                return;
            }
        }
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (process == m_audioProcess && error == QProcess::FailedToStart)
            failAudio();
    });
    connect(process, &QProcess::finished, this, [this, process](int code) {
        if (process != m_audioProcess)
            return;
        if (m_frameReady && m_audioReady && (m_transportLost || code == 2)) {
            suspendFor("offline");
            return;
        }
        failAudio();
    });
    QTimer::singleShot(10000, process, [this, process] {
        if (process == m_audioProcess && !m_audioReady)
            failAudio();
    });
    QStringList args{"-s", m_activePlan.value("serial").toString(), "--no-video",
                     "--no-control", "--no-window", "--no-power-on"};
    process->start(m_scrcpyPath, args + DirectAudio::arguments("pc"));
    emitStatus();
}

void DirectController::stopAudio()
{
    m_audioReady = false;
    auto *process = m_audioProcess;
    m_audioProcess = nullptr;
    if (!process)
        return;
    process->disconnect(this);
    if (process->state() != QProcess::NotRunning) {
        process->kill();
        process->waitForFinished(500);
    }
    process->deleteLater();
}

QString DirectController::locateRoot() const
{
    QDir directory(QCoreApplication::applicationDirPath());
    for (int depth = 0; depth < 6; ++depth) {
        if (QFileInfo::exists(directory.filePath(QStringLiteral("scrcpy/scrcpy.exe")))
            && QFileInfo::exists(directory.filePath(QStringLiteral("scrcpy/adb.exe")))) {
            return directory.absolutePath();
        }
        if (!directory.cdUp())
            break;
    }
    return QCoreApplication::applicationDirPath();
}

QProcessEnvironment DirectController::safeEnvironment() const
{
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    static const QRegularExpression blocked(
        QStringLiteral("^(ADB|ANDROID_ADB_SERVER_ADDRESS|ANDROID_ADB_SERVER_PORT|ADB_SERVER_SOCKET|ADB_MDNS_AUTO_CONNECT|SCRCPY_SERVER_PATH|SDL_VIDEODRIVER)$"),
        QRegularExpression::CaseInsensitiveOption);
    const QStringList keys = environment.keys();
    for (const QString &key : keys) {
        if (blocked.match(key).hasMatch())
            environment.remove(key);
    }
    return environment;
}

QProcessEnvironment DirectController::adbEnvironment() const
{
    QProcessEnvironment environment = safeEnvironment();
    environment.insert(QStringLiteral("ADB"), m_adbPath);
    environment.insert(QStringLiteral("ADB_SERVER_SOCKET"),
                       QStringLiteral("tcp:127.0.0.1:%1").arg(m_adbPort));
    environment.insert(QStringLiteral("ADB_MDNS_AUTO_CONNECT"), QStringLiteral("adb-tls-connect"));
    environment.insert(QStringLiteral("SCRCPY_SERVER_PATH"), m_serverPath);
    return environment;
}

DirectController::CommandResult DirectController::runCommand(
    const QString &program, const QStringList &arguments, const QProcessEnvironment &environment,
    const QString &workingDirectory, int timeoutMs, const QByteArray &input) const
{
    CommandResult result;
    QProcess process;
    process.setProgram(program);
    process.setArguments(arguments);
    process.setProcessEnvironment(environment);
    process.setWorkingDirectory(workingDirectory);
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start();
    if (!process.waitForStarted(1500)) {
        result.err = process.errorString();
        return result;
    }
    if (!input.isEmpty()) {
        process.write(input);
        process.closeWriteChannel();
    } else {
        process.closeWriteChannel();
    }
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
                     &loop, &QEventLoop::quit);
    QObject::connect(&timeout, &QTimer::timeout, &loop, [&] {
        result.timedOut = true;
        process.kill();
        loop.quit();
    });
    timeout.start(timeoutMs);
    loop.exec();
    if (result.timedOut) {
        process.waitForFinished(500);
        result.err = QStringLiteral("命令执行超时。");
        return result;
    }
    result.code = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : 1;
    result.out = QString::fromUtf8(process.readAllStandardOutput());
    result.err = QString::fromUtf8(process.readAllStandardError());
    return result;
}

bool DirectController::ensureAdb(QString *error)
{
    if (!m_available) {
        if (error)
            *error = QStringLiteral("未找到官方 scrcpy 组件，请完整解压 Windows 便携包。");
        return false;
    }
    if (m_adbServer && m_adbServer->state() == QProcess::Running && m_adbPort > 0)
        return true;
    QTcpServer portServer;
    if (!portServer.listen(QHostAddress::LocalHost, 0)) {
        if (error)
            *error = QStringLiteral("无法为本地无线调试服务分配端口。");
        return false;
    }
    m_adbPort = portServer.serverPort();
    portServer.close();
    if (m_adbServer) {
        m_adbServer->disconnect(this);
        m_adbServer->kill();
        m_adbServer->waitForFinished(1000);
        m_adbServer->deleteLater();
    }
    m_adbServer = new QProcess(this);
    const QString directory = QDir(m_root).filePath(QStringLiteral("scrcpy"));
    m_adbServer->setProgram(m_adbPath);
    m_adbServer->setArguments({QStringLiteral("-L"),
                               QStringLiteral("tcp:%1").arg(m_adbPort),
                               QStringLiteral("nodaemon"), QStringLiteral("server")});
    m_adbServer->setWorkingDirectory(directory);
    m_adbServer->setProcessEnvironment(adbEnvironment());
    m_adbServer->setStandardOutputFile(QProcess::nullDevice());
    m_adbServer->setStandardErrorFile(QProcess::nullDevice());
    m_adbServer->start();
    if (!m_adbServer->waitForStarted(1500)) {
        if (error)
            *error = QStringLiteral("无法启动本机无线调试服务。");
        return false;
    }
    const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + 4500;
    QProcess *server = m_adbServer;
    bool alive = false;
    while (QDateTime::currentMSecsSinceEpoch() < deadline
           && m_adbServer->state() == QProcess::Running) {
        QTcpSocket probe;
        probe.connectToHost(QHostAddress::LocalHost, static_cast<quint16>(m_adbPort));
        if (probe.waitForConnected(90)) {
            alive = true;
            break;
        }
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 40);
        // aboutToQuit may have closed the ADB server during processEvents().
        if (m_adbServer != server)
            return false;
    }
    if (!alive) {
        m_adbServer->kill();
        m_adbServer->waitForFinished(1000);
        if (error)
            *error = QStringLiteral("无法启动本机无线调试服务。");
        return false;
    }
    connect(server, &QProcess::finished, this, [this, server] {
        if (server == m_adbServer) {
            m_adbPort = 0;
            m_adbServer = nullptr;
            server->deleteLater();
        }
    });
    return true;
}

QVariantList DirectController::parseDeviceRows(const QString &text) const
{
    QVariantList rows;
    static const QRegularExpression linePattern(
        QStringLiteral("^([^\\s]+)\\s+(device|unauthorized|offline|recovery|sideload|bootloader|authorizing|no permissions)(?:\\s|$)(.*)$"));
    static const QRegularExpression transportPattern(QStringLiteral("(?:^|\\s)transport_id:(\\d{1,12})(?:\\s|$)"));
    static const QRegularExpression modelPattern(QStringLiteral("(?:^|\\s)model:([\\w.-]{1,80})(?:\\s|$)"));
    for (const QString &line : text.split(QRegularExpression(QStringLiteral("\\r?\\n")))) {
        const QRegularExpressionMatch match = linePattern.match(line);
        if (!match.hasMatch() || !safeSerial(match.captured(1)))
            continue;
        const QString serial = match.captured(1);
        bool exists = false;
        for (const QVariant &row : rows) {
            if (row.toMap().value(QStringLiteral("serial")).toString() == serial)
                exists = true;
        }
        if (exists)
            continue;
        const QString meta = match.captured(3);
        const QString transportId = transportPattern.match(meta).captured(1);
        QString model = modelPattern.match(meta).captured(1).replace(QLatin1Char('_'), QLatin1Char(' '));
        const bool emulator = serial.startsWith(QStringLiteral("emulator-"));
        if (emulator && !model.isEmpty())
            model += QStringLiteral(" · 模拟器");
        const QString mode = emulator ? QStringLiteral("usb")
            : (serial.contains(QStringLiteral("_adb-tls-connect"), Qt::CaseInsensitive)
               || serial.contains(QRegularExpression(QStringLiteral(":\\d+$")))) ? QStringLiteral("wireless")
                                                                                : QStringLiteral("usb");
        rows.append(QVariantMap{
            {QStringLiteral("serial"), serial},
            {QStringLiteral("state"), match.captured(2)},
            {QStringLiteral("model"), model},
            {QStringLiteral("mode"), mode},
            {QStringLiteral("transportId"), transportId},
        });
    }
    return rows;
}

void DirectController::refreshDevices()
{
    if (!m_available || m_refreshing)
        return;
    m_refreshing = true;
    QString failure;
    if (ensureAdb(&failure)) {
        const CommandResult result = runCommand(
            m_adbPath, {QStringLiteral("devices"), QStringLiteral("-l")}, adbEnvironment(),
            QDir(m_root).filePath(QStringLiteral("scrcpy")), 4500);
        if (result.code == 0) {
            m_devices = parseDeviceRows(result.out);
            m_error.clear();
        } else {
            m_devices.clear();
            m_error = result.err.trimmed().isEmpty() ? QStringLiteral("本机 ADB 暂不可用。")
                                                     : result.err.trimmed().left(200);
        }
    } else {
        m_devices.clear();
        m_error = failure;
    }
    m_ready = false;
    bool unauthorized = false;
    bool authorized = false;
    for (const QVariant &value : std::as_const(m_devices)) {
        const QString state = value.toMap().value(QStringLiteral("state")).toString();
        authorized |= state == QStringLiteral("device");
        unauthorized |= state == QStringLiteral("unauthorized");
    }
    m_ready = authorized;
    if (m_error.isEmpty()) {
        if (authorized)
            m_notice = QStringLiteral("已检测到调试授权的设备。只有开始后才启动控制窗口。");
        else if (unauthorized)
            m_notice = QStringLiteral("请在手机上确认允许此电脑调试，再刷新。");
        else
            m_notice = QStringLiteral("请打开手机无线调试或连接 USB 数据线。");
    }
    m_refreshing = false;
    emit devicesChanged();
    emitStatus();
}

QString DirectController::adbProp(const QString &serial, const QString &property,
                                  int timeoutMs) const
{
    const CommandResult result = runCommand(
        m_adbPath, {QStringLiteral("-s"), serial, QStringLiteral("shell"),
                    QStringLiteral("getprop"), property},
        adbEnvironment(), QDir(m_root).filePath(QStringLiteral("scrcpy")), timeoutMs);
    return result.code == 0 ? result.out.trimmed() : QString();
}

QVariantMap DirectController::deviceIdentity(const QString &serial) const
{
    auto valid = [](const QString &value, const QRegularExpression &pattern) {
        return pattern.match(value).hasMatch() ? value : QString();
    };
    static const QRegularExpression propertyPattern(QStringLiteral("^[a-zA-Z0-9_.-]{3,100}$"));
    static const QRegularExpression guidPattern(QStringLiteral("^[a-zA-Z0-9-]{6,100}$"));
    static const QRegularExpression androidPattern(QStringLiteral("^[0-9a-fA-F]{16}$"));
    const QString serialValue = valid(adbProp(serial, QStringLiteral("ro.serialno"), 1250),
                                      propertyPattern);
    const QString hardware =
        QRegularExpression(QStringLiteral("^(unknown|null|none|0+)$"),
                           QRegularExpression::CaseInsensitiveOption)
                .match(serialValue).hasMatch()
        ? QString()
        : serialValue;
    const QString guid = valid(adbProp(serial, QStringLiteral("persist.adb.wifi.guid"), 1250),
                               guidPattern);
    QString androidId;
    if (hardware.isEmpty() && guid.isEmpty()) {
        const CommandResult result = runCommand(
            m_adbPath, {QStringLiteral("-s"), serial, QStringLiteral("shell"),
                        QStringLiteral("settings"), QStringLiteral("get"),
                        QStringLiteral("secure"), QStringLiteral("android_id")},
            adbEnvironment(), QDir(m_root).filePath(QStringLiteral("scrcpy")), 1200);
        if (result.code == 0) {
            const QString value = valid(result.out.trimmed(), androidPattern);
            androidId = value.toLower();
        }
    }
    return {
        {QStringLiteral("hardware"), hardware},
        {QStringLiteral("guid"), guid},
        {QStringLiteral("androidId"), androidId},
    };
}

QString DirectController::profileId(const QVariantMap &identity, const QString &mode) const
{
    if (!m_store)
        return {};
    return m_store->identify(mode, identity.value(QStringLiteral("hardware")).toString(),
                             identity.value(QStringLiteral("guid")).toString(),
                             identity.value(QStringLiteral("androidId")).toString());
}

bool DirectController::phoneUnlocked(const QString &serial) const
{
    const CommandResult result = runCommand(
        m_adbPath, {QStringLiteral("-s"), serial, QStringLiteral("shell"),
                    QStringLiteral("dumpsys"), QStringLiteral("window"), QStringLiteral("policy")},
        adbEnvironment(), QDir(m_root).filePath(QStringLiteral("scrcpy")), 1500);
    if (result.code != 0)
        return false;
    bool uninitialized = false;
    if (keyguardOpen(result.out, &uninitialized))
        return true;
    if (!uninitialized)
        return false;
    const auto live = runCommand(m_adbPath, {"-s", serial, "shell", "dumpsys", "activity", "activities"},
                                 adbEnvironment(), QDir(m_root).filePath("scrcpy"), 1500);
    static const QRegularExpression open(
        R"((?:^|\n)\s*KeyguardController:\s+mKeyguardShowing=false\s+mAodShowing=false\s+mKeyguardGoingAway=false\s+Occluded=false DismissingKeyguardActivity=null TurnScreenOnActivity=null at display=0\s)");
    return live.code == 0 && open.match(live.out).hasMatch();
}

bool DirectController::singleScreenSession() const
{
    return !m_activePlan.value(QStringLiteral("dualScreen"), m_dualScreen).toBool();
}

int DirectController::phoneDisplayState(const QString &serial) const
{
    if (serial.isEmpty())
        return -1;
    const QString directory = QDir(m_root).filePath(QStringLiteral("scrcpy"));
    CommandResult result = runCommand(
        m_adbPath, {QStringLiteral("-s"), serial, QStringLiteral("shell"),
                    QStringLiteral("dumpsys SurfaceFlinger | grep -E 'isPoweredOn|mState|mScreenState|Display State'")},
        adbEnvironment(), directory, 1600);
    if (result.code == 0) {
        const int state = displayStateFromDumps(result.out);
        if (state >= 0)
            return state;
    }
    result = runCommand(
        m_adbPath, {QStringLiteral("-s"), serial, QStringLiteral("shell"),
                    QStringLiteral("dumpsys"), QStringLiteral("display")},
        adbEnvironment(), directory, 1600);
    return result.code == 0 ? displayStateFromDumps(result.out) : -1;
}

int DirectController::phoneWakefulness(const QString &serial, QString *sleepReason) const
{
    if (sleepReason)
        sleepReason->clear();
    if (serial.isEmpty())
        return -1;
    const CommandResult result = runCommand(
        m_adbPath, {QStringLiteral("-s"), serial, QStringLiteral("shell"),
                    powerProbe},
        adbEnvironment(), QDir(m_root).filePath(QStringLiteral("scrcpy")), 1600);
    if (result.code != 0)
        return -1;
    return wakefulnessFromDumps(result.out, sleepReason);
}

void DirectController::checkPhoneDisplay()
{
    if (!m_frameReady || !m_running || m_paused || m_busy || m_stopping
        || m_checkingGuard || !m_scrcpy || m_displayProbe)
        return;
    const QString serial = m_activePlan.value(QStringLiteral("serial")).toString();
    if (serial.isEmpty())
        return;
    if (!singleScreenSession()) {
        m_checkingGuard = true;
        const bool unlocked = phoneUnlocked(serial);
        m_checkingGuard = false;
        if (!unlocked && m_running && !m_paused)
            suspendFor(QStringLiteral("locked"));
        return;
    }
    // Keep the handset usable until the desktop has a visible picture.
    if (m_phoneActive || (!m_displayGuardArmed && !m_dockVisible))
        return;

    const auto displayRevision = m_displayRevision;
    QProcess *probe = new QProcess(this);
    m_displayProbe = probe;
    m_displayProbeOutput.clear();
    probe->setProgram(m_adbPath);
    QString command = powerProbe;
    if (m_panelProbe != PanelProbe::Full)
        command += panelSummary;
    if (m_panelProbe != PanelProbe::Summary)
        command += panelFull;
    probe->setArguments({QStringLiteral("-s"), serial, QStringLiteral("shell"), command});
    probe->setWorkingDirectory(QDir(m_root).filePath(QStringLiteral("scrcpy")));
    probe->setProcessEnvironment(adbEnvironment());
    connect(probe, &QProcess::readyReadStandardOutput, this, [this, probe] {
        if (probe == m_displayProbe)
            m_displayProbeOutput.append(probe->readAllStandardOutput());
    });
    connect(probe, &QProcess::finished, this,
            [this, probe, serial, displayRevision](int exitCode, QProcess::ExitStatus) {
        if (probe != m_displayProbe)
            return;
        m_displayProbe = nullptr;
        m_displayProbeOutput.append(probe->readAllStandardOutput());
        probe->deleteLater();
        if (displayRevision != m_displayRevision || exitCode != 0 || !m_running || m_paused || m_phoneActive)
            return;

        struct GuardReset {
            bool &flag;
            ~GuardReset() { flag = false; }
        } reset{m_checkingGuard};
        m_checkingGuard = true;
        const QString dump = QString::fromUtf8(m_displayProbeOutput);
        const int state = readDisplayProbe(dump);
        QString sleepReason;
        const int wakefulness = wakefulnessFromDumps(dump, &sleepReason);
        if (!m_displayGuardArmed) {
            if (state == 0) {
                m_displayGuardArmed = true;
                m_displayGuardTicks = 0;
                m_sleepIntentTicks = 0;
                m_forceScreenOff = false;
            } else if (state == 1 && (m_forceScreenOff || ++m_displayGuardTicks >= 2)) {
                m_displayGuardTicks = 0;
                if (setPhoneDisplayPower(serial, false)) {
                    m_displayGuardArmed = true;
                    m_forceScreenOff = false;
                    acquireDirectWakeLock(serial);
                } else {
                    setNotice(QStringLiteral("无法自动熄灭手机屏幕，请检查设备连接或使用双端亮屏。"));
                }
            }
            return;
        }
        const bool userSleep = wakefulness == 0
            && (sleepReason == QStringLiteral("power_button")
                || sleepReason == QStringLiteral("sleep_button")
                || sleepReason == QStringLiteral("4")
                || sleepReason == QStringLiteral("6"));
        if (userSleep) {
            // scrcpy keeps Android awake while only the physical display is off.
            // One physical power press therefore sleeps the device; recognize it
            // immediately and hand the display back instead of requiring a second press.
            m_sleepIntentTicks = 0;
            handOverToPhone(true);
            return;
        }
        if (state == 1) {
            m_displayGuardTicks = 0;
            m_sleepIntentTicks = 0;
            // Some launchers wake the display when opening Recents. The
            // desktop requested that transition, so retain control.
            if (!m_recentsWakeDeadline.hasExpired() || m_recentsPanelOn) {
                m_recentsPanelOn = true;
                m_recentsOffTicks = 0;
                if (++m_recentsRetryTicks % 3 == 1)
                    setPhoneDisplayPower(serial, false);
                return;
            }
            handOverToPhone(false);
            return;
        }
        if (state != 0)
            return;
        if (m_recentsPanelOn && ++m_recentsOffTicks >= 3) {
            m_recentsPanelOn = false;
            m_recentsOffTicks = 0;
        }

        if (wakefulness == 0) {
            // Some devices cannot create the shell wake lock. Recover once Android
            // times out so the computer can keep controlling while the panel stays off.
            if (++m_displayGuardTicks >= 2) {
                m_displayGuardTicks = 0;
                if (setPhoneDisplayPower(serial, false)) {
                    m_displayGuardArmed = true;
                    acquireDirectWakeLock(serial);
                }
            }
        } else {
            m_displayGuardTicks = 0;
        }
    });
    QTimer::singleShot(2200, probe, [this, probe] {
        if (probe == m_displayProbe)
            probe->kill();
    });
    probe->start();
}

bool DirectController::acquireDirectWakeLock(const QString &serial)
{
    if (serial.isEmpty())
        return false;
    if (m_directWakeLock && m_wakeLockSerial == serial)
        return true;
    if (m_directWakeLock)
        releaseDirectWakeLock();
    const CommandResult result = runCommand(
        m_adbPath, {QStringLiteral("-s"), serial, QStringLiteral("shell"),
                    QStringLiteral("cmd"), QStringLiteral("power"),
                    QStringLiteral("set-wakelock"), QStringLiteral("acquire"),
                    QStringLiteral("-d"), QStringLiteral("0"),
                    QStringLiteral("PARTIAL_WAKE_LOCK")},
        adbEnvironment(), QDir(m_root).filePath(QStringLiteral("scrcpy")), 1600);
    if (result.code == 0 && result.out.contains(QStringLiteral("held=true"))
        && !result.out.contains(QStringLiteral("Exception"), Qt::CaseInsensitive)) {
        m_directWakeLock = true;
        m_wakeLockSerial = serial;
        return true;
    }
    return false;
}

void DirectController::releaseDirectWakeLock()
{
    const QString serial = m_wakeLockSerial;
    const bool held = m_directWakeLock;
    m_directWakeLock = false;
    m_wakeLockSerial.clear();
    if (!held || serial.isEmpty())
        return;
    runCommand(m_adbPath,
               {QStringLiteral("-s"), serial, QStringLiteral("shell"),
                QStringLiteral("cmd"), QStringLiteral("power"),
                QStringLiteral("set-wakelock"), QStringLiteral("release"),
                QStringLiteral("-d"), QStringLiteral("0"),
                QStringLiteral("PARTIAL_WAKE_LOCK")},
               adbEnvironment(), QDir(m_root).filePath(QStringLiteral("scrcpy")), 1200);
}

bool DirectController::shouldPrepareRefresh(bool on) const
{
    return !on && singleScreenSession() && m_activePlan.value("fps").toInt() == 120;
}

bool DirectController::setPhoneDisplayPower(const QString &serial, bool on)
{
    if (serial.isEmpty())
        return false;
    const QString directory = QDir(m_root).filePath(QStringLiteral("scrcpy"));
    const auto waitForState = [&](int expected, int timeoutMs) {
        QElapsedTimer timer;
        timer.start();
        for (;;) {
            if (phoneDisplayState(serial) == expected)
                return true;
            if (timer.elapsed() >= timeoutMs)
                return false;
            QThread::msleep(80);
        }
    };
    const auto revision = m_displayRevision;
    if (on && phoneWakefulness(serial) != 1)
        runCommand(m_adbPath, {"-s", serial, "shell", "input", "keyevent", "KEYCODE_WAKEUP"},
                   adbEnvironment(), directory, 1600);
#ifdef Q_OS_WIN
    if (shouldPrepareRefresh(on)) {
        QFile script(QStringLiteral(":/clearphone/prepare-refresh.sh"));
        if (script.open(QIODevice::ReadOnly | QIODevice::Text)) {
            runCommand(m_adbPath, {"-s", serial, "shell", "-T", "sh", "-s"},
                       adbEnvironment(), directory, 2000, script.readAll());
            if (revision != m_displayRevision || !m_running || m_paused)
                return false;
        }
    }
    // scrcpy handles Right Ctrl+O (off) and Right Ctrl+Shift+O (on)
    // even with phone keyboard forwarding disabled. Target only this player.
    const HWND video = reinterpret_cast<HWND>(m_videoHandle ? m_videoHandle :
        findScrcpyWindow(m_scrcpyPid, nullptr, true));
    DWORD pid = 0;
    if (revision != m_displayRevision || !video || !GetWindowThreadProcessId(video, &pid)
        || pid != m_scrcpyPid)
        return false;
    const auto key = [video](UINT vk, UINT scan, bool down) {
        PostMessageW(video, down ? WM_KEYDOWN : WM_KEYUP, vk,
                     1 | (scan << 16) | (down ? 0 : 0xc0000000u));
    };
    key(VK_CONTROL, 0x11d, true);
    if (on)
        key(VK_SHIFT, 0x2a, true);
    key('O', 0x18, true);
    key('O', 0x18, false);
    if (on)
        key(VK_SHIFT, 0x2a, false);
    key(VK_CONTROL, 0x11d, false);
    return waitForState(on ? 1 : 0, 1600);
#else
    return false;
#endif
}

void DirectController::handOverToPhone(bool wakePhone)
{
    // runCommand processes events while waiting. Invalidate pending panel
    // observations before a late Recents retry can undo the handover.
    QScopedValueRollback<bool> switching(m_switching, true);
    const auto revision = ++m_displayRevision;
    m_phoneActive = true;
    setRenderFps(-1);
    cancelTyping();
    // Hide only the embedded video. The host keeps its geometry, taskbar
    // entry and explicit visibility (including a previous Alt+W).
    layoutViewer();
    emitStatus();

    m_recentsPanelOn = false;
    m_recentsWakeDeadline = QDeadlineTimer();
    m_displayGuardTicks = 0;
    m_sleepIntentTicks = 0;
    m_forceScreenOff = false;
    updateDockWindow();
    const bool woke = !wakePhone || setPhoneDisplayPower(m_activePlan.value("serial").toString(), true);
    if (revision != m_displayRevision || !m_running)
        return;
    releaseDirectWakeLock();
    setNotice(woke ? QStringLiteral("正在使用手机。点击投屏窗口中的“切回电脑”即可恢复直控。")
                   : QStringLiteral("未能点亮手机屏幕，请按手机电源键唤醒。"));
    emitStatus();
}

void DirectController::takeOverComputer()
{
    if (!m_phoneActive || m_switching || !m_running || m_paused || !m_scrcpy)
        return;
    QScopedValueRollback<bool> switching(m_switching, true);
    const QString serial = m_activePlan.value(QStringLiteral("serial")).toString();
    const auto revision = ++m_displayRevision;
    bool poweredOff = true;
    if (singleScreenSession()) {
        poweredOff = setPhoneDisplayPower(serial, false);
        if (revision != m_displayRevision || !m_running)
            return;
        m_displayGuardArmed = poweredOff;
        m_forceScreenOff = !poweredOff;
        m_displayGuardTicks = 0;
        if (poweredOff)
            acquireDirectWakeLock(serial);
    }
    if (revision != m_displayRevision || !m_running)
        return;
    m_phoneActive = false;
    m_sleepIntentTicks = 0;
    layoutViewer();
    updateDockWindow();
    if (singleScreenSession() && !poweredOff)
        setNotice(QStringLiteral("已显示电脑端画面，但未能自动熄灭手机屏幕。"));
    else
        setNotice(QStringLiteral("正在通过电脑控制手机。"));
    emitStatus();
}

int DirectController::nativeBitRate(int fps, const QString &mode)
{
    // Give native-resolution H.264 more room for text and high-motion detail.
    // Use a smaller budget on Wi-Fi to avoid excessive queuing.
    if (fps == 120)
        return mode == "usb" ? 40000000 : 24000000;
    if (fps == 60)
        return mode == "usb" ? 24000000 : 16000000;
    return 12000000;
}

int DirectController::targetSize(const QString &resolution, const QString &wmSize) const
{
    static const QHash<QString, QSize> limits{
        {QStringLiteral("4k"), QSize(3840, 2160)},
        {QStringLiteral("2k"), QSize(2560, 1440)},
        {QStringLiteral("1080p"), QSize(1920, 1080)},
        {QStringLiteral("720p"), QSize(1280, 720)},
    };
    if (!limits.contains(resolution))
        return 0;
    static const QRegularExpression sizePattern(
        QStringLiteral("^\\s*(?:Physical|Override) size:\\s*(\\d{2,5})\\s*x\\s*(\\d{2,5})\\s*$"),
        QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatch last;
    auto iterator = sizePattern.globalMatch(wmSize);
    while (iterator.hasNext())
        last = iterator.next();
    const QSize limit = limits.value(resolution);
    if (!last.hasMatch())
        return limit.height();
    const int width = last.captured(1).toInt();
    const int height = last.captured(2).toInt();
    if (width <= 0 || height <= 0)
        return limit.height();
    return std::min(limit.width(),
                    int(std::floor(double(limit.height()) * std::max(width, height)
                                   / std::min(width, height))));
}

bool DirectController::selectedEndpoint(const QString &raw, QString *ip, quint16 *port,
                                        QString *error) const
{
    static const QRegularExpression pattern(
        QStringLiteral("^([\\d.]+):([1-9]\\d{3,4})$"));
    if (raw.size() >= 25 || !pattern.match(raw.trimmed()).hasMatch()) {
        if (error)
            *error = QStringLiteral("请输入 Android 无线调试页显示的局域网 IPv4 和端口。");
        return false;
    }
    const QRegularExpressionMatch match = pattern.match(raw.trimmed());
    const QString address = match.captured(1);
    int portNumber = match.captured(2).toInt();
    if (!isPrivateIpv4(address) || portNumber < 1024 || portNumber > 65535
        || portNumber == 5555) {
        if (error)
            *error = QStringLiteral("请输入 Android 无线调试页显示的局域网 IPv4 和端口。");
        return false;
    }
    const quint32 phone = ipv4ToUint(address);
    bool usable = false;
    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        if (!(iface.flags() & QNetworkInterface::IsUp))
            continue;
        for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol)
                continue;
            const quint32 local = entry.ip().toIPv4Address();
            const quint32 mask = entry.netmask().toIPv4Address();
            if (local == phone || mask == 0)
                continue;
            const quint32 host = ~mask;
            const quint32 suffix = phone & host;
            if ((host & (host + 1)) != 0 || suffix == 0 || suffix == host)
                continue;
            if (sameSubnet(local, phone, mask)) {
                usable = true;
                break;
            }
        }
        if (usable)
            break;
    }
    if (!usable) {
        if (error)
            *error = QStringLiteral("电脑和手机必须在同一个局域网网段。");
        return false;
    }
    *ip = address;
    *port = static_cast<quint16>(portNumber);
    return true;
}

bool DirectController::wirelessPair(const QString &endpoint, const QString &code)
{
    if (m_busy || m_running || !m_available) {
        setNotice(QStringLiteral("已有无线调试操作或直控会话正在进行。"));
        return false;
    }
    if (!QRegularExpression(QStringLiteral("^\\d{6}$")).match(code).hasMatch()) {
        setNotice(QStringLiteral("请输入手机显示的 6 位配对码。"));
        return false;
    }
    QString ip;
    quint16 port = 0;
    QString error;
    if (!selectedEndpoint(endpoint, &ip, &port, &error)) {
        setNotice(error);
        return false;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_wirelessAttempts.erase(std::remove_if(m_wirelessAttempts.begin(), m_wirelessAttempts.end(),
                                            [now](qint64 time) { return now - time >= 60000; }),
                             m_wirelessAttempts.end());
    if (m_wirelessAttempts.size() >= 6) {
        setNotice(QStringLiteral("尝试次数过多，请等一分钟再试。"));
        return false;
    }
    m_wirelessAttempts.append(now);
    m_busy = true;
    setNotice(QStringLiteral("正在系统配对…"));
    QString adbError;
    if (!ensureAdb(&adbError)) {
        m_busy = false;
        setNotice(adbError);
        return false;
    }
    const CommandResult result = runCommand(
        m_adbPath, {QStringLiteral("pair"), ip + QLatin1Char(':') + QString::number(port)},
        adbEnvironment(), QDir(m_root).filePath(QStringLiteral("scrcpy")), 14000,
        (code + QLatin1Char('\n')).toLatin1());
    const QString prefix = QStringLiteral("Successfully paired to %1:%2").arg(ip).arg(port);
    const QStringList lines = result.out.split(QRegularExpression(QStringLiteral("\\r?\\n")));
    bool success = false;
    for (QString line : lines) {
        line = line.trimmed();
        if (line.startsWith(QStringLiteral("Enter pairing code:")))
            line = line.mid(QStringLiteral("Enter pairing code:").size()).trimmed();
        if (result.code == 0
            && (line == prefix
                || (line.startsWith(prefix + QStringLiteral(" [guid=")) && line.endsWith(QLatin1Char(']'))))) {
            success = true;
            break;
        }
    }
    m_lastPairIp = success ? ip : QString();
    m_lastPairPort = success ? port : 0;
    m_busy = false;
    if (success) {
        setNotice(QStringLiteral("系统已配对。设备会自动出现；找不到时用主页面端口手动连接。"));
        refreshDevices();
        emit message(m_notice);
        return true;
    }
    setNotice(QStringLiteral("无线配对失败，请重新打开配对码页面并核对临时端口和 6 位码。"));
    return false;
}

bool DirectController::wirelessConnect(const QString &endpoint)
{
    if (m_busy || m_running || !m_available) {
        setNotice(QStringLiteral("已有无线调试操作或直控会话正在进行。"));
        return false;
    }
    QString ip;
    quint16 port = 0;
    QString error;
    if (!selectedEndpoint(endpoint, &ip, &port, &error)) {
        setNotice(error);
        return false;
    }
    if (m_lastPairIp != ip) {
        setNotice(QStringLiteral("请先使用该手机本次显示的配对码进行配对。"));
        return false;
    }
    if (m_lastPairPort == port) {
        setNotice(QStringLiteral("这里要填无线调试主页面的连接端口，不是临时配对端口。"));
        return false;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_wirelessAttempts.erase(std::remove_if(m_wirelessAttempts.begin(), m_wirelessAttempts.end(),
                                            [now](qint64 time) { return now - time >= 60000; }),
                             m_wirelessAttempts.end());
    if (m_wirelessAttempts.size() >= 6) {
        setNotice(QStringLiteral("尝试次数过多，请等一分钟再试。"));
        return false;
    }
    m_wirelessAttempts.append(now);
    m_busy = true;
    setNotice(QStringLiteral("正在连接设备…"));
    QString adbError;
    if (!ensureAdb(&adbError)) {
        m_busy = false;
        setNotice(adbError);
        return false;
    }
    const QString target = ip + QLatin1Char(':') + QString::number(port);
    const CommandResult result = runCommand(
        m_adbPath, {QStringLiteral("connect"), target}, adbEnvironment(),
        QDir(m_root).filePath(QStringLiteral("scrcpy")), 8500);
    const QStringList lines = result.out.split(QRegularExpression(QStringLiteral("\\r?\\n")));
    const bool success = result.code == 0
        && (lines.contains(QStringLiteral("connected to ") + target)
            || lines.contains(QStringLiteral("already connected to ") + target));
    m_busy = false;
    if (success) {
        setNotice(QStringLiteral("无线设备已连接。请选择它并开始直控。"));
        refreshDevices();
        emit message(m_notice);
        return true;
    }
    setNotice(QStringLiteral("无线连接失败，请核对手机主页面的连接端口。"));
    return false;
}

void DirectController::cancelReconnect()
{
    m_reconnect.stop();
    m_reconnectId.clear();
    m_attempts = 0;
}

void DirectController::scheduleReconnect(const QString &id)
{
    static constexpr int delays[] = {1000, 2000, 4000, 8000, 16000};
    if (id.isEmpty() || !m_store || m_attempts >= 5 || (!m_paused && m_autoBlocked))
        return;
    const auto record = m_store->find(id);
    if (record.value("mode") != "wireless" || !record.value("auto").toBool())
        return;
    m_reconnectId = id;
    m_reconnect.start(delays[m_attempts++]);
}

bool DirectController::retryStartup(const QVariantMap &plan)
{
    // The first frame ends an automatic launch. A failed launch must not
    // reset its retry budget or turn a manual connection into an auto one.
    const auto id = plan.value("profileId").toString();
    if (!plan.value("automaticAttempt").toBool() || id.isEmpty() || id != m_reconnectId
        || plan.value("mode") != "wireless" || !plan.value("remember").toBool()
        || !plan.value("auto").toBool() || !m_store || !m_store->find(id).value("auto").toBool())
        return false;
    if (plan.value("resuming").toBool() && m_standbyPlan.value("profileId") == id) {
        beginStandby(m_standbyPlan, "offline");
        return true;
    }
    scheduleReconnect(id);
    if (!m_reconnect.isActive())
        return false;
    setError({});
    setNotice(QStringLiteral("首帧前连接中断，正在等待原手机重新上线。"));
    emitStatus();
    return true;
}

QVariantMap DirectController::matchingDevice(const QString &mode, const QString &id) const
{
    if (id.isEmpty())
        return {};
    // Each property query runs an event loop. A refresh may replace the
    // live list while we are still visiting its IP and mDNS aliases.
    const auto devices = m_devices;
    const auto revision = m_revision;
    QVariantMap match;
    for (const auto &value : devices) {
        const auto row = value.toMap();
        if (row.value("mode") != mode || row.value("state") != "device")
            continue;
        const auto serial = row.value("serial").toString();
        const auto identity = deviceIdentity(serial);
        if (revision != m_revision)
            return {};
        if (profileId(identity, mode) != id)
            continue;
        // An authorized IP and mDNS name may refer to the same handset.
        // Prefer mDNS only after matching the stored identity on both.
        if (!match.isEmpty() && mode != "wireless")
            return {};
        if (match.isEmpty() || serial.contains("_adb-tls-connect"))
            match = row;
    }
    return match;
}

bool DirectController::start(const QVariantMap &options)
{
    if (occupied() || m_lanBusy) {
        setNotice(QStringLiteral("已有控制窗口、正在连接或正在恢复原设备。"));
        return false;
    }
    cancelReconnect();
    m_busy = true;
    const bool started = startInternal(options, false);
    m_busy = false;
    emitStatus();
    return started;
}

QString DirectController::decoderArgument() const
{
    return m_softwareDecoding ? QStringLiteral("--hwdec=disabled") : QStringLiteral("--hwdec=auto");
}

bool DirectController::useNative(const QVariantMap &options) const
{
    const auto core = qEnvironmentVariable("CLEARPHONE_DIRECT_CORE");
    return m_viewer && !options.value("stableRetry").toBool()
        && (core.isEmpty() || core == "native");
}

bool DirectController::setAdaptive(bool enabled)
{
    if (m_busy || (m_running && !m_paused))
        return false;
    m_adaptive = enabled;
    m_standbyPlan.remove("rate");
    return true;
}

bool DirectController::setHevc(bool enabled)
{
    if (m_busy || (m_running && !m_paused))
        return false;
    m_hevc = enabled;
    m_standbyPlan.remove("h264Retry");
    m_standbyPlan.remove("stableRetry");
    return true;
}

int DirectController::fixedRate(const QString &resolution, int fps, const QString &mode) const
{
    return resolution == "native" ? nativeBitRate(fps, mode) : 8000000;
}

void DirectController::probeLatency(int rendered)
{
    if (!m_adaptive || !m_scrcpy || m_busy || !m_frameReady || m_phoneActive
        || !m_dockVisible || m_activePlan.value("profileId").toString().isEmpty())
        return;
    const int cap = m_activePlan.value("fps").toInt();
    if (rendered < qMax(20, cap / 3)) {
        m_rate.idle();
        return;
    }
    // One outstanding byte at most. A missing/failed probe cannot change
    // quality. Only use the exact ADB transport of the current player.
    if (!m_echo) {
        auto *echo = new QProcess(m_scrcpy);
        m_echo = echo;
        m_ping.invalidate();
        echo->setProcessEnvironment(adbEnvironment());
        echo->setStandardErrorFile(QProcess::nullDevice());
        connect(echo, &QProcess::readyReadStandardOutput, this, [this, echo, cap, revision = m_revision] {
            const auto reply = echo->readAllStandardOutput();
            if (revision != m_revision || echo != m_echo || !m_ping.isValid())
                return;
            const auto elapsed = m_ping.elapsed();
            m_ping.invalidate();
            if (reply != "." || !m_adaptive || !m_dockVisible || m_phoneActive
                || m_busy || !m_frameReady || m_stopping || m_switching || m_paused
                || m_fpsDeadline.hasExpired() || elapsed > 3000) {
                m_rate.idle();
                return;
            }
            const int rate = m_rate.sample(int(elapsed), m_renderFps, cap);
            if (rate)
                QTimer::singleShot(0, this, [this, rate, revision] { applyRate(rate, revision); });
        });
        echo->start(m_adbPath, {"-s", m_activePlan.value("serial").toString(), "shell", "-T", "cat"});
    } else if (!m_ping.isValid() && m_echo->state() == QProcess::Running
               && m_echo->write(".", 1) == 1) {
        m_ping.start();
    }
}

void DirectController::stopProbe()
{
    m_ping.invalidate();
    if (m_echo) {
        m_echo->disconnect(this);
        m_echo->closeWriteChannel();
        m_echo->kill();
        m_echo = nullptr;
    }
}

void DirectController::applyRate(int rate, int revision)
{
    if (revision != m_revision || !m_scrcpy || !m_adaptive || !m_frameReady)
        return;
    const int cap = m_activePlan.value("fps").toInt();
    if (!m_dockVisible || m_phoneActive || m_busy || m_switching || m_stopping || checkingAudio()
        || m_renderFps < qMax(20, cap / 3) || m_fpsDeadline.hasExpired()) {
        m_rate.reset(fixedRate(m_activePlan.value("res").toString(), cap,
                               m_activePlan.value("mode").toString()), m_activePlan.value("rate").toInt());
        return;
    }
#ifdef Q_OS_WIN
    // Never tear down an active drag, key pair or pending IME commit.
    LASTINPUTINFO input{sizeof(input)};
    if (m_viewer && ((GetAsyncKeyState(VK_LBUTTON) & 0x8000)
        || (GetAsyncKeyState(VK_RBUTTON) & 0x8000) || (GetAsyncKeyState(VK_MBUTTON) & 0x8000)
        || (GetLastInputInfo(&input) && GetTickCount() - input.dwTime < 500)
        || (m_keyboard && m_keyboard->pending()))) {
        QTimer::singleShot(500, this, [this, rate, revision] { applyRate(rate, revision); });
        return;
    }
#endif
    restartVideo(rate);
}

// scrcpy 5.1 takes bitrate at encoder startup. Revalidate the identity,
// lock, and requested audio route for both rate changes and video retries.
void DirectController::restartVideo(int newRate)
{
    auto plan = m_activePlan;
    const bool resuming = plan.value("resuming").toBool();
    if (newRate) {
        plan.insert("rate", newRate);
        if (m_viewer)
            plan.insert("previousSize", m_viewer->size());
    } else if (plan.value("hevc").toBool()) {
        plan.insert("h264Retry", true);
    } else {
        plan.insert("stableRetry", true);
    }
    plan.insert("expected", plan.value("profileId"));
    m_activePlan.clear();
    const QScopedValueRollback<bool> busy(m_busy, true);
    const int revision = stopProcess(resuming);
    if (revision != m_revision)
        return;
    QTimer::singleShot(0, this, [this, revision, plan, resuming] {
        if (revision != m_revision || m_scrcpy || m_busy)
            return;
        const QScopedValueRollback<bool> busy(m_busy, true);
        if (plan.value("profileId").toString().isEmpty() || !startInternal(plan, resuming)) {
            if (m_scrcpy || (revision != m_revision && m_error.isEmpty()))
                return;
            // The transport can vanish between a native failure and
            // fallback's second device enumeration.
            if (revision == m_revision && retryStartup(plan)) {
                emit viewEnded();
                return;
            }
            // Native startup cleared paused. Keep the original standby
            // identity and options, not the one-shot stable retry flags.
            if (resuming && !m_standbyPlan.isEmpty()) {
                beginStandby(m_standbyPlan, QStringLiteral("fallback"));
            } else {
                m_canRetry = false;
                setNotice(plan.contains("previousSize")
                    ? QStringLiteral("调整码率时连接中断，请确认原设备并重新连接。")
                    : QStringLiteral("视频启动失败，未能在原设备上恢复稳定内核。"));
            }
            emit viewEnded();
        }
    });
}

bool DirectController::startInternal(const QVariantMap &options, bool resuming)
{
    if (m_lanBusy || !m_bridgeRequest.isEmpty())
        return false;
    const int entryRevision = m_revision;
    if (!m_available) {
        setNotice(QStringLiteral("未找到官方 scrcpy 组件，请完整解压 Windows 便携包。"));
        return false;
    }
    const QString audio = options.value(QStringLiteral("audio"), m_audioPreference).toString();
    const int fps = options.value(QStringLiteral("fps"), 60).toInt();
    const QString resolution = options.value(QStringLiteral("res"), QStringLiteral("1080p")).toString();
    const QString mode = options.value(QStringLiteral("mode")).toString();
    const QString requestedSerial = options.value(QStringLiteral("serial")).toString();
    const QString expected = options.value(QStringLiteral("expected")).toString();
    static const QStringList resolutions{
        QStringLiteral("native"), QStringLiteral("4k"), QStringLiteral("2k"),
        QStringLiteral("1080p"), QStringLiteral("720p"),
    };
    if ((audio != QStringLiteral("phone") && audio != QStringLiteral("pc"))
        || (fps != 30 && fps != 60 && fps != 120) || !resolutions.contains(resolution)
        || (mode != QStringLiteral("wireless") && mode != QStringLiteral("usb"))
        || (!requestedSerial.isEmpty() && !safeSerial(requestedSerial))) {
        setError(QStringLiteral("无效的设备、画质、帧率或声音设置。"));
        return false;
    }
    setError({});
    setNotice(QStringLiteral("正在检查设备授权。"));
    emitStatus();
    QString adbError;
    if (!ensureAdb(&adbError)) {
        setError(adbError);
        return false;
    }
    const CommandResult deviceResult = runCommand(
        m_adbPath, {QStringLiteral("devices"), QStringLiteral("-l")}, adbEnvironment(),
        QDir(m_root).filePath(QStringLiteral("scrcpy")), 4500);
    if (deviceResult.code != 0) {
        setError(QStringLiteral("本机 ADB 暂不可用，请重新打开轻投屏。"));
        return false;
    }
    m_devices = parseDeviceRows(deviceResult.out);
    emit devicesChanged();
    QVariantMap selected;
    QList<QVariantMap> candidates;
    for (const QVariant &value : std::as_const(m_devices)) {
        const QVariantMap device = value.toMap();
        if (device.value(QStringLiteral("state")).toString() == QStringLiteral("device")
            && device.value(QStringLiteral("mode")).toString() == mode) {
            candidates.append(device);
        }
    }
    if (!requestedSerial.isEmpty()) {
        for (const QVariantMap &candidate : candidates) {
            if (candidate.value(QStringLiteral("serial")).toString() == requestedSerial)
                selected = candidate;
        }
    } else if (candidates.size() == 1) {
        selected = candidates.first();
    }
    if (selected.isEmpty()) {
        setError(candidates.size() > 1 ? QStringLiteral("请选择一台已授权的设备。")
                                       : QStringLiteral("没有这台已获授权的 Android 设备。"));
        return false;
    }
    const QString serial = selected.value(QStringLiteral("serial")).toString();
    const CommandResult sdkResult = runCommand(
        m_adbPath, {QStringLiteral("-s"), serial, QStringLiteral("shell"),
                    QStringLiteral("getprop"), QStringLiteral("ro.build.version.sdk")},
        adbEnvironment(), QDir(m_root).filePath(QStringLiteral("scrcpy")), 2400);
    bool sdkOk = false;
    const int sdk = sdkResult.out.trimmed().toInt(&sdkOk);
    if (!sdkOk || sdk < 31) {
        setError(QStringLiteral("直接控制要求 Android 12 或更新；仍可使用局域网投屏。"));
        return false;
    }
    if (!phoneUnlocked(serial)) {
        cancelReconnect();
        setError(QStringLiteral("请先在手机上解锁并点亮屏幕。"));
        return false;
    }
    const QVariantMap identity = deviceIdentity(serial);
    const QString profile = profileId(identity, mode);
    if (!expected.isEmpty() && profile != expected) {
        setError(QStringLiteral("设备身份已变化。"));
        return false;
    }
    if (options.value(QStringLiteral("remember")).toBool() && profile.isEmpty()) {
        setError(QStringLiteral("无法获取稳定设备标识，请关闭记住设备后手动连接。"));
        return false;
    }
    if (resuming && (!m_standbyPlan.contains(QStringLiteral("profileId"))
                     || m_standbyPlan.value(QStringLiteral("profileId")).toString() != profile)) {
        setError(QStringLiteral("原设备身份已变化，未恢复。"));
        return false;
    }
    // A companion never grants ADB access. This runs only after ADB identity,
    // transport, and screen lock checks. Recheck the same identity after approval.
    if (entryRevision != m_revision || m_lanBusy)
        return false;
    const bool continuing = !options.value("bridgeId").toString().isEmpty();
    if (continuing && options.value("bridgeId") != m_bridgeId)
        return false;
    cancelBridgePoll();
    const auto link = continuing ? m_bridgeId : QUuid::createUuid().toString(QUuid::Id128);
    const auto action = continuing ? options.value("bridgeAction", "poll").toString() : QString("begin");
    QString selectedUri;
    const auto reply = bridgeCall(serial, link, action, continuing ? nullptr : &selectedUri);
    if (entryRevision != m_revision || m_lanBusy)
        return false;
    const bool legacy = !continuing && reply == "absent";
    const bool waiting = !continuing && reply == "ask";
    if (reply != "live" && !waiting && !legacy) {
        cancelReconnect();
        m_autoBlocked = true;
        if (continuing)
            stop();
        setError(reply.isEmpty()
            ? QStringLiteral("未能确认手机直控授权。请检查调试连接并在手机上打开轻投屏后重试。")
            : QStringLiteral("手机忙、已取消或直控请求失效。"));
        return false;
    }
    if (!continuing)
        clearBridge();
    if (!legacy) {
        if (!continuing)
            m_bridgeUri = selectedUri;
        m_bridgeId = link;
        m_bridgePlan = {{"serial", serial}, {"mode", mode}, {"expected", profile},
                        {"audio", audio}, {"res", resolution}, {"fps", fps}, {"bridgeId", link},
                        {"remember", options.value("remember")}, {"auto", options.value("auto")}};
        m_bridgeTimer.start(650);
        m_bridgeWatchdog.start();
        if (waiting) {
            cancelReconnect();
            m_bridgeRequest = "waiting";
            m_bridgeExpiry = QDeadlineTimer(30000);
            setNotice(QStringLiteral("请在手机轻投屏确认 ADB 直控。"));
            emitStatus();
            return true;
        }
    }
    int maxSize = 0;
    if (resolution != QStringLiteral("native")) {
        const CommandResult wm = runCommand(
            m_adbPath, {QStringLiteral("-s"), serial, QStringLiteral("shell"),
                        QStringLiteral("wm"), QStringLiteral("size")},
            adbEnvironment(), QDir(m_root).filePath(QStringLiteral("scrcpy")), 2000);
        maxSize = targetSize(resolution, wm.code == 0 ? wm.out : QString());
    }

    QByteArray random(5, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(random.data()), 1);
    random[4] = static_cast<char>(QRandomGenerator::system()->generate() & 0xffU);
    m_generation = random.toHex();
    m_scrcpyTitle = QStringLiteral("轻投屏 · 直接控制 [%1]")
                        .arg(QString::fromLatin1(m_generation));
    QStringList arguments{
        QStringLiteral("-s"), serial,
        QStringLiteral("--mouse=sdk"),
        m_viewer ? QStringLiteral("--keyboard=disabled") : QStringLiteral("--keyboard=sdk"),
    };
    arguments << DirectAudio::arguments("phone");
    arguments << QStringLiteral("--no-mouse-hover")
              << QStringLiteral("--no-clipboard-autosync")
              << QStringLiteral("--no-power-on")
              << QStringLiteral("--no-downsize-on-error")
              << QStringLiteral("--window-title=") + m_scrcpyTitle
              << QStringLiteral("--shortcut-mod=rctrl")
              << QStringLiteral("--render-fit=letterbox")
              << decoderArgument()
              << QStringLiteral("--max-fps=") + QString::number(fps)
              << QStringLiteral("--print-fps")
              << QStringLiteral("--verbosity=info");
    if (!m_dualScreen) {
        // Use scrcpy's panel override, leaving the Android logical display
        // active so its windows remain touchable.
        arguments << QStringLiteral("--stay-awake");
    }
    const int fixed = fixedRate(resolution, fps, mode);
    const int rate = m_adaptive ? qBound(fixed / 2, options.value("rate", fixed).toInt(), fixed) : fixed;
    arguments << "--video-bit-rate=" + QString::number(rate);
    if (maxSize > 0)
        arguments << QStringLiteral("--max-size=") + QString::number(maxSize);

    // This ADB call runs a nested event loop. Complete it before scrcpy can
    // deliver an early audio failure or a frame for an uninitialized plan.
    const auto cancelled = [&] {
        return entryRevision != m_revision
            || (options.value("automaticAttempt").toBool() && m_reconnectId != profile);
    };
    if (cancelled())
        return false;
    if (!m_dualScreen)
        acquireDirectWakeLock(serial);
    if (cancelled()) {
        releaseDirectWakeLock();
        return false;
    }
    QProcess *process = new QProcess(this);
    m_scrcpy = process;
    m_scrcpyPid = 0;
    m_frameReady = false;
    m_videoSize = {};
    m_transportLost = false;
    m_panelProbe = PanelProbe::Compare;
    m_phoneActive = false;
    m_displayGuardArmed = false;
    m_displayGuardTicks = 0;
    m_sleepIntentTicks = 0;
    m_forceScreenOff = !m_dualScreen;
    m_recentsPanelOn = false;
    m_recentsWakeDeadline = QDeadlineTimer();
    m_stdoutBuffer.clear();
    m_stderrBuffer.clear();
    const auto nativePath = QDir(QCoreApplication::applicationDirPath()).filePath("ClearPhoneNative.exe");
    const bool requested = useNative(options);
    bool native = requested && QFileInfo::exists(nativePath);
    const bool preferHevc = m_hevc && !options.value("h264Retry").toBool();
    arguments << (preferHevc ? "--video-codec=h265" : "--video-codec=h264");
    process->setProgram(native ? nativePath : m_scrcpyPath);
    process->setArguments(arguments);
    process->setWorkingDirectory(QDir(m_root).filePath(QStringLiteral("scrcpy")));
    auto environment = adbEnvironment();
    environment.insert("SDL_MOUSE_FOCUS_CLICKTHROUGH", "1");
    process->setProcessEnvironment(environment);
    process->setProcessChannelMode(QProcess::SeparateChannels);
    const int generation = ++m_revision;
    connect(process, &QProcess::readyReadStandardOutput, this, [this, process] {
        if (process != m_scrcpy)
            return;
        m_stdoutBuffer.append(process->readAllStandardOutput());
        m_stdoutBuffer = m_stdoutBuffer.right(8192);
        int newline = -1;
        while ((newline = m_stdoutBuffer.indexOf('\n')) >= 0) {
            const QByteArray line = m_stdoutBuffer.left(newline);
            m_stdoutBuffer.remove(0, newline + 1);
            parseScrcpyLine(line);
            if (process != m_scrcpy)
                return;
        }
    });
    connect(process, &QProcess::readyReadStandardError, this, [this, process] {
        if (process != m_scrcpy)
            return;
        m_stderrBuffer.append(process->readAllStandardError());
        m_stderrBuffer = m_stderrBuffer.right(8192);
        int newline = -1;
        while ((newline = m_stderrBuffer.indexOf('\n')) >= 0) {
            const QByteArray line = m_stderrBuffer.left(newline);
            m_stderrBuffer.remove(0, newline + 1);
            parseScrcpyLine(line);
            if (process != m_scrcpy)
                return;
        }
    });
    connect(process, &QProcess::finished, this,
            [this, process](int exitCode, QProcess::ExitStatus status) {
        if (process != m_scrcpy)
            return;
        if (!m_frameReady && m_activePlan.value("automaticAttempt").toBool()
            && m_activePlan.value("mode") == "wireless" && m_transportLost && exitCode != 4) {
            processFinished(exitCode);
            process->deleteLater();
            return;
        }
        if (m_activePlan.value("native").toBool()) {
            if (exitCode == 4) {
                failAudio();
                return;
            }
            if (status == QProcess::CrashExit || exitCode == 3 || (!m_frameReady && exitCode != 0)) {
                restartVideo();
                return;
            }
        }
        if (m_activePlan.value("hevc").toBool() && exitCode != 0 && !m_transportLost
            && (exitCode != 2 || !m_frameReady)) {
            restartVideo();
            return;
        }
        processFinished(exitCode);
        process->deleteLater();
    });
    process->start();
    if (native && !process->waitForStarted(2000) && process->state() == QProcess::NotRunning) {
        native = false;
        process->setProgram(m_scrcpyPath);
        process->start();
    }
    if (!process->waitForStarted(2000)) {
        m_scrcpy = nullptr;
        process->deleteLater();
        releaseDirectWakeLock();
        setError(audio == "pc" ? QStringLiteral("scrcpy 未能启动，无法将声音转发到电脑。")
                               : QStringLiteral("scrcpy 未能启动。"));
        return false;
    }
    ++m_displayRevision;
    m_scrcpyPid = process->processId();
    if (m_viewer) {
        m_keyboard = new DirectKeyboard(this);
        connect(m_keyboard, &DirectKeyboard::statusChanged, this, &DirectController::statusChanged);
        connect(m_keyboard, &DirectKeyboard::failed, this, [this] {
            setNotice(QStringLiteral("键盘连接失败，请重新开始直控。"));
        });
        m_keyboard->start(m_adbPath, adbEnvironment(), m_adbPort, serial, m_serverPath);
    }
    m_rate.reset(fixed, rate);
    m_activePlan = {
        {"rate", rate},
        {"automaticAttempt", options.value("automaticAttempt").toBool()},
        {"hevc", preferHevc},
        {"h264Retry", options.value("h264Retry").toBool()},
        {QStringLiteral("native"), native},
        {QStringLiteral("stableRetry"), options.value("stableRetry").toBool() || (requested && !native)},
        {QStringLiteral("serial"), serial},
        {QStringLiteral("profileId"), profile},
        {QStringLiteral("name"), selected.value(QStringLiteral("model")).toString().isEmpty()
                                     ? QStringLiteral("Android")
                                     : selected.value(QStringLiteral("model")).toString()},
        {QStringLiteral("mode"), mode},
        {QStringLiteral("res"), resolution},
        {QStringLiteral("fps"), fps},
        {QStringLiteral("audio"), audio},
        {QStringLiteral("remember"), options.value(QStringLiteral("remember")).toBool()},
        {QStringLiteral("auto"), options.value(QStringLiteral("auto")).toBool()},
        {QStringLiteral("title"), m_scrcpyTitle},
        {QStringLiteral("resuming"), resuming},
        {QStringLiteral("dualScreen"), m_dualScreen},
    };
    if (!m_bridgeId.isEmpty())
        m_activePlan.insert("bridgeId", m_bridgeId);
    if (options.contains("previousSize"))
        m_activePlan.insert("previousSize", options.value("previousSize"));
    m_running = true;
    m_paused = false;
    m_canRetry = false;
    m_quarterTurnTitle.clear();
    m_windowTimer.start();
    m_watchTimer.start(450);
    setNotice(audio == "pc" ? QStringLiteral("正在加载画面并检查电脑音频输出…")
                            : QStringLiteral("正在加载直控画面…"));
    emitStatus();
    QTimer::singleShot(12000, this, [this, generation] {
        if (generation == m_revision && m_scrcpy && !m_paused
            && (!m_frameReady || (m_viewer && !m_videoHandle))) {
            if (!m_frameReady && m_activePlan.value("audio").toString() == "pc" && !m_videoSize.isEmpty()) {
                failAudio();
                return;
            }
            if (m_activePlan.value("native").toBool() || m_activePlan.value("hevc").toBool()) {
                restartVideo();
                return;
            }
            setError(QStringLiteral("scrcpy 启动超时，没有收到可用画面。"));
            if (m_activePlan.value("resuming").toBool() && m_activePlan.value("stableRetry").toBool()
                && !m_standbyPlan.isEmpty()) {
                m_activePlan.clear();
                const int revision = stopProcess(true);
                if (revision != m_revision)
                    return;
                if (!m_standbyPlan.isEmpty())
                    beginStandby(m_standbyPlan, QStringLiteral("fallback"));
                emit viewEnded();
                return;
            }
            const int revision = stopProcess(false);
            if (revision != m_revision)
                return;
            setNotice(QStringLiteral("未收到画面，直控已停止。"));
            emitStatus();
        }
    });
    return true;
}

void DirectController::setRenderFps(int fps)
{
    // No sample (-1) is distinct from a valid second with no new frames.
    if (fps >= 0)
        m_fpsDeadline.setRemainingTime(2500);
    if (m_renderFps == fps)
        return;
    m_renderFps = fps;
    emit renderFpsChanged();
}

void DirectController::parseScrcpyLine(const QByteArray &rawLine)
{
    const QString line = QString::fromUtf8(rawLine).trimmed();
    if (line.isEmpty())
        return;
    static const QRegularExpression fpsPattern(
        QStringLiteral("^INFO:\\s+(\\d{1,4}) fps(?: \\(\\+\\d+ frames skipped\\))?$"));
    const auto sample = fpsPattern.match(line);
    if (sample.hasMatch()) {
        if (m_running && m_frameReady && m_dockVisible && !m_phoneActive && !m_paused && !m_stopping) {
            setRenderFps(sample.captured(1).toInt());
            probeLatency(m_renderFps);
        }
        return;
    }
    static const QRegularExpression lost(
        QStringLiteral("unauthorized|offline|device not found|no devices|device disconnected|connection (?:reset|closed)"),
        QRegularExpression::CaseInsensitiveOption);
    if (lost.match(line).hasMatch())
        m_transportLost = true;
    if (m_activePlan.value("audio").toString() == "pc" && !m_transportLost && DirectAudio::isFailure(line)) {
        failAudio();
        return;
    }
    const QString why = explainScrcpyError(line);
    if (!why.isEmpty())
        setError(why);
    static const QRegularExpression rotationPattern(
        QStringLiteral("Display orientation set to (?:flip)?(0|90|180|270)\\b"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch rotation = rotationPattern.match(line);
    if (rotation.hasMatch())
        m_quarterTurnTitle = rotation.captured(1);
    static const QRegularExpression dimensionPattern(
        QStringLiteral("\\bTexture(?:\\s+\\([A-Za-z0-9 -]{1,32}\\))?:\\s*(\\d{2,5})\\s*x\\s*(\\d{2,5})\\b"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch dimension = dimensionPattern.match(line);
    if (!dimension.hasMatch())
        return;
    const int width = dimension.captured(1).toInt();
    const int height = dimension.captured(2).toInt();
    if (width < 1 || height < 1 || width > 32768 || height > 32768)
        return;
    m_videoSize = QSize(width, height);
    if (m_videoHandle && m_viewer)
        m_aspect.setFrame(m_viewer, m_videoSize, m_dockHeight);
    layoutViewer();
    checkPlayback();
}

void DirectController::checkPlayback()
{
    if (m_videoSize.isEmpty() || !m_running || m_paused || m_stopping)
        return;
    // Wait for video before launching a second scrcpy server, so the
    // initial server push and startup have completed.
    if (!m_audioProcess && m_scrcpy && m_activePlan.value("audio") == "pc") {
        startAudio();
        return;
    }
    if (checkingAudio()) {
        if (!DirectAudio::hasPlayback(m_audioProcess->processId()))
            return;
        m_audioReady = true;
        if (m_frameReady) {
            commitAudio("pc");
            return;
        }
    }
    if (!m_frameReady) {
        if (m_activePlan.value("audio") == "pc" && !m_audioReady)
            return;
        m_frameReady = true;
        m_activePlan.remove("automaticAttempt");
        const QString profile = m_activePlan.value(QStringLiteral("profileId")).toString();
        if (!m_activePlan.value(QStringLiteral("resuming")).toBool() && !profile.isEmpty()
            && m_store) {
            if (m_activePlan.value(QStringLiteral("remember")).toBool()) {
                const QVariantMap existing = m_store->find(profile);
                m_store->remember({
                    {QStringLiteral("id"), profile},
                    {QStringLiteral("mode"), m_activePlan.value(QStringLiteral("mode"))},
                    {QStringLiteral("res"), m_activePlan.value(QStringLiteral("res"))},
                    {QStringLiteral("fps"), m_activePlan.value(QStringLiteral("fps"))},
                    {QStringLiteral("audio"), m_activePlan.value(QStringLiteral("audio"))},
                    {QStringLiteral("name"), m_activePlan.value(QStringLiteral("name"))},
                    {QStringLiteral("auto"), m_activePlan.value(QStringLiteral("auto"))},
                    {QStringLiteral("bounds"), existing.value(QStringLiteral("bounds"))},
                });
            } else if (!m_store->find(profile).isEmpty()) {
                m_store->forget(profile);
            }
            emit profilesChanged();
        }
        m_autoBlocked = true;
        m_reconnect.stop();
        const auto revision = m_revision;
        QTimer::singleShot(60000, this, [this, revision] {
            if (revision == m_revision && m_frameReady)
                cancelReconnect();
        });
        if (m_activePlan.value("h264Retry").toBool())
            setNotice(QStringLiteral("HEVC 不可用，已使用 H.264。"));
        else if (m_activePlan.value("native").toBool())
            setNotice(QStringLiteral("已连接原生内核。"));
        else if (m_activePlan.value("stableRetry").toBool())
            setNotice(QStringLiteral("原生内核不可用，已回退到稳定内核。"));
        else
            setNotice(QStringLiteral("scrcpy 已打开。点按、拖动、长按由手机直接识别。"));
        emit firstFrame();
    }
    updateDockWindow();
    emitStatus();
}

void DirectController::failAudio()
{
    if (m_frameReady && m_activePlan.value("audio") == "phone") {
        stopAudio();
        emitStatus();
        emit audioFailed(QStringLiteral("无法切换到电脑，请检查电脑音频输出。声音仍由手机播放。"));
        return;
    }
    m_autoBlocked = true;
    m_activePlan.clear();
    stopProcess(false);
    setError(QStringLiteral("电脑声音转发失败。设备可能不支持转发，请检查电脑输出设备或改选“手机”重试。"));
    setNotice(QStringLiteral("直控已停止。"));
    emit audioFailed(m_error);
    emit viewEnded();
}

void DirectController::processFinished(int exitCode)
{
    if (m_stopping)
        return;
    stopProbe();
    const auto revision = m_revision;
    QScopedValueRollback<bool> busy(m_busy, true);
    const bool wasHandedOver = m_phoneActive;
    const bool hadFrame = m_frameReady;
    const bool transportLost = m_transportLost || exitCode == 2;
    const QVariantMap plan = m_activePlan;
    m_scrcpy = nullptr;
    stopAudio();
    if (!hadFrame && !transportLost && plan.value("audio").toString() == "pc"
        && m_error.isEmpty() && !m_videoSize.isEmpty()) {
        failAudio();
        return;
    }
    m_scrcpyPid = 0;
    m_running = false;
    m_frameReady = false;
    m_dockVisible = false;
    m_videoSize = {};
    m_phoneActive = false;
    m_displayGuardArmed = false;
    m_displayGuardTicks = 0;
    m_sleepIntentTicks = 0;
    m_forceScreenOff = false;
    releaseDirectWakeLock();
    m_windowTimer.stop();
    releaseViewer();
    m_watchTimer.stop();
    emit dockChanged();
    emit viewEnded();
    m_activePlan.clear();
    if (revision != m_revision)
        return;
    if (!hadFrame && plan.value("automaticAttempt").toBool() && plan.value("mode") == "wireless") {
        bool offline = transportLost;
        if (!offline && exitCode != 0) {
            // Some scrcpy startup exits carry no disconnect diagnostic.
            // Do not repeatedly retry a codec error on an online device.
            const auto devices = runCommand(m_adbPath, {"devices", "-l"}, adbEnvironment(),
                                            QDir(m_root).filePath("scrcpy"), 4500);
            if (revision != m_revision)
                return;
            const auto rows = parseDeviceRows(devices.out);
            offline = devices.code != 0 || std::none_of(rows.cbegin(), rows.cend(), [&](const QVariant &value) {
                const auto row = value.toMap();
                return row.value("serial") == plan.value("serial") && row.value("state") == "device";
            });
        }
        if (offline && retryStartup(plan))
            return;
    }
    if (!hadFrame && exitCode != 0 && plan.value("resuming").toBool()
        && plan.value("stableRetry").toBool() && !m_standbyPlan.isEmpty()) {
        beginStandby(m_standbyPlan, QStringLiteral("fallback"));
        return;
    }
    if (hadFrame && (exitCode == 2 || exitCode == 1 && transportLost)) {
        QVariantMap carried = plan;
        carried.remove(QStringLiteral("resuming"));
        beginStandby(carried, wasHandedOver ? QStringLiteral("locked") : QStringLiteral("offline"));
        return;
    }
    if (!hadFrame && !transportLost && plan.value("audio").toString() == "pc" && m_error.isEmpty())
        setError(QStringLiteral("直控启动失败，未能确认电脑声音转发。请检查调试连接和电脑输出设备，或改选“手机”重试。"));
    if (exitCode != 0 && m_error.isEmpty())
        setError(QStringLiteral("scrcpy 没能建立画面或设备已断开。请检查调试授权后重试。"));
    setNotice(QStringLiteral("直控窗口已关闭。"));
    emitStatus();
}

void DirectController::beginStandby(const QVariantMap &plan, const QString &reason)
{
    m_standbyPlan = plan;
    m_paused = true;
    if (reason == "offline" && plan.value("remember").toBool() && plan.value("auto").toBool())
        scheduleReconnect(plan.value("profileId").toString());
    else
        cancelReconnect();
    m_running = true;
    m_frameReady = false;
    m_canRetry = true;
    const QString failure = m_error;
    setError({});
    if (reason == QStringLiteral("fallback")) {
        setNotice((failure.isEmpty() ? QStringLiteral("稳定内核未能连接。") : failure)
                  + QStringLiteral("已保留原会话，请点击“恢复直控”重试。"));
    } else {
        if (m_reconnect.isActive())
            setNotice(QStringLiteral("正在等待原手机重新上线，也可手动恢复连接。"));
        else
            setNotice(reason == QStringLiteral("locked")
                      ? QStringLiteral("手机锁屏，画面与触控暂停。解锁后点击“恢复连接”。")
                      : QStringLiteral("手机暂不可达，已保留当前会话。设备恢复后点击“恢复连接”。"));
    }
    emitStatus();
}

void DirectController::suspendFor(const QString &reason)
{
    if (!m_running || m_paused || !m_scrcpy)
        return;
    QVariantMap plan = m_activePlan;
    plan.remove(QStringLiteral("resuming"));
    const int revision = stopProcess(true);
    if (revision != m_revision)
        return;
    m_phoneActive = false;
    m_displayGuardArmed = false;
    m_displayGuardTicks = 0;
    m_sleepIntentTicks = 0;
    beginStandby(plan, reason);
}

bool DirectController::retryWaiting()
{
    if (m_standbyPlan.isEmpty() || m_scrcpy || m_busy)
        return false;
    const int revision = m_revision;
    const auto reconnectId = m_reconnectId;
    m_canRetry = false;
    setNotice(QStringLiteral("正在查找原设备…"));
    emitStatus();
    m_busy = true;
    QString adbError;
    if (!ensureAdb(&adbError)) {
        m_busy = false;
        if (revision != m_revision)
            return false;
        m_canRetry = true;
        setNotice(QStringLiteral("ADB 暂不可用，设备恢复后点击“恢复连接”。"));
        emitStatus();
        return false;
    }
    const CommandResult result = runCommand(
        m_adbPath, {QStringLiteral("devices"), QStringLiteral("-l")}, adbEnvironment(),
        QDir(m_root).filePath(QStringLiteral("scrcpy")), 4500);
    if (revision != m_revision) {
        m_busy = false;
        return false;
    }
    if (result.code != 0) {
        m_busy = false;
        m_canRetry = true;
        setNotice(QStringLiteral("ADB 连接失败，设备恢复后点击“恢复连接”。"));
        emitStatus();
        return false;
    }
    m_devices = parseDeviceRows(result.out);
    emit devicesChanged();
    const QString mode = m_standbyPlan.value(QStringLiteral("mode")).toString();
    const QString wantedProfile = m_standbyPlan.value(QStringLiteral("profileId")).toString();
    const auto match = matchingDevice(mode, wantedProfile);
    if (revision != m_revision) {
        m_busy = false;
        return false;
    }
    if (match.isEmpty()) {
        m_busy = false;
        m_canRetry = true;
        setNotice(QStringLiteral("没有找到原设备。设备恢复后点击“恢复连接”。"));
        emitStatus();
        return false;
    }
    const QString serial = match.value("serial").toString();
    if (!phoneUnlocked(serial)) {
        m_busy = false;
        if (revision != m_revision)
            return false;
        cancelReconnect();
        m_canRetry = true;
        setNotice(QStringLiteral("手机锁屏或熄屏，请点亮解锁后点击“恢复连接”。"));
        emitStatus();
        return false;
    }
    if (revision != m_revision || reconnectId != m_reconnectId) {
        m_busy = false;
        return false;
    }
    QVariantMap options = m_standbyPlan;
    options.insert(QStringLiteral("serial"), serial);
    options.insert(QStringLiteral("resuming"), true);
    options.insert("expected", wantedProfile);
    options.insert("automaticAttempt", !reconnectId.isEmpty());
    const bool resumed = startInternal(options, true);
    m_busy = false;
    if (revision != m_revision && !resumed && !m_paused)
        return false;
    if (!resumed) {
        m_canRetry = true;
        setNotice(QStringLiteral("原设备已解锁，但启动未成功，请点击“恢复连接”重试。"));
        emitStatus();
    }
    return resumed;
}

int DirectController::stopProcess(bool keepWaiting)
{
    // A nested stop during wake-lock release invalidates this teardown.
    // Callers that plan follow-up work must use the original generation.
    const int revision = ++m_revision;
    ++m_displayRevision;
    m_stopping = true;
    cancelBridgePoll();
    stopAudio();
    stopProbe();
    // Releasing the wake lock pumps events. Ignore remaining player output
    // and exit notifications from this session before entering that loop.
    QProcess *process = m_scrcpy;
    m_scrcpy = nullptr;
    m_watchTimer.stop();
    if (m_displayProbe) {
        QProcess *probe = m_displayProbe;
        m_displayProbe = nullptr;
        probe->disconnect(this);
        connect(probe, &QProcess::finished, probe, &QObject::deleteLater);
        if (probe->state() == QProcess::NotRunning)
            probe->deleteLater();
        else
            probe->kill();
    }
    m_windowTimer.stop();
    releaseViewer();
    m_scrcpyPid = 0;
    m_frameReady = false;
    m_dockVisible = false;
    m_videoSize = {};
    m_phoneActive = false;
    m_displayGuardArmed = false;
    m_displayGuardTicks = 0;
    m_sleepIntentTicks = 0;
    m_forceScreenOff = false;
    if (!keepWaiting) {
        m_running = false;
        m_paused = false;
        m_canRetry = false;
        m_standbyPlan.clear();
    }
    if (process) {
        process->disconnect(this);
        connect(process, &QProcess::finished, process, &QObject::deleteLater);
        if (process->state() == QProcess::NotRunning) {
            process->deleteLater();
        } else {
            process->terminate();
            QTimer::singleShot(450, process, [process] {
                if (process->state() != QProcess::NotRunning)
                    process->kill();
            });
        }
    }
    // Never delay player shutdown behind a blocking ADB wake-lock release.
    releaseDirectWakeLock();
    m_stopping = false;
    emit dockChanged();
    emitStatus();
    return revision;
}

QString DirectController::bridgeCall(const QString &serial, const QString &id, const QString &action,
                                     QString *selectedUri)
{
    const auto revision = m_revision;
    const auto environment = adbEnvironment();
    const auto directory = QDir(m_root).filePath("scrcpy");
    const QString release = "net.clearphone.mirror";
    const QString preview = "net.clearphone.mirror.preview";
    auto call = [&](const QString &uri) -> QString {
        const auto result = runCommand(m_adbPath, {"-s", serial, "shell", "content", "call",
            "--uri", uri, "--method", action, "--arg", id}, environment, directory, 2000);
        if (revision != m_revision || result.code != 0 || result.timedOut)
            return {};
        const auto reply = bridgeReply(result.out);
        if (!reply.isEmpty())
            return result.err.trimmed().isEmpty() ? reply : QString();

        // Android's content command can exit 0 after an exception. Only a new
        // session may try another provider, and only after independent evidence
        // that this app is absent or predates DirectBridge (preview code 18).
        if (!selectedUri || action != "begin")
            return {};
        const QString authority = uri.mid(QStringLiteral("content://").size());
        const QString missing = "java.lang.IllegalStateException: Could not find provider: " + authority;
        const auto lines = (result.out + "\n" + result.err).split('\n');
        if (std::none_of(lines.cbegin(), lines.cend(), [&](const auto &line) {
                return line.trimmed() == missing;
            }))
            return {};
        const auto package = authority.chopped(QStringLiteral(".direct").size());
        const auto info = runCommand(m_adbPath, {"-s", serial, "shell", "dumpsys", "package", package},
                                     environment, directory, 2000);
        if (revision != m_revision || info.code != 0 || info.timedOut || !info.err.trimmed().isEmpty())
            return {};
        if (info.out.trimmed() == "Unable to find package: " + package)
            return "absent";
        static const QRegularExpression version(R"(\bversionCode=(\d+)\b)");
        const int code = version.match(info.out).captured(1).toInt();
        if (package == preview && info.out.contains("Package [" + preview + "]")
            && code > 0 && code < 18 && !info.out.contains(authority))
            return "absent";
        return {};
    };
    if (!selectedUri)
        return call(m_bridgeUri);
    *selectedUri = "content://" + release + ".direct";
    auto reply = call(*selectedUri);
    if (reply == "absent") {
        *selectedUri = "content://" + preview + ".direct";
        reply = call(*selectedUri);
    }
    return reply;
}

void DirectController::cancelBridgePoll()
{
    auto *probe = m_bridgePoll;
    if (!probe)
        return;
    m_bridgePoll = nullptr;
    probe->disconnect(this);
    if (probe->state() == QProcess::NotRunning) {
        probe->deleteLater();
    } else {
        connect(probe, &QProcess::finished, probe, &QObject::deleteLater);
        probe->kill();
    }
}

void DirectController::checkBridgeApprovalExpiry()
{
    if (m_bridgeRequest.isEmpty() || m_bridgeRequest == "waiting")
        return;
    if (!m_bridgeExpiry.hasExpired()) {
        // The single-shot timer may fire a fraction of a millisecond early.
        // Keep the absolute deadline and the next prompt's full interval.
        const auto deadline = m_bridgeExpiry;
        const auto ticket = m_bridgeRequest;
        const int delay = std::max(1, int(deadline.remainingTime()));
        QTimer::singleShot(delay, Qt::PreciseTimer, this, [this, ticket, deadline] {
            if (ticket == m_bridgeRequest && deadline == m_bridgeExpiry)
                checkBridgeApprovalExpiry();
        });
        return;
    }
    cancelBridgePoll();
    clearBridgeRequest();
    emitStatus();
}

void DirectController::clearBridgeRequest()
{
    m_bridgeApproval.stop();
    m_bridgeRequest.clear();
}

void DirectController::clearBridge()
{
    cancelBridgePoll();
    m_bridgeWatchdog.stop();
    m_bridgeTimer.stop();
    m_bridgeId.clear();
    clearBridgeRequest();
    m_bridgeUri.clear();
    m_bridgePlan.clear();
}

void DirectController::answerDirect(QString request, bool allow)
{
    if (request.isEmpty() || request != m_bridgeRequest || m_busy)
        return;
    cancelBridgePoll();
    const auto plan = m_bridgePlan;
    clearBridgeRequest();
    const bool expired = m_bridgeExpiry.hasExpired();
    // A release can run ahead of the queued approval timer. Expiry of a
    // phone request only dismisses it, just as the timer would do.
    if (expired && request != "waiting") {
        emitStatus();
        return;
    }
    if (!allow || m_lanBusy || expired) {
        if (request == "waiting") {
            stop();
        } else {
            emitStatus();
            bridgeCall(plan.value("serial").toString(), m_bridgeId, "deny" + request);
        }
        return;
    }
    auto options = plan;
    options.insert("bridgeAction", request == "waiting" ? "commit" : "allow" + request);
    if (!start(options))
        emitStatus();
}

void DirectController::pollBridge()
{
    if (m_busy || m_polling || m_bridgePoll || m_stopping || m_bridgeId.isEmpty() || !m_adbServer)
        return;
    const auto revision = m_revision;
    const auto id = m_bridgeId;
    const auto serial = m_bridgePlan.value("serial").toString();
    const bool watching = m_running || m_paused || m_bridgeRequest == "waiting" || m_reconnect.isActive();
    if (!watching)
        m_bridgeWatchdog.stop();
    const int interval = watching ? 650 : 1800;
    if (interval != m_bridgeTimer.interval())
        m_bridgeTimer.setInterval(interval);

    // Android's content command may print a valid line and then spend over a
    // second exiting. Poll without nesting a GUI event loop. Do not renew on
    // stdout alone: an error or an unsuccessful exit can follow that line.
    auto *probe = new QProcess(this);
    m_bridgePoll = probe;
    constexpr int pollTimeout = 3000;
    const QDeadlineTimer deadline(pollTimeout, Qt::PreciseTimer);
    probe->setProcessEnvironment(adbEnvironment());
    probe->setWorkingDirectory(QDir(m_root).filePath("scrcpy"));
    probe->setStandardInputFile(QProcess::nullDevice());
    connect(probe, &QProcess::errorOccurred, this, [this, probe](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && m_bridgePoll == probe)
            cancelBridgePoll();
    });
    connect(probe, &QProcess::finished, this,
            [this, probe, revision, id, watching, deadline](int code, QProcess::ExitStatus status) {
        if (m_bridgePoll != probe)
            return;
        m_bridgePoll = nullptr;
        probe->deleteLater();
        if (revision != m_revision || id != m_bridgeId || m_busy || m_stopping
            || status != QProcess::NormalExit || code != 0 || deadline.hasExpired()
            || (watching && m_bridgeWatchdog.remainingTime() == 0))
            return;
        if (!probe->readAllStandardError().trimmed().isEmpty())
            return;
        const auto reply = bridgeReply(QString::fromUtf8(probe->readAllStandardOutput()));
        if (!reply.isEmpty())
            handleBridgeReply(reply, watching);
    });
    // Leave time for another ordinary poll before the original 5 s watchdog.
    // Timed-out, failed and superseded probes never extend that deadline.
    QTimer::singleShot(pollTimeout, Qt::PreciseTimer, probe, [this, probe] {
        if (probe == m_bridgePoll) {
            cancelBridgePoll();
            if (m_bridgeWatchdog.remainingTime() > 0)
                pollBridge();
        }
    });
    probe->start(m_adbPath, {"-s", serial, "shell", "content", "call",
                             "--uri", m_bridgeUri, "--method", watching ? "poll" : "idle", "--arg", id});
}

void DirectController::handleBridgeReply(const QString &reply, bool watching)
{
    QScopedValueRollback<bool> polling(m_polling, true);
    const auto id = m_bridgeId;
    const auto serial = m_bridgePlan.value("serial").toString();
    if (watching) {
        const bool awaiting = m_bridgeRequest == "waiting";
        if (awaiting ? (reply == "ask" || reply == "ready") : reply == "live")
            m_bridgeWatchdog.start();
        else if (reply != "stop" && reply != "gone")
            return; // Neither renew the deadline nor dismiss a pending prompt.
    }
    if (!m_bridgeRequest.isEmpty() && m_bridgeExpiry.hasExpired()) {
        answerDirect(m_bridgeRequest, false);
        return;
    }
    if (reply == "stop" || reply == "gone") {
        if (watching)
            stop();
        if (reply == "gone") {
            clearBridge();
            emitStatus();
        }
    } else if (m_bridgeRequest == "waiting") {
        if (reply == "ready")
            answerDirect("waiting", true);
    } else if (!watching && reply.startsWith("request")) {
        const auto request = reply.mid(7);
        if (m_lanBusy || m_bridgePlan.value("expected").toString().isEmpty()) {
            bridgeCall(serial, id, "deny" + request);
        } else if (request != m_bridgeRequest) {
            m_bridgeRequest = request;
            m_bridgeExpiry = QDeadlineTimer(m_bridgeApproval.interval(), Qt::PreciseTimer);
            if (m_askBeforeConnect) {
                m_bridgeApproval.start();
                emitStatus();
            } else {
                answerDirect(request, true);
            }
        }
    } else if (!m_bridgeRequest.isEmpty()) {
        clearBridgeRequest();
        emitStatus();
    }
}

bool DirectController::stop()
{
    m_bridgeWatchdog.stop();
    clearBridgeRequest();
    cancelReconnect();
    m_autoBlocked = true;
    m_activePlan.clear();
    m_standbyPlan.clear();
    stopProcess(false);
    setError({});
    setNotice(QStringLiteral("已停止直接控制。"));
    emitStatus();
    return true;
}

bool DirectController::retry()
{
    if (m_standbyPlan.isEmpty())
        return false;
    cancelReconnect();
    return retryWaiting();
}

QVariantMap DirectController::savedProfile(const QString &id) const
{
    for (const QVariant &value : profiles()) {
        const QVariantMap candidate = value.toMap();
        if (id.isEmpty() ? candidate.value(QStringLiteral("auto")).toBool()
                         : candidate.value(QStringLiteral("id")).toString() == id)
            return candidate;
    }
    return {};
}

bool DirectController::connectSaved(const QString &id)
{
    if (occupied() || m_lanBusy || !m_store || (id.isEmpty() && m_autoBlocked))
        return false;
    const QVariantMap record = savedProfile(id);
    if (record.isEmpty() || record.value(QStringLiteral("mode")).toString() == QStringLiteral("lan"))
        return false;
    const QString wantedId = id.isEmpty() ? record.value(QStringLiteral("id")).toString() : id;
    if (!id.isEmpty())
        cancelReconnect();
    const bool automatic = id.isEmpty();
    const int revision = m_revision;
    if (automatic)
        m_reconnectId = wantedId;
    QScopedValueRollback<bool> busy(m_busy, true);
    refreshDevices();
    const auto match = matchingDevice(record.value("mode").toString(), wantedId);
    if (revision != m_revision || (automatic && m_reconnectId != wantedId))
        return false;
    if (match.isEmpty()) {
        if (automatic)
            scheduleReconnect(wantedId);
        return false;
    }
    const auto serial = match.value("serial").toString();
    if (!phoneUnlocked(serial)) {
        cancelReconnect();
        return false;
    }
    if (revision != m_revision || (automatic && m_reconnectId != wantedId))
        return false;
    QVariantMap options = record;
    options.insert("serial", serial);
    options.insert("remember", true);
    options.insert("expected", wantedId);
    options.insert("automaticAttempt", automatic);
    const bool started = startInternal(options, false);
    if (!started && automatic && m_reconnectId == wantedId && revision == m_revision)
        scheduleReconnect(wantedId);
    return started;
}

bool DirectController::forget(const QString &id)
{
    if (m_running || m_paused || m_busy) {
        setNotice(QStringLiteral("请先结束当前直控。"));
        return false;
    }
    if (m_reconnectId == id)
        cancelReconnect();
    if (!m_store || !m_store->forget(id))
        return false;
    emit profilesChanged();
    return true;
}

bool DirectController::setPreference(const QString &id, bool automatic)
{
    if (!automatic && m_reconnectId == id)
        cancelReconnect();
    if (!m_store || m_store->find(id).isEmpty())
        return false;
    if (!m_store->update(id, {{QStringLiteral("auto"), automatic}}))
        return false;
    for (auto *plan : {&m_activePlan, &m_standbyPlan}) {
        if (plan->value("profileId") == id || (automatic && !plan->isEmpty()))
            plan->insert("auto", automatic && plan->value("profileId") == id);
    }
    emit profilesChanged();
    return true;
}

quintptr DirectController::findScrcpyWindow(quint64 processId, QRect *rect,
                                            bool includeHidden) const
{
#ifdef Q_OS_WIN
    struct Search {
        DWORD processId = 0;
        HWND handle = nullptr;
        QRect rect;
        QString wantedTitle;
        bool includeHidden = false;
    } search;
    search.processId = static_cast<DWORD>(processId);
    search.wantedTitle = m_scrcpyTitle;
    search.includeHidden = includeHidden;
    EnumWindows([](HWND window, LPARAM parameter) -> BOOL {
        auto *state = reinterpret_cast<Search *>(parameter);
        if (!state->includeHidden && (!IsWindowVisible(window) || IsIconic(window)))
            return TRUE;
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (process != state->processId)
            return TRUE;
        wchar_t title[512]{};
        GetWindowTextW(window, title, 511);
        const QString text = QString::fromWCharArray(title);
        const bool iconic = IsIconic(window) != 0;
        RECT bounds{};
        QRect candidateRect;
        if (!iconic) {
            if (!GetWindowRect(window, &bounds))
                return TRUE;
            candidateRect = QRect(bounds.left, bounds.top, bounds.right - bounds.left,
                                  bounds.bottom - bounds.top);
            if (text != state->wantedTitle
                && (candidateRect.width() < 160 || candidateRect.height() < 160))
                return TRUE;
        }
        if (text == state->wantedTitle) {
            state->handle = window;
            state->rect = candidateRect;
            return FALSE;
        }
        if (!state->handle) {
            state->handle = window;
            state->rect = candidateRect;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    if (rect)
        *rect = search.rect;
    return reinterpret_cast<quintptr>(search.handle);
#else
    Q_UNUSED(processId);
    Q_UNUSED(includeHidden);
    if (rect)
        *rect = {};
    return 0;
#endif
}

bool DirectController::keyboardReady() const
{
    return m_keyboard && m_keyboard->ready();
}

bool DirectController::keyboardFailed() const
{
    return m_keyboard && m_keyboard->hasFailed();
}

bool DirectController::canType() const
{
    if (!keyboardReady() || !m_running || !m_frameReady || m_paused || m_phoneActive
        || m_switching || m_stopping || !m_viewer || !m_dockVisible || !m_videoHandle)
        return false;
#ifdef Q_OS_WIN
    const auto host = reinterpret_cast<HWND>(m_viewer->winId());
    return GetForegroundWindow() == host && GetFocus() == host && !IsIconic(host)
        && IsWindowVisible(reinterpret_cast<HWND>(m_videoHandle));
#else
    return m_viewer->isActive();
#endif
}

void DirectController::cancelTyping()
{
    if (m_keyboard)
        m_keyboard->cancel();
}

void DirectController::sendText(const QString &text)
{
    if (canType())
        m_keyboard->text(text);
}

void DirectController::sendKey(int key, int modifiers)
{
    if (!canType() || (modifiers & (Qt::AltModifier | Qt::MetaModifier)))
        return;
    if (key == Qt::Key_V && (modifiers & Qt::ControlModifier))
        m_keyboard->text(QGuiApplication::clipboard()->text(), true);
    else
        m_keyboard->key(key, modifiers);
}

void DirectController::setViewer(QWindow *viewer)
{
    if (m_viewer == viewer)
        return;
    if (m_viewer)
        disconnect(m_viewer, nullptr, this, nullptr);
    m_viewer = viewer;
    if (!viewer)
        return;
    connect(viewer, &QWindow::visibilityChanged, this, [this] {
        if (m_videoHandle) {
            layoutViewer();
            updateDockWindow();
#ifdef Q_OS_WIN
            if (m_videoHandle && m_activePlan.value("native").toBool())
                PostMessageW(reinterpret_cast<HWND>(m_videoHandle), WM_APP + 71, 0, 0);
#endif
        }
    });
    connect(viewer, &QWindow::widthChanged, this, &DirectController::layoutViewer);
    connect(viewer, &QWindow::heightChanged, this, &DirectController::layoutViewer);
    connect(viewer, &QWindow::screenChanged, this, &DirectController::layoutViewer);
}

quintptr DirectController::viewerHandle() const
{
    return m_videoHandle && m_viewer ? quintptr(m_viewer->winId())
                                     : findScrcpyWindow(m_scrcpyPid, nullptr, true);
}

void DirectController::releaseViewer()
{
    setRenderFps(-1);
    delete m_keyboard;
    m_keyboard = nullptr;
#ifdef Q_OS_WIN
    // QProcess::terminate looks for top-level windows. The embedded SDL
    // window needs its own close message before the process is reaped.
    HWND video = reinterpret_cast<HWND>(m_videoHandle);
    if (video && m_viewer && GetParent(video) == reinterpret_cast<HWND>(m_viewer->winId()))
        PostMessageW(video, WM_CLOSE, 0, 0);
#endif
    m_aspect.clear();
    const bool restoreSetup = activeViewer() && m_setupWindow;
    m_videoHandle = 0;
    if (m_viewer)
        m_viewer->hide();
    if (restoreSetup && m_setupWindow) {
        m_setupWindow->setWindowStates(m_setupWindow->windowStates() & ~Qt::WindowMinimized);
        m_setupWindow->show();
        m_setupWindow->raise();
        m_setupWindow->requestActivate();
    }
}

void DirectController::layoutViewer()
{
#ifdef Q_OS_WIN
    if (!m_videoHandle || !m_viewer || m_videoSize.isEmpty())
        return;
    const HWND host = reinterpret_cast<HWND>(m_viewer->winId());
    const HWND video = reinterpret_cast<HWND>(m_videoHandle);
    RECT client{};
    if (GetParent(video) != host || !GetClientRect(host, &client) || IsIconic(host))
        return;
    const double scale = m_viewer->devicePixelRatio();
    const int bar = qRound(m_dockHeight * scale);
    const QSize area(client.right, client.bottom - bar);
    if (area.isEmpty())
        return;
    const int width = qRound(area.width() / scale);
    const int y = qRound(area.height() / scale);
    const bool changed = m_dockWidth != width || m_dockY != y;
    m_dockWidth = width;
    m_dockY = y;
    // Qt can notify both dimensions for a single native resize. Avoid a
    // second cross-process layout, but always repair a moved or hidden child.
    RECT current{};
    POINT origin{};
    const bool visible = (GetWindowLongPtrW(video, GWL_STYLE) & WS_VISIBLE) != 0;
    const bool shouldShow = !m_phoneActive;
    if (visible != shouldShow || !GetWindowRect(video, &current) || !ClientToScreen(host, &origin)
        || current.left != origin.x || current.top != origin.y
        || current.right - current.left != area.width() || current.bottom - current.top != area.height()) {
        SetWindowPos(video, HWND_TOP, 0, 0, area.width(), area.height(),
                     SWP_NOACTIVATE | (shouldShow ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    }
    if (changed)
        emit dockChanged();
#endif
}

void DirectController::updateDockWindow()
{
#ifdef Q_OS_WIN
    if (!m_scrcpyPid || !m_running || m_paused || !m_frameReady)
        return;
    if (!m_viewer) {
        // Headless controller clients leave the native player standalone.
        const bool visible = !m_phoneActive && findScrcpyWindow(m_scrcpyPid);
        if (m_dockVisible != visible) {
            m_dockVisible = visible;
            emit dockChanged();
        }
        return;
    }
    if (!m_videoHandle && !m_phoneActive) {
        QRect frame;
        const auto handle = findScrcpyWindow(m_scrcpyPid, &frame);
        if (!handle || !frame.isValid())
            return;
        const HWND video = reinterpret_cast<HWND>(handle);
        const HWND host = reinterpret_cast<HWND>(m_viewer->winId());
        const LONG_PTR style = GetWindowLongPtrW(video, GWL_STYLE);
        SetWindowLongPtrW(video, GWL_STYLE,
                          (style & ~(WS_POPUP | WS_OVERLAPPEDWINDOW)) | WS_CHILD);
        SetLastError(ERROR_SUCCESS);
        if (!SetParent(video, host) && GetLastError() != ERROR_SUCCESS) {
            SetWindowLongPtrW(video, GWL_STYLE, style);
            setError(QStringLiteral("无法将投屏画面嵌入直控窗口。"));
            return;
        }
        m_windowTimer.stop(); // Discovery only. The native parent owns all movement.
        m_videoHandle = handle;
        if (m_keyboard)
            m_keyboard->attach(quintptr(host), handle);
        SetWindowPos(video, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE
                     | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        const double scale = m_viewer->devicePixelRatio();
        const QRect work = m_viewer->screen()->availableGeometry();
        const QMargins margins = m_viewer->frameMargins();
        const QSize available = work.size() - QSize(margins.left() + margins.right(),
            margins.top() + margins.bottom() + m_dockHeight);
        // Fit the source to the work area in physical pixels. The standalone
        // player's initial window can already be downscaled or DPI-adjusted.
        const auto source = m_activePlan.value("res") == "native" ? m_videoSize : frame.size();
        const QSize initial = m_videoSize.scaled((source / scale).boundedTo(available),
                                                Qt::KeepAspectRatio);
        const auto previous = m_activePlan.take("previousSize").toSize();
        m_viewer->resize(previous.isValid() ? previous : QSize(initial.width(), initial.height() + m_dockHeight));
        m_aspect.setFrame(m_viewer, m_videoSize, m_dockHeight);
        // Keep the setup page alive, but remove its taskbar entry only
        // after the player has been successfully embedded.
        if (m_setupWindow) {
            m_viewer->setIcon(m_setupWindow->icon());
            m_setupWindow->hide();
        }
        m_viewer->showNormal();
        // STARTUPINFO may suppress the first ShowWindow on Windows.
        if (!IsWindowVisible(host))
            ShowWindow(host, SW_SHOWNORMAL);
        m_viewer->requestActivate();
        layoutViewer();
        if (!IsWindowVisible(video)) {
            setError(QStringLiteral("直控画面未显示，已停止连接。"));
            stopProcess(false);
            return;
        }
    }
    const HWND host = reinterpret_cast<HWND>(m_viewer->winId());
    const bool visible = m_videoHandle && IsWindowVisible(host)
        && !IsIconic(host);
    if (visible != m_dockVisible) {
        m_dockVisible = visible;
        m_watchTimer.setInterval(visible ? 450 : 950);
        if (!visible) {
            setRenderFps(-1);
            m_rate.idle();
            cancelTyping();
        }
        emit dockChanged();
    }
#endif
}

void DirectController::bringDirect()
{
    if (!m_scrcpyPid)
        return;
#ifdef Q_OS_WIN
    const HWND window = reinterpret_cast<HWND>(viewerHandle());
    if (!window)
        return;
    if (IsIconic(window))
        ShowWindow(window, SW_RESTORE);
    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
    updateDockWindow();
#endif
}

void DirectController::toggleDirect()
{
    if (!m_scrcpyPid)
        return;
#ifdef Q_OS_WIN
    const HWND window = reinterpret_cast<HWND>(viewerHandle());
    if (!window)
        return;
    // Hiding the viewer keeps the session and panel power policy intact.
    if (IsWindowVisible(window) && !IsIconic(window)) {
        ShowWindow(window, SW_HIDE);
        updateDockWindow();
    } else {
        bringDirect();
    }
#endif
}

void DirectController::sendNav(const QString &action)
{
    if (m_phoneActive || !m_running || m_paused || !m_scrcpy)
        return;
    static const QHash<QString, QString> keys{
        {QStringLiteral("recents"), QStringLiteral("187")},
        {QStringLiteral("home"), QStringLiteral("3")},
        {QStringLiteral("back"), QStringLiteral("4")},
    };
    if (!keys.contains(action))
        return;
    const QString serial = m_activePlan.value(QStringLiteral("serial")).toString();
    // runCommand pumps events, so arm before sending the key. Once the
    // launcher lights the panel, wait for three consecutive OFF samples
    // before treating another display wake as a handover.
    if (action == QStringLiteral("recents") && singleScreenSession() && !m_phoneActive) {
        m_recentsWakeDeadline = QDeadlineTimer(5000);
        m_recentsRetryTicks = 0;
    }
    runCommand(m_adbPath,
               {QStringLiteral("-s"), serial, QStringLiteral("shell"),
                QStringLiteral("input"), QStringLiteral("keyevent"), keys.value(action)},
               adbEnvironment(), QDir(m_root).filePath(QStringLiteral("scrcpy")), 1400);
}

void DirectController::setNotice(const QString &notice)
{
    if (m_notice == notice)
        return;
    m_notice = notice;
    emitStatus();
}

void DirectController::setError(const QString &error)
{
    if (m_error == error)
        return;
    m_error = error;
    emitStatus();
}

void DirectController::emitStatus()
{
    emit statusChanged();
}

void DirectController::copyText(const QString &text)
{
    if (QClipboard *clipboard = QGuiApplication::clipboard())
        clipboard->setText(text);
}

void DirectController::close()
{
    stopAudio();
    clearBridge();
    cancelReconnect();
    stopProbe();
    ++m_revision;
    m_setupWindow.clear(); // Application shutdown must not reopen setup.
    ++m_displayRevision;
    m_watchTimer.stop();
    releaseDirectWakeLock();
    m_windowTimer.stop();
    releaseViewer();
    QProcess *process = m_scrcpy;
    m_scrcpy = nullptr;
    if (process) {
        process->disconnect(this);
        process->terminate();
        if (!process->waitForFinished(450)) {
            process->kill();
            process->waitForFinished(1000);
        }
        process->deleteLater();
    }
    QProcess *server = m_adbServer;
    m_adbServer = nullptr;
    if (server) {
        server->disconnect(this);
        server->terminate();
        if (!server->waitForFinished(300)) {
            server->kill();
            server->waitForFinished(1000);
        }
        server->deleteLater();
    }
    const QList<QProcess *> remaining = findChildren<QProcess *>();
    for (QProcess *child : remaining) {
        if (child == process || child == server || child->state() == QProcess::NotRunning)
            continue;
        child->disconnect(this);
        child->terminate();
        if (!child->waitForFinished(450)) {
            child->kill();
            child->waitForFinished(1000);
        }
    }
    m_adbPort = 0;
}

} // namespace clearphone
