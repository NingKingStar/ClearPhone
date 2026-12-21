#include "DirectController.h"

#include "DeviceStore.h"
#include "Protocol.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include <algorithm>

namespace clearphone {

namespace {

bool keyguardOpen(const QString &text)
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

} // namespace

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

    m_windowTimer.setInterval(250);
    connect(&m_windowTimer, &QTimer::timeout, this, &DirectController::updateDockWindow);
    m_watchTimer.setInterval(950);
    connect(&m_watchTimer, &QTimer::timeout, this, [this] {
        if (!m_running || m_paused || m_busy || m_checkingGuard || !m_scrcpy)
            return;
        const QString serial = m_activePlan.value(QStringLiteral("serial")).toString();
        if (serial.isEmpty())
            return;
        m_checkingGuard = true;
        const bool unlocked = phoneUnlocked(serial);
        m_checkingGuard = false;
        if (!unlocked && m_running && !m_paused)
            suspendFor(QStringLiteral("locked"));
    });
    m_retryTimer.setSingleShot(true);
    connect(&m_retryTimer, &QTimer::timeout, this, [this] { retryWaiting(false); });
}

DirectController::~DirectController()
{
    close();
}

QVariantList DirectController::profiles() const
{
    return m_store ? m_store->list() : QVariantList{};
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
    }
    if (!alive) {
        m_adbServer->kill();
        m_adbServer->waitForFinished(1000);
        if (error)
            *error = QStringLiteral("无法启动本机无线调试服务。");
        return false;
    }
    QProcess *server = m_adbServer;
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
        QString mode = serial.startsWith(QStringLiteral("emulator-")) ? QStringLiteral("emulator")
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
    return result.code == 0 && keyguardOpen(result.out);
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

bool DirectController::start(const QVariantMap &options)
{
    if (m_busy || m_scrcpy || m_paused) {
        setNotice(QStringLiteral("已有控制窗口、正在连接或正在恢复原设备。"));
        return false;
    }
    m_busy = true;
    const bool started = startInternal(options, false);
    m_busy = false;
    emitStatus();
    return started;
}

bool DirectController::startInternal(const QVariantMap &options, bool resuming)
{
    if (!m_available) {
        setNotice(QStringLiteral("未找到官方 scrcpy 组件，请完整解压 Windows 便携包。"));
        return false;
    }
    const QString audio = options.value(QStringLiteral("audio"), QStringLiteral("phone")).toString();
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
        QStringLiteral("--keyboard=disabled"),
    };
    if (audio == QStringLiteral("pc")) {
        arguments << QStringLiteral("--audio-source=output") << QStringLiteral("--require-audio");
    } else {
        arguments << QStringLiteral("--no-audio");
    }
    arguments << QStringLiteral("--no-mouse-hover")
              << QStringLiteral("--no-clipboard-autosync")
              << QStringLiteral("--no-power-on")
              << QStringLiteral("--no-downsize-on-error")
              << QStringLiteral("--window-title=") + m_scrcpyTitle
              << QStringLiteral("--shortcut-mod=rctrl")
              << QStringLiteral("--render-fit=letterbox")
              << QStringLiteral("--max-fps=") + QString::number(fps)
              << QStringLiteral("--print-fps")
              << QStringLiteral("--verbosity=info");
    if (maxSize > 0)
        arguments << QStringLiteral("--max-size=") + QString::number(maxSize);

    QProcess *process = new QProcess(this);
    m_scrcpy = process;
    m_scrcpyPid = 0;
    m_frameReady = false;
    m_textureReported = false;
    m_transportLost = false;
    m_hadFrame = false;
    m_actualFps = 0;
    m_stdoutBuffer.clear();
    m_stderrBuffer.clear();
    process->setProgram(m_scrcpyPath);
    process->setArguments(arguments);
    process->setWorkingDirectory(QDir(m_root).filePath(QStringLiteral("scrcpy")));
    process->setProcessEnvironment(adbEnvironment());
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
            [this, process](int exitCode, QProcess::ExitStatus) {
        if (process != m_scrcpy)
            return;
        processFinished(exitCode);
        process->deleteLater();
    });
    connect(process, &QProcess::errorOccurred, this,
            [this, process](QProcess::ProcessError error) {
        if (process != m_scrcpy || error != QProcess::FailedToStart)
            return;
        setError(QStringLiteral("scrcpy 未能启动。"));
        processFinished(-1);
    });
    process->start();
    if (!process->waitForStarted(2000)) {
        setError(QStringLiteral("scrcpy 未能启动。"));
        process->deleteLater();
        m_scrcpy = nullptr;
        return false;
    }
    m_scrcpyPid = process->processId();
    m_activePlan = {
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
    };
    m_running = true;
    m_paused = false;
    m_canRetry = false;
    m_quarterTurnTitle.clear();
    m_windowTimer.start();
    m_watchTimer.start();
    setNotice(QStringLiteral("正在打开独立控制窗口…"));
    emitStatus();
    QTimer::singleShot(12000, this, [this, generation] {
        if (generation == m_revision && m_scrcpy && !m_textureReported && !m_paused) {
            setError(QStringLiteral("scrcpy 启动超时，没有收到可用画面。"));
            stopProcess(false);
            setNotice(QStringLiteral("未收到画面，直控已停止。"));
            emitStatus();
        }
    });
    return true;
}

