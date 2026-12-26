#include "AppController.h"

#include "Protocol.h"

#include <QCoreApplication>
#include <QDir>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>

#include <algorithm>

namespace clearphone {

namespace {

QString dataDirectory()
{
#ifdef Q_OS_WIN
    const QString local = qEnvironmentVariable("LOCALAPPDATA");
    if (!local.isEmpty())
        return QDir(local).filePath(QStringLiteral("ClearPhone"));
#endif
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

QString dataFile(const QString &name)
{
    const QString directory = dataDirectory();
    QDir().mkpath(directory);
    return QDir(directory).filePath(name);
}

int prefixLength(quint32 mask)
{
    int bits = 0;
    for (quint32 value = mask; value & 0x80000000U; value <<= 1)
        ++bits;
    return bits;
}

bool contiguousMask(quint32 mask)
{
    const quint32 inverse = ~mask;
    return (inverse & (inverse + 1U)) == 0;
}

QString modeLabel(const QString &mode)
{
    if (mode == QStringLiteral("usb"))
        return QStringLiteral("USB");
    if (mode == QStringLiteral("wireless"))
        return QStringLiteral("同网无线");
    if (mode == QStringLiteral("lan"))
        return QStringLiteral("局域网投屏");
    return mode;
}

} // namespace

AppController::AppController(QObject *parent)
    : QObject(parent)
    , m_directStore(dataFile(QStringLiteral("devices.json")))
    , m_lanStore(dataFile(QStringLiteral("nearby.json")))
    , m_direct(&m_directStore)
    , m_mirror(&m_lanStore)
{
    QSettings settings(dataFile(QStringLiteral("settings.ini")), QSettings::IniFormat);
    m_mirror.setComputerKeyFile(dataFile("nearby-key.dat"));
    m_askBeforeConnect = settings.value("connections/ask", false).toBool();
    m_mirror.setAskBeforeConnect(m_askBeforeConnect);
    m_direct.setAskBeforeConnect(m_askBeforeConnect);
    m_selectedInterface = settings.value(QStringLiteral("lan/interface")).toString();
    const QString quality = settings.value(QStringLiteral("lan/quality"), QStringLiteral("auto")).toString();
    const int fps = settings.value(QStringLiteral("lan/fps"), 60).toInt();
    m_dualScreen = settings.value(QStringLiteral("display/dualScreen"), false).toBool();
    static const QStringList directQualities{
        QStringLiteral("native"), QStringLiteral("4k"), QStringLiteral("2k"),
        QStringLiteral("1080p"), QStringLiteral("720p"),
    };
    const QString directQuality =
        settings.value(QStringLiteral("direct/quality"), QStringLiteral("1080p")).toString();
    if (directQualities.contains(directQuality))
        m_directQuality = directQuality;
    const int directFps = settings.value(QStringLiteral("direct/fps"), 60).toInt();
    if (directFps == 30 || directFps == 60 || directFps == 120)
        m_directFps = directFps;
    m_direct.setVideoPreferences(
        settings.value("direct/quality").toString() == m_directQuality ? m_directQuality : QString(),
        settings.value("direct/fps").toInt() == m_directFps ? m_directFps : 0);
    const QString directAudio =
        settings.value(QStringLiteral("direct/audio"), QStringLiteral("phone")).toString();
    m_direct.setAudioPreference(directAudio);
    m_direct.setAdaptive(settings.value("direct/adaptive", false).toBool());
    m_direct.setHevc(settings.value("direct/hevc", false).toBool());
    m_direct.setSoftwareDecoding(settings.value(QStringLiteral("direct/softwareDecoding"), false).toBool());
    m_direct.setDualScreen(m_dualScreen);
    m_mirror.setQualitySetting(quality);
    m_mirror.setFpsLimit(fps);

    connect(&m_direct, &DirectController::profilesChanged, this, &AppController::profilesChanged);
    connect(&m_direct, &DirectController::audioPreferenceChanged, this, [this] {
        QSettings settings(dataFile(QStringLiteral("settings.ini")), QSettings::IniFormat);
        settings.setValue(QStringLiteral("direct/audio"), m_direct.audioPreference());
        emit directSettingsChanged();
    });
    connect(&m_direct, &DirectController::audioFailed, this, [this](const QString &text) {
        setNotice(text, true);
    });
    connect(&m_direct, &DirectController::message, this, [this](const QString &text) {
        setNotice(text);
    });
    connect(&m_mirror, &MirrorSession::stateChanged, this, [this] {
        m_direct.setLanBusy(m_mirror.busy());
        if (m_mirror.state() != "disconnected")
            m_direct.cancelReconnect();
    });
    connect(&m_mirror, &MirrorSession::notice, this, [this](const QString &text) {
        setNotice(text);
    });
    connect(&m_mirror, &MirrorSession::trustedDeviceRemembered, this,
            [this](const QVariantMap &) { emit profilesChanged(); });
    connect(&m_mirror, &MirrorSession::configChanged, this, [this] {
        QSettings settings(dataFile(QStringLiteral("settings.ini")), QSettings::IniFormat);
        settings.setValue(QStringLiteral("lan/quality"), m_mirror.qualitySetting());
        settings.setValue(QStringLiteral("lan/fps"), m_mirror.fpsLimit());
    });

    auto *presence = new QTimer(this);
    auto update = [this] {
        if (m_shuttingDown)
            return;
        refreshInterfaces();
        m_mirror.setApprovalAllowed(!m_direct.occupied());
        m_mirror.maintainPresence(m_interfaces, !m_direct.occupied());
    };
    connect(presence, &QTimer::timeout, this, update);
    connect(&m_direct, &DirectController::statusChanged, this, [this] {
        m_mirror.setApprovalAllowed(!m_direct.occupied());
    });
    presence->start(2000);
    update();
}

AppController::~AppController()
{
    shutdown();
}

QString AppController::version() const
{
    return QCoreApplication::applicationVersion().isEmpty()
        ? QStringLiteral("0.17.0")
        : QCoreApplication::applicationVersion();
}

QVariantList AppController::profiles() const
{
    QVariantList combined;
    const auto append = [&combined](const QVariantList &records) {
        for (const QVariant &value : records) {
            QVariantMap record = value.toMap();
            const QString mode = record.value(QStringLiteral("mode")).toString();
            QString name = record.value(QStringLiteral("name")).toString().trimmed();
            if (name.isEmpty())
                name = mode == QStringLiteral("lan") ? QStringLiteral("受信手机")
                                                     : QStringLiteral("Android 设备");
            const QString label = QStringLiteral("%1 · %2 · %3")
                                      .arg(name, modeLabel(mode),
                                           record.value(QStringLiteral("id")).toString().right(4));
            QString detail;
            if (mode == QStringLiteral("lan")) {
                detail = QStringLiteral("手机发起附近连接后自动允许");
            } else {
                detail = QStringLiteral("%1 · %2 帧 · %3")
                             .arg(record.value(QStringLiteral("res"), QStringLiteral("1080p")).toString())
                             .arg(record.value(QStringLiteral("fps"), 60).toInt())
                             .arg(record.value(QStringLiteral("audio")).toString() == QStringLiteral("pc")
                                      ? QStringLiteral("首选电脑")
                                      : QStringLiteral("首选手机"));
            }
            record.insert(QStringLiteral("label"), label);
            record.insert(QStringLiteral("modeLabel"), modeLabel(mode));
            record.insert(QStringLiteral("detail"), detail);
            combined.append(record);
        }
    };
    append(m_direct.profiles());
    append(m_lanStore.list());
    return combined;
}

void AppController::refreshInterfaces()
{
    QVariantList next;
    QSet<QString> seen;
    const auto all = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface &networkInterface : all) {
        const auto flags = networkInterface.flags();
        if (!(flags & QNetworkInterface::IsUp) || !(flags & QNetworkInterface::IsRunning)
            || (flags & QNetworkInterface::IsLoopBack))
            continue;
        for (const QNetworkAddressEntry &entry : networkInterface.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol)
                continue;
            bool ok = false;
            const quint32 address = entry.ip().toIPv4Address(&ok);
            const quint32 mask = entry.netmask().toIPv4Address();
            const int prefix = prefixLength(mask);
            if (!ok || !isPrivateIpv4(address) || prefix < 8 || prefix > 30
                || !contiguousMask(mask))
                continue;
            const QString text = uintToIpv4(address);
            if (seen.contains(text))
                continue;
            seen.insert(text);
            const QString name = networkInterface.humanReadableName().isEmpty()
                ? networkInterface.name()
                : networkInterface.humanReadableName();
            next.append(QVariantMap{
                {QStringLiteral("name"), networkInterface.name()},
                {QStringLiteral("label"), QStringLiteral("%1 · %2").arg(name, text)},
                {QStringLiteral("address"), text},
                {QStringLiteral("netmask"), uintToIpv4(mask)},
            });
        }
    }
    std::sort(next.begin(), next.end(), [](const QVariant &left, const QVariant &right) {
        return left.toMap().value(QStringLiteral("label")).toString()
            .localeAwareCompare(right.toMap().value(QStringLiteral("label")).toString()) < 0;
    });
    if (next != m_interfaces) {
        m_interfaces = next;
        emit interfacesChanged();
    }
    if (currentInterface(m_selectedInterface).isEmpty()) {
        const QString replacement = m_interfaces.isEmpty()
            ? QString()
            : m_interfaces.first().toMap().value(QStringLiteral("address")).toString();
        setSelectedInterface(replacement);
    }
}

void AppController::setSelectedInterface(const QString &address)
{
    if (m_selectedInterface == address)
        return;
    m_selectedInterface = address;
    QSettings settings(dataFile(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("lan/interface"), address);
    emit selectedInterfaceChanged();
}

void AppController::setAskBeforeConnect(bool enabled)
{
    if (m_askBeforeConnect == enabled)
        return;
    m_askBeforeConnect = enabled;
    QSettings settings(dataFile("settings.ini"), QSettings::IniFormat);
    settings.setValue("connections/ask", enabled);
    m_mirror.setAskBeforeConnect(enabled);
    m_direct.setAskBeforeConnect(enabled);
    emit connectionPolicyChanged();
}

void AppController::setDualScreen(bool dualScreen)
{
    if (m_dualScreen == dualScreen)
        return;
    m_dualScreen = dualScreen;
    m_direct.setDualScreen(dualScreen);
    QSettings settings(dataFile(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("display/dualScreen"), dualScreen);
    emit dualScreenChanged();
}

void AppController::setDirectQuality(const QString &quality)
{
    static const QStringList choices{
        QStringLiteral("native"), QStringLiteral("4k"), QStringLiteral("2k"),
        QStringLiteral("1080p"), QStringLiteral("720p"),
    };
    if (!choices.contains(quality) || m_directQuality == quality)
        return;
    m_directQuality = quality;
    QSettings settings(dataFile(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("direct/quality"), quality);
    m_direct.setVideoPreferences(quality, settings.contains("direct/fps") ? m_directFps : 0);
    emit directSettingsChanged();
}

void AppController::setDirectFps(int fps)
{
    if ((fps != 30 && fps != 60 && fps != 120) || m_directFps == fps)
        return;
    m_directFps = fps;
    QSettings settings(dataFile(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("direct/fps"), fps);
    m_direct.setVideoPreferences(settings.contains("direct/quality") ? m_directQuality : QString(), fps);
    emit directSettingsChanged();
}

void AppController::setDirectAdaptive(bool enabled)
{
    if (directAdaptive() == enabled || !m_direct.setAdaptive(enabled))
        return;
    QSettings settings(dataFile(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue("direct/adaptive", enabled);
    emit directSettingsChanged();
}

void AppController::setDirectHevc(bool enabled)
{
    if (directHevc() == enabled || !m_direct.setHevc(enabled))
        return;
    QSettings settings(dataFile(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue("direct/hevc", enabled);
    emit directSettingsChanged();
}

void AppController::setDirectSoftwareDecoding(bool enabled)
{
    if (directSoftwareDecoding() == enabled)
        return;
    m_direct.setSoftwareDecoding(enabled);
    QSettings settings(dataFile(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("direct/softwareDecoding"), enabled);
    emit directSettingsChanged();
}

void AppController::setDirectAudio(const QString &audio)
{
    m_direct.setAudioPreference(audio);
}

QVariantMap AppController::currentInterface(const QString &address) const
{
    for (const QVariant &value : m_interfaces) {
        const QVariantMap entry = value.toMap();
        if (entry.value(QStringLiteral("address")).toString() == address)
            return entry;
    }
    return {};
}

void AppController::refresh()
{
    refreshInterfaces();
    m_direct.refreshDevices();
}

bool AppController::startReverse(const QString &address, bool discover)
{
    if (m_direct.occupied() || m_mirror.busy()) {
        setNotice(QStringLiteral("请先结束当前请求或投屏。"), true);
        return false;
    }
    const QVariantMap entry = currentInterface(address);
    if (!entry.isEmpty())
        setSelectedInterface(address);
    QString error;
    const bool started = m_mirror.startReverse(
        entry.value(QStringLiteral("address")).toString(),
        entry.value(QStringLiteral("netmask")).toString(),
        entry.value(QStringLiteral("name")).toString(),
        discover, &error);
    if (!started)
        setNotice(error.isEmpty() ? QStringLiteral("无法开始附近连接。") : error, true);
    return started;
}

bool AppController::connectPhone(const QString &code)
{
    if (m_direct.occupied() || m_mirror.busy()) {
        setNotice(QStringLiteral("请先结束当前请求或投屏。"), true);
        return false;
    }
    QString error;
    const bool started = m_mirror.connectPhoneCode(code.trimmed(), &error);
    if (!started)
        setNotice(error.isEmpty() ? QStringLiteral("配对码格式不正确。") : error, true);
    return started;
}

bool AppController::startDirect(const QVariantMap &options)
{
    if (m_mirror.busy()) {
        setNotice(QStringLiteral("请先停止局域网投屏，再用手机直控。"), true);
        return false;
    }
    const bool started = m_direct.start(options);
    if (!started)
        setNotice(m_direct.error().isEmpty() ? m_direct.notice() : m_direct.error(), true);
    return started;
}

bool AppController::answerNearby(const QString &id, bool allow, bool remember)
{
    const bool answered = m_mirror.answerNearby(id, allow, remember);
    if (!answered)
        setNotice(QStringLiteral("请求已失效，请在手机重新选择这台电脑。"), true);
    return answered;
}

bool AppController::forgetProfile(const QString &id)
{
    const QVariantMap record = m_lanStore.find(id);
    if (!record.isEmpty()) {
        if (!m_lanStore.forget(id))
            return false;
        emit profilesChanged();
        return true;
    }
    return m_direct.forget(id);
}

bool AppController::setProfileAutomatic(const QString &id, bool automatic)
{
    if (!m_lanStore.find(id).isEmpty())
        return true;
    return m_direct.setPreference(id, automatic);
}

bool AppController::connectProfile(const QString &id)
{
    if (!m_lanStore.find(id).isEmpty()) {
        setNotice(QStringLiteral("已选择局域网设备，请开启附近连接。"));
        return false;
    }
    if (m_mirror.busy())
        return false;
    const bool connecting = m_direct.connectSaved(id);
    if (!connecting)
        setNotice(m_direct.error().isEmpty() ? QStringLiteral("未找到匹配且已解锁的设备，请确认调试连接。")
                                             : m_direct.error(), true);
    return connecting;
}

bool AppController::tryAutoConnect()
{
    if (m_shuttingDown || m_direct.running() || m_direct.paused()
        || m_mirror.state() != QStringLiteral("disconnected"))
        return false;
    for (const QVariant &value : profiles()) {
        const QVariantMap profile = value.toMap();
        if (profile.value(QStringLiteral("mode")).toString() != QStringLiteral("lan")
            && profile.value(QStringLiteral("auto")).toBool()) {
            return !m_mirror.busy() && m_direct.connectSaved();
        }
    }
    return false;
}

void AppController::setNotice(const QString &message, bool isError)
{
    if (m_notice == message && m_noticeIsError == isError)
        return;
    m_notice = message;
    m_noticeIsError = isError;
    emit noticeChanged();
}

void AppController::clearNotice()
{
    setNotice({});
}

void AppController::shutdown()
{
    if (m_shuttingDown)
        return;
    m_shuttingDown = true;
    m_mirror.disconnectSession();
    m_direct.close();
}

} // namespace clearphone