void DirectController::parseScrcpyLine(const QByteArray &rawLine)
{
    const QString line = QString::fromUtf8(rawLine).trimmed();
    if (line.isEmpty())
        return;
    static const QRegularExpression lost(
        QStringLiteral("unauthorized|offline|device not found|no devices|device disconnected|connection (?:reset|closed)"),
        QRegularExpression::CaseInsensitiveOption);
    if (lost.match(line).hasMatch())
        m_transportLost = true;
    const QString why = explainScrcpyError(line);
    if (!why.isEmpty())
        setError(why);
    static const QRegularExpression fpsPattern(QStringLiteral(":\\s*(\\d{1,4})\\s+fps(?:[ \\t(]|$)"));
    const QRegularExpressionMatch fps = fpsPattern.match(line);
    if (fps.hasMatch()) {
        m_actualFps = fps.captured(1).toInt();
        emitStatus();
    }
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
    const bool opening = !m_textureReported;
    m_textureReported = true;
    m_frameReady = true;
    if (opening) {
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
        setNotice(QStringLiteral("scrcpy 已打开。点按、拖动、长按由手机直接识别。"));
        emit firstFrame();
    }
    updateDockWindow();
    emitStatus();
}

void DirectController::processFinished(int exitCode)
{
    if (m_stopping)
        return;
    const bool hadFrame = m_textureReported;
    const bool transportLost = m_transportLost;
    const QVariantMap plan = m_activePlan;
    m_scrcpy = nullptr;
    m_scrcpyPid = 0;
    m_running = false;
    m_frameReady = false;
    m_dockVisible = false;
    m_windowTimer.stop();
    m_watchTimer.stop();
    emit dockChanged();
    emit viewEnded();
    m_activePlan.clear();
    if (hadFrame && (exitCode == 2 || exitCode == 1 && transportLost)) {
        QVariantMap carried = plan;
        carried.remove(QStringLiteral("resuming"));
        beginStandby(carried, QStringLiteral("offline"));
        return;
    }
    if (exitCode != 0 && m_error.isEmpty())
        setError(QStringLiteral("scrcpy 没能建立画面或设备已断开。请检查调试授权后重试。"));
    setNotice(QStringLiteral("直控窗口已关闭。"));
    emitStatus();
}

void DirectController::beginStandby(const QVariantMap &plan, const QString &reason)
{
    m_standbyPlan = plan;
    m_paused = true;
    m_running = true;
    m_frameReady = false;
    m_canRetry = false;
    m_retryDelay = 850;
    setError({});
    setNotice(reason == QStringLiteral("locked")
                  ? QStringLiteral("手机锁屏，画面与触控暂停。解锁后恢复原连接。")
                  : QStringLiteral("手机暂不可达，保留当前会话，等待原设备恢复。"));
    emitStatus();
    m_retryTimer.start(m_retryDelay);
}

void DirectController::suspendFor(const QString &reason)
{
    if (!m_running || m_paused || !m_scrcpy)
        return;
    QVariantMap plan = m_activePlan;
    plan.remove(QStringLiteral("resuming"));
    stopProcess(true);
    beginStandby(plan, reason);
}

bool DirectController::retryWaiting(bool manual)
{
    if (m_standbyPlan.isEmpty() || m_scrcpy || m_busy)
        return false;
    if (manual) {
        m_canRetry = false;
        m_retryDelay = 850;
        m_autoBlocked = false;
        setNotice(QStringLiteral("正在查找原设备…"));
        emitStatus();
    }
    m_busy = true;
    QString adbError;
    if (!ensureAdb(&adbError)) {
        m_busy = false;
        setNotice(adbError);
        m_retryTimer.start(3500);
        return false;
    }
    const CommandResult result = runCommand(
        m_adbPath, {QStringLiteral("devices"), QStringLiteral("-l")}, adbEnvironment(),
        QDir(m_root).filePath(QStringLiteral("scrcpy")), 4500);
    if (result.code != 0) {
        m_busy = false;
        m_retryTimer.start(3500);
        return false;
    }
    m_devices = parseDeviceRows(result.out);
    emit devicesChanged();
    const QString mode = m_standbyPlan.value(QStringLiteral("mode")).toString();
    const QString wantedProfile = m_standbyPlan.value(QStringLiteral("profileId")).toString();
    QList<QVariantMap> matches;
    bool unauthorized = false;
    for (const QVariant &value : std::as_const(m_devices)) {
        const QVariantMap device = value.toMap();
        if (device.value(QStringLiteral("mode")).toString() != mode)
            continue;
        if (device.value(QStringLiteral("state")).toString() == QStringLiteral("unauthorized"))
            unauthorized = true;
        if (device.value(QStringLiteral("state")).toString() != QStringLiteral("device"))
            continue;
        const QString serial = device.value(QStringLiteral("serial")).toString();
        if (profileId(deviceIdentity(serial), mode) == wantedProfile)
            matches.append(device);
    }
    if (unauthorized) {
        m_busy = false;
        m_standbyPlan.clear();
        m_paused = false;
        m_running = false;
        m_canRetry = true;
        setError(QStringLiteral("手机已撤销调试授权，请主动重新授权。"));
        setNotice(QStringLiteral("手机已撤销调试授权。"));
        emitStatus();
        return false;
    }
    if (matches.size() != 1) {
        m_busy = false;
        m_retryDelay = std::min(30000, int(m_retryDelay * 1.7));
        m_retryTimer.start(m_retryDelay);
        return false;
    }
    const QString serial = matches.first().value(QStringLiteral("serial")).toString();
    if (!phoneUnlocked(serial)) {
        m_busy = false;
        m_retryTimer.start(850);
        setNotice(QStringLiteral("手机锁屏，已暂停画面和触控。解锁后自动恢复。"));
        emitStatus();
        return false;
    }
    QVariantMap options = m_standbyPlan;
    options.insert(QStringLiteral("serial"), serial);
    options.insert(QStringLiteral("resuming"), true);
    m_busy = false;
    const bool resumed = startInternal(options, true);
    if (!resumed) {
        m_retryTimer.start(1200);
        setNotice(QStringLiteral("原设备已经解锁，正在等待新画面。"));
        emitStatus();
    }
    return resumed;
}

void DirectController::stopProcess(bool keepWaiting)
{
    ++m_revision;
    m_stopping = true;
    m_windowTimer.stop();
    m_watchTimer.stop();
    QProcess *process = m_scrcpy;
    m_scrcpy = nullptr;
    m_scrcpyPid = 0;
    m_frameReady = false;
    m_dockVisible = false;
    if (!keepWaiting) {
        m_running = false;
        m_paused = false;
        m_standbyPlan.clear();
        m_retryTimer.stop();
    }
    if (process) {
        process->disconnect(this);
        process->terminate();
        QTimer::singleShot(450, process, [process] {
            if (process->state() != QProcess::NotRunning)
                process->kill();
            process->deleteLater();
        });
    }
    m_stopping = false;
    emit dockChanged();
    emitStatus();
}

bool DirectController::stop()
{
    m_autoBlocked = true;
    m_activePlan.clear();
    m_standbyPlan.clear();
    m_retryTimer.stop();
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
    return retryWaiting(true);
}

bool DirectController::connectSaved(const QString &id)
{
    if (m_busy || m_running || m_paused || !m_store || (id.isEmpty() && m_autoBlocked))
        return false;
    QVariantMap record;
    if (!id.isEmpty()) {
        record = m_store->find(id);
    } else {
        for (const QVariant &value : m_store->list()) {
            const QVariantMap candidate = value.toMap();
            if (candidate.value(QStringLiteral("auto")).toBool()) {
                record = candidate;
                break;
            }
        }
    }
    if (record.isEmpty() || record.value(QStringLiteral("mode")).toString() == QStringLiteral("lan"))
        return false;
    m_busy = true;
    refreshDevices();
    const QString mode = record.value(QStringLiteral("mode")).toString();
    QList<QVariantMap> matches;
    for (const QVariant &value : std::as_const(m_devices)) {
        const QVariantMap device = value.toMap();
        if (device.value(QStringLiteral("state")).toString() != QStringLiteral("device")
            || device.value(QStringLiteral("mode")).toString() != mode) {
            continue;
        }
        const QString serial = device.value(QStringLiteral("serial")).toString();
        if (profileId(deviceIdentity(serial), mode) == id)
            matches.append(device);
    }
    if (matches.size() != 1) {
        m_busy = false;
        return false;
    }
    const QString serial = matches.first().value(QStringLiteral("serial")).toString();
    if (!phoneUnlocked(serial)) {
        m_busy = false;
        return false;
    }
    QVariantMap options = record;
    options.insert(QStringLiteral("serial"), serial);
    options.insert(QStringLiteral("remember"), true);
    options.insert(QStringLiteral("expected"), id);
    m_busy = false;
    return start(options);
}

bool DirectController::forget(const QString &id)
{
    if (m_running || m_paused || m_busy) {
        setNotice(QStringLiteral("请先结束当前直控。"));
        return false;
    }
    if (!m_store || !m_store->forget(id))
        return false;
    emit profilesChanged();
    return true;
}

bool DirectController::setPreference(const QString &id, bool automatic)
{
    if (!m_store || m_store->find(id).isEmpty())
        return false;
    if (!m_store->update(id, {{QStringLiteral("auto"), automatic}}))
        return false;
    emit profilesChanged();
    return true;
}

quintptr DirectController::findScrcpyWindow(quint64 processId, QRect *rect) const
{
#ifdef Q_OS_WIN
    struct Search {
        DWORD processId = 0;
        HWND handle = nullptr;
        QRect rect;
        QString wantedTitle;
    } search;
    search.processId = static_cast<DWORD>(processId);
    search.wantedTitle = m_scrcpyTitle;
    EnumWindows([](HWND window, LPARAM parameter) -> BOOL {
        auto *state = reinterpret_cast<Search *>(parameter);
        if (!IsWindowVisible(window))
            return TRUE;
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (process != state->processId)
            return TRUE;
        wchar_t title[512]{};
        GetWindowTextW(window, title, 511);
        const QString text = QString::fromWCharArray(title);
        RECT bounds{};
        if (!GetWindowRect(window, &bounds) || bounds.right - bounds.left < 160
            || bounds.bottom - bounds.top < 160) {
            return TRUE;
        }
        state->handle = window;
        state->rect = QRect(bounds.left, bounds.top, bounds.right - bounds.left,
                            bounds.bottom - bounds.top);
        if (text == state->wantedTitle)
            return FALSE;
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    if (rect)
        *rect = search.rect;
    return reinterpret_cast<quintptr>(search.handle);
#else
    Q_UNUSED(processId);
    if (rect)
        *rect = {};
    return 0;
#endif
}

void DirectController::updateDockWindow()
{
    if (!m_scrcpyPid || !m_running || m_paused) {
        if (m_dockVisible) {
            m_dockVisible = false;
            emit dockChanged();
        }
        return;
    }
    QRect rect;
    const quintptr window = findScrcpyWindow(m_scrcpyPid, &rect);
    if (!window || !rect.isValid()) {
        if (m_dockVisible) {
            m_dockVisible = false;
            emit dockChanged();
        }
        return;
    }
    constexpr int dockWidth = 204;
    constexpr int dockHeight = 58;
    const int nextX = rect.left() + std::max(0, (rect.width() - dockWidth) / 2);
    const int nextY = std::max(rect.top(), rect.bottom() - dockHeight - 6);
    const bool changed = !m_dockVisible || nextX != m_dockX || nextY != m_dockY;
    m_dockX = nextX;
    m_dockY = nextY;
    m_dockVisible = true;
    if (changed)
        emit dockChanged();
}

void DirectController::bringDirect()
{
    if (!m_scrcpyPid)
        return;
#ifdef Q_OS_WIN
    const HWND window = reinterpret_cast<HWND>(findScrcpyWindow(m_scrcpyPid));
    if (!window)
        return;
    if (IsIconic(window))
        ShowWindow(window, SW_RESTORE);
    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
#endif
}

void DirectController::sendNav(const QString &action)
{
    if (!m_running || m_paused || !m_scrcpy)
        return;
    static const QHash<QString, QString> keys{
        {QStringLiteral("recents"), QStringLiteral("187")},
        {QStringLiteral("home"), QStringLiteral("3")},
        {QStringLiteral("back"), QStringLiteral("4")},
    };
    if (!keys.contains(action))
        return;
    const QString serial = m_activePlan.value(QStringLiteral("serial")).toString();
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
    m_retryTimer.stop();
    m_windowTimer.stop();
    m_watchTimer.stop();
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
    m_adbPort = 0;
}

} // namespace clearphone

