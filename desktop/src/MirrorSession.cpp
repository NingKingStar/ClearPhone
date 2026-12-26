#include "MirrorSession.h"

#include "DeviceStore.h"
#include "VideoDecoder.h"

#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QCryptographicHash>
#include <QDateTime>
#include <QHostAddress>
#include <QHostInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMediaDevices>
#include <QNetworkInterface>
#include <QNetworkProxy>
#include <QRegularExpression>
#include <QRandomGenerator>
#include <QSslCertificate>
#include <QSslError>
#include <QSslKey>
#include <QSslServer>
#include <QSslSocket>
#include <QUdpSocket>

#include <algorithm>
#include <cmath>

extern "C" {
#include <libswresample/swresample.h>
}

namespace clearphone {

namespace {

constexpr quint16 kDiscoveryPort = 47731;
constexpr qint64 kReverseTtlMs = 120000;
constexpr qint64 kResumeWindowMs = 90000;

const QList<QPair<QString, int>> kQualityLevels{
    {QStringLiteral("720p"), 30},
    {QStringLiteral("720p"), 60},
    {QStringLiteral("1080p"), 60},
    {QStringLiteral("2k"), 120},
};

QString normalizedAddress(const QHostAddress &address)
{
    bool ok = false;
    const quint32 ipv4 = address.toIPv4Address(&ok);
    if (ok)
        return uintToIpv4(ipv4);
    return address.toString();
}

QByteArray decodedHex(const QJsonValue &value, qsizetype expectedBytes)
{
    const QString text = value.toString();
    if (text.size() != expectedBytes * 2)
        return {};
    QByteArray bytes = QByteArray::fromHex(text.toLatin1());
    return bytes.size() == expectedBytes ? bytes : QByteArray{};
}

bool interfaceStillPresent(const QString &name, const QString &address, const QString &netmask)
{
    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        if (iface.name() != name || !(iface.flags() & QNetworkInterface::IsUp))
            continue;
        for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
            if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol
                && entry.ip().toString() == address
                && entry.netmask().toString() == netmask) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

MirrorSession::MirrorSession(DeviceStore *trustedStore, QObject *parent)
    : QObject(parent)
    , m_trusted(trustedStore)
{
    qRegisterMetaType<QImage>("QImage");
    qRegisterMetaType<quint32>("quint32");
    m_decoder = new VideoDecoder;
    m_decoder->moveToThread(&m_decoderThread);
    connect(&m_decoderThread, &QThread::finished, m_decoder, &QObject::deleteLater);
    connect(this, &MirrorSession::decodePacket, m_decoder, &VideoDecoder::decodePacket,
            Qt::QueuedConnection);
    connect(this, &MirrorSession::resetDecoder, m_decoder, &VideoDecoder::resetCodec,
            Qt::QueuedConnection);
    connect(m_decoder, &VideoDecoder::frameDecoded, this, &MirrorSession::onFrameDecoded,
            Qt::QueuedConnection);
    connect(m_decoder, &VideoDecoder::decoderError, this, &MirrorSession::onDecoderError,
            Qt::QueuedConnection);
    m_decoderThread.start();

    m_tickTimer.setInterval(700);
    connect(&m_tickTimer, &QTimer::timeout, this, &MirrorSession::tick);
    m_tickTimer.start();

    m_networkTimer.setInterval(2500);
    connect(&m_networkTimer, &QTimer::timeout, this, [this] {
        if (m_sessionMode != QStringLiteral("reverse") || m_interfaceAddress.isEmpty())
            return;
        if (!interfaceStillPresent(m_interfaceName, m_interfaceAddress, m_interfaceNetmask))
            finishSession(QStringLiteral("interface-changed"));
    });

    m_expiryTimer.setSingleShot(true);
    connect(&m_expiryTimer, &QTimer::timeout, this, [this] {
        if (m_connected || m_controlConfirmed)
            return;
        m_expired = true;
        finishSession(QStringLiteral("expired"));
    });
    m_resumeTimer.setSingleShot(true);
    connect(&m_resumeTimer, &QTimer::timeout, this, [this] {
        if (!m_control && m_resumeUntil > 0)
            finishSession(QStringLiteral("resume-expired"));
    });
    m_retryTimer.setSingleShot(true);
    connect(&m_retryTimer, &QTimer::timeout, this, [this] {
        requestVideo();
    });
    m_pingTimer.setInterval(4000);
    connect(&m_pingTimer, &QTimer::timeout, this, [this] {
        if (m_connected && m_control)
            sendControl({{QStringLiteral("type"), QStringLiteral("ping")}});
    });
    m_pingTimer.start();

    m_acceptTimer.setInterval(25);
    connect(&m_acceptTimer, &QTimer::timeout, this, [this] {
        if (m_server && m_server->hasPendingConnections())
            acceptServerConnection();
    });
}

MirrorSession::~MirrorSession()
{
    m_disconnectRequested = true;
    resetInternal();
    m_decoderThread.quit();
    m_decoderThread.wait(3000);
}

QVariantMap MirrorSession::nearbyRequest() const
{
    return m_requestInfo;
}

QString MirrorSession::hintTitle() const
{
    if (m_locked)
        return QStringLiteral("已暂停投屏");
    if (m_grantRequired)
        return QStringLiteral("屏幕共享已结束");
    if (m_recovering)
        return QStringLiteral("正在恢复原连接");
    if (m_connected && !m_videoLive)
        return QStringLiteral("正在接收画面");
    return m_hintTitle;
}

QString MirrorSession::hintText() const
{
    if (m_locked)
        return QStringLiteral("手机锁屏时暂停，解锁后会自动恢复原设备。");
    if (m_grantRequired)
        return QStringLiteral("请在手机重新确认屏幕共享；也可断开后改用手机直控。");
    if (m_recovering)
        return QStringLiteral("手机锁屏期间连接中断，正在等待原设备恢复。");
    return m_hintText;
}

void MirrorSession::setState(const QString &state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged();
}

void MirrorSession::setHint(const QString &title, const QString &text)
{
    if (m_hintTitle == title && m_hintText == text)
        return;
    m_hintTitle = title;
    m_hintText = text;
    emit hintChanged();
}

QByteArray MirrorSession::randomHex(int bytes) const
{
    QByteArray random(bytes, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(random.data()), bytes / 4);
    return random.toHex();
}

void MirrorSession::closeServer()
{
    m_acceptTimer.stop();
    if (m_server) {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
    for (QTcpSocket *socket : std::as_const(m_peers)) {
        socket->disconnect(this);
        socket->abort();
        socket->deleteLater();
    }
    m_peers.clear();
    m_roles.clear();
    m_buffers.clear();
    m_tokens.clear();
    m_requestSocket = nullptr;
    m_grantSocket = nullptr;
    m_invitation.clear();
    m_invitedPeer.clear();
    m_invitedNonce.clear();
    m_passive = false;
    if (!m_phones.isEmpty()) {
        m_phones.clear();
        emit phonesChanged();
    }
}

void MirrorSession::closeDiscovery()
{
    m_discoveryAvailable = false;
    if (m_discovery) {
        m_discovery->close();
        m_discovery->deleteLater();
        m_discovery = nullptr;
    }
    emit discoveryChanged();
}

void MirrorSession::closeControl()
{
    m_controlConfirmed = false;
    m_connected = false;
    QSslSocket *socket = m_control;
    m_control = nullptr;
    if (socket) {
        socket->disconnect(this);
        m_peers.remove(socket);
        m_buffers.remove(socket);
        m_roles.remove(socket);
        socket->abort();
        socket->deleteLater();
    }
}

void MirrorSession::closeVideo()
{
    QSslSocket *socket = m_video;
    m_video = nullptr;
    ++m_decodeGeneration;
    m_videoBinary = false;
    m_waitingVideo = false;
    m_skipPartialMedia = false;
    m_packetParser.clear();
    if (socket) {
        socket->disconnect(this);
        m_peers.remove(socket);
        m_buffers.remove(socket);
        m_roles.remove(socket);
        socket->abort();
        socket->deleteLater();
    }
    m_decoderPending = 0;
    emit resetDecoder();
    if (m_videoLive || !m_frame.isNull()) {
        m_videoLive = false;
        m_frame = QImage();
        emit frameChanged();
        emit videoChanged();
    }
}

void MirrorSession::closeAudio()
{
    if (m_audioSink) {
        m_audioSink->reset();
        m_audioSink->deleteLater();
        m_audioSink = nullptr;
    }
    swr_free(&m_resampler);
    m_audioDevice = nullptr;
    emit audioChanged();
}

void MirrorSession::resetInternal(bool keepConfig)
{
    ++m_revision;
    m_expiryTimer.stop();
    m_resumeTimer.stop();
    m_retryTimer.stop();
    m_networkTimer.stop();
    closeDiscovery();
    closeServer();
    closeControl();
    closeVideo();
    closeAudio();
    m_phoneEndpoint = {};
    m_pin.clear();
    m_expectedToken.clear();
    m_grantToken.clear();
    m_controlToken.clear();
    m_grantPeer.clear();
    m_resumeKey.clear();
    m_originalPeer.clear();
    m_resumeUntil = 0;
    m_recovering = false;
    m_locked = false;
    m_grantRequired = false;
    m_audioAllowed = false;
    m_audioRequested = false;
    m_audioPermissionWarned = false;
    m_touchAllowed = false;
    m_navAllowed = false;
    m_tapAllowed = false;
    m_liveDragAllowed = false;
    m_controlHint.clear();
    m_videoLive = false;
    m_dropForSync = false;
    m_interacting = false;
    m_pingTimer.setInterval(4000);
    m_sessionMode.clear();
    m_pairCode.clear();
    m_expiresAt = 0;
    m_requestInfo.clear();
    m_packetParser.clear();
    m_phoneVideoBuffer.clear();
    m_controlBuffer.clear();
    m_epoch = 0;
    m_sourceWidth = m_sourceHeight = 0;
    m_videoWidth = m_videoHeight = 0;
    m_wireFps = m_displayFps = 0;
    m_wireFrames = m_displayFrames = 0;
    m_decoderPending = 0;
    m_lastPacket = m_lastControl = m_lastFrameAt = 0;
    m_noFrameSince = 0;
    m_frame = QImage();
    if (!keepConfig) {
        m_qualitySetting = QStringLiteral("auto");
        m_fpsLimit = 60;
    }
    m_qualityLevel = 2;
    m_pressure = 0;
    m_stableFrames = 0;
    m_changedAt = 0;
    m_videoRetry = 0;
    m_expired = false;
    m_disconnectRequested = false;
    m_connected = false;
    m_controlConfirmed = false;
    setHint(QStringLiteral("连接手机"),
            QStringLiteral("选择附近连接或粘贴配对码，投屏画面会显示在这里。"));
    setState(QStringLiteral("disconnected"));
    emit pairCodeChanged();
    emit nearbyRequestChanged();
    emit controlStatusChanged();
    emit videoChanged();
    emit frameChanged();
    emit statsChanged();
    emit configChanged();
}

bool MirrorSession::startReverse(const QString &address, const QString &netmask,
                                 const QString &interfaceName, bool discover,
                                 QString *error)
{
    resetInternal();
    m_sessionMode = QStringLiteral("reverse");
    m_interfaceAddress = address;
    m_interfaceNetmask = netmask;
    m_interfaceName = interfaceName;
    m_ipv4Address = ipv4ToUint(address);
    m_ipv4Mask = ipv4ToUint(netmask);
    if (!isPrivateIpv4(m_ipv4Address) || m_ipv4Mask == 0
        || !interfaceStillPresent(interfaceName, address, netmask)) {
        if (error)
            *error = QStringLiteral("请选择当前有效的专用 IPv4 网卡。");
        resetInternal();
        return false;
    }

    return listenReverse(discover, false, error);
}

bool MirrorSession::busy() const
{
    return m_connected || m_state == "waiting" || m_state == "connecting"
        || m_state == "recovering" || !m_requestInfo.isEmpty();
}

void MirrorSession::maintainPresence(const QVariantList &interfaces, bool available)
{
    if (busy())
        return;
    if (m_passive && (!available || interfaces != m_routes || !m_discoveryAvailable))
        resetInternal();
    if (!available || interfaces.isEmpty() || m_server || m_control)
        return;
    m_routes = interfaces;
    m_sessionMode = "reverse";
    listenReverse(true, true, nullptr);
}

QVariantMap MirrorSession::route(const QHostAddress &peer, const QString &local) const
{
    for (const auto &value : m_routes) {
        const auto entry = value.toMap();
        const auto address = entry.value("address").toString();
        if ((local.isEmpty() || local == address)
            && sameSubnet(peer.toIPv4Address(), ipv4ToUint(address),
                          ipv4ToUint(entry.value("netmask").toString())))
            return entry;
    }
    return {};
}

QVariantList MirrorSession::phones() const
{
    QVariantList result;
    for (auto i = m_phones.cbegin(); i != m_phones.cend(); ++i)
        result.append(QVariantMap{{"address", i.key()}, {"label", i->name + " · " + i.key()}});
    return result;
}

bool MirrorSession::invitePhone(const QString &address)
{
    const auto target = m_phones.constFind(address);
    if (!m_discoveryAvailable || !m_approvalAllowed || busy() || target == m_phones.cend()
        || QDateTime::currentMSecsSinceEpoch() - target->seen > 10000)
        return false;
    m_invitedPeer = address;
    m_invitedNonce = target->nonce;
    m_invitation = QString::fromLatin1(randomHex(16));
    m_expiryTimer.start(30000);
    setState("connecting");
    setHint(QStringLiteral("已请求投屏"), QStringLiteral("等待手机回应，请在两端核对确认标识。"));
    return true;
}

bool MirrorSession::listenReverse(bool discover, bool passive, QString *error)
{
    m_passive = passive;
    if (passive) {
        m_interfaceAddress.clear();
        m_interfaceName.clear();
        m_interfaceNetmask.clear();
    }
    const auto address = m_interfaceAddress;
    m_identity = generateCryptoIdentity();
    if (!m_identity.isValid()) {
        if (error)
            *error = QStringLiteral("无法生成本次连接所需的本地 TLS 证书。");
        resetInternal();
        return false;
    }
    setupServerConfiguration();
    m_pin = m_identity.pin.toLatin1();
    m_expectedToken = QByteArray::fromHex(randomHex(20));

    m_server = new QSslServer(this);
    m_server->setSslConfiguration(m_sslConfig);
    m_server->setHandshakeTimeout(4000);
    connect(m_server, &QTcpServer::newConnection, this, &MirrorSession::acceptServerConnection);
    if (!m_server->listen(passive ? QHostAddress(QHostAddress::AnyIPv4) : QHostAddress(address), 0)) {
        if (error)
            *error = QStringLiteral("无法监听所选网卡，请确认该地址仍在使用。");
        resetInternal();
        return false;
    }
    m_acceptTimer.start();
    m_serverPort = m_server->serverPort();
    if (!passive) {
        m_pairCode = QStringLiteral("CP03R|%1|%2|%3|%4")
                         .arg(address)
                         .arg(m_serverPort)
                         .arg(QString::fromLatin1(m_pin))
                         .arg(QString::fromLatin1(m_expectedToken.toHex()));
        m_expiresAt = QDateTime::currentMSecsSinceEpoch() + kReverseTtlMs;
        m_expiryTimer.start(kReverseTtlMs);
        m_networkTimer.start();
        setState(QStringLiteral("waiting"));
        setHint(QStringLiteral("等待手机发现"),
                QStringLiteral("打开手机轻投屏，选择这台电脑；也可展开备用二维码或配对码。"));
        emit pairCodeChanged();
    } else {
        m_expectedToken.clear(); // No QR credential is valid while idle.
    }

    if (discover) {
        m_discovery = new QUdpSocket(this);
        connect(m_discovery, &QUdpSocket::readyRead, this,
                &MirrorSession::onDiscoveryDatagram, Qt::UniqueConnection);
        if (m_discovery->bind(QHostAddress::AnyIPv4, kDiscoveryPort,
                              QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
            m_discoveryAvailable = true;
        } else {
            closeDiscovery();
        }
        emit discoveryChanged();
    }
    return true;
}

void MirrorSession::setupServerConfiguration()
{
    m_sslConfig = QSslConfiguration::defaultConfiguration();
    m_sslConfig.setLocalCertificate(m_identity.certificate);
    m_sslConfig.setPrivateKey(m_identity.privateKey);
    m_sslConfig.setPeerVerifyMode(QSslSocket::VerifyNone);
    m_sslConfig.setProtocol(QSsl::TlsV1_2OrLater);
}

bool MirrorSession::connectPhoneCode(const QString &code, QString *error)
{
    QString parseError;
    const std::optional<PairCode> parsed = parsePhonePairCode(code, &parseError);
    if (!parsed) {
        if (error)
            *error = parseError;
        return false;
    }
    resetInternal();
    m_sessionMode = QStringLiteral("phone");
    m_phoneEndpoint.ip = parsed->ip;
    m_phoneEndpoint.port = parsed->port;
    m_phoneEndpoint.pin = parsed->pin;
    m_phoneEndpoint.token = parsed->token;
    m_pin = parsed->pin;
    m_expectedToken = parsed->token;
    startPhoneControl(m_phoneEndpoint);
    return true;
}

void MirrorSession::startPhoneControl(const PhoneEndpoint &endpoint)
{
    auto *socket = new QSslSocket(this);
    m_control = socket;
    m_roles.insert(socket, Role::Control);
    m_buffers.insert(socket, {});
    m_controlConfirmed = false;
    setState(QStringLiteral("connecting"));
    setHint(QStringLiteral("正在联系手机"), QStringLiteral("正在联系手机端口并完成安全握手。"));
    const int revision = m_revision;
    QSslConfiguration clientConfiguration = QSslConfiguration::defaultConfiguration();
    clientConfiguration.setPeerVerifyMode(QSslSocket::QueryPeer);
    clientConfiguration.setProtocol(QSsl::TlsV1_2OrLater);
    socket->setSslConfiguration(clientConfiguration);
    connect(socket, &QSslSocket::sslErrors, socket,
            [socket](const QList<QSslError> &) { socket->ignoreSslErrors(); });
    connect(socket, &QSslSocket::encrypted, this, [this, socket, endpoint, revision] {
        if (revision != m_revision || m_control != socket)
            return;
        const QByteArray der = socket->peerCertificate().toDer();
        const QString fingerprint =
            QString::fromLatin1(QCryptographicHash::hash(der, QCryptographicHash::Sha256).toHex());
        if (der.isEmpty() || fingerprint != QString::fromLatin1(endpoint.pin)) {
            finishSession(QStringLiteral("pin-mismatch"));
            return;
        }
        socket->write(jsonLine({
            {QStringLiteral("role"), QStringLiteral("control")},
            {QStringLiteral("token"), QString::fromLatin1(endpoint.token)},
        }));
        socket->flush();
    });
    connect(socket, &QSslSocket::readyRead, this, [this, socket] {
        handleSocketBytes(socket, socket->readAll());
    });
    connect(socket, &QSslSocket::errorOccurred, this,
            [this, socket, revision](QAbstractSocket::SocketError) {
        if (revision != m_revision || m_control != socket || m_disconnectRequested)
            return;
        if (socket->isEncrypted()) {
            finishSession(QStringLiteral("tls-closed"));
        } else {
            finishSession(QStringLiteral("tcp-unreachable"));
        }
    });
    connect(socket, &QSslSocket::disconnected, this, [this, socket, revision] {
        if (revision != m_revision || m_control != socket || m_disconnectRequested)
            return;
        if (!m_connected) {
            finishSession(QStringLiteral("pair-denied"));
        } else if (m_sessionMode == QStringLiteral("phone")) {
            finishSession(QStringLiteral("closed"));
        }
    });
    socket->setProxy(QNetworkProxy::NoProxy);
    QTimer::singleShot(6500, this, [this, socket, revision] {
        if (revision != m_revision || m_control != socket || m_connected || m_controlConfirmed)
            return;
        finishSession(QStringLiteral("connect-timeout"));
    });
    socket->connectToHostEncrypted(endpoint.ip, endpoint.port);
}

void MirrorSession::startPhoneVideo()
{
    if (m_sessionMode != QStringLiteral("phone") || !m_connected || paused()) {
        return;
    }
    closeVideo();
    auto *socket = new QSslSocket(this);
    m_video = socket;
    m_roles.insert(socket, Role::Video);
    m_buffers.insert(socket, {});
    m_videoBinary = true;
    m_packetParser.clear();
    m_wireFrames = m_displayFrames = 0;
    m_fpsStamp = QDateTime::currentMSecsSinceEpoch();
    m_lastPacket = m_noFrameSince = m_fpsStamp;
    setHint(QStringLiteral("正在接收画面"), QStringLiteral("安全通道已建立，正在等待第一帧。"));
    emit hintChanged();
    const int revision = m_revision;
    const PhoneEndpoint endpoint = m_phoneEndpoint;
    QSslConfiguration clientConfiguration = QSslConfiguration::defaultConfiguration();
    clientConfiguration.setPeerVerifyMode(QSslSocket::QueryPeer);
    clientConfiguration.setProtocol(QSsl::TlsV1_2OrLater);
    socket->setSslConfiguration(clientConfiguration);
    connect(socket, &QSslSocket::sslErrors, socket,
            [socket](const QList<QSslError> &) { socket->ignoreSslErrors(); });
    connect(socket, &QSslSocket::encrypted, this, [this, socket, endpoint, revision] {
        if (revision != m_revision || m_video != socket)
            return;
        const QByteArray der = socket->peerCertificate().toDer();
        const QString fingerprint =
            QString::fromLatin1(QCryptographicHash::hash(der, QCryptographicHash::Sha256).toHex());
        if (der.isEmpty() || fingerprint != QString::fromLatin1(endpoint.pin)) {
            closeVideo();
            requestVideoRetry();
            return;
        }
        socket->write(jsonLine({
            {QStringLiteral("role"), QStringLiteral("video")},
            {QStringLiteral("token"), QString::fromLatin1(endpoint.token)},
        }));
        socket->flush();
    });
    connect(socket, &QSslSocket::readyRead, this, [this, socket] {
        handleSocketBytes(socket, socket->readAll());
    });
    connect(socket, &QSslSocket::errorOccurred, this,
            [this, socket, revision](QAbstractSocket::SocketError) {
        if (revision != m_revision || m_video != socket)
            return;
        closeVideo();
        if (m_connected && !paused())
            requestVideoRetry();
    });
    connect(socket, &QSslSocket::disconnected, this, [this, socket, revision] {
        if (revision != m_revision || m_video != socket)
            return;
        closeVideo();
        if (m_connected && !paused())
            requestVideoRetry();
    });
    socket->setProxy(QNetworkProxy::NoProxy);
    socket->connectToHostEncrypted(endpoint.ip, endpoint.port);
}

void MirrorSession::acceptServerConnection()
{
    while (m_server && m_server->hasPendingConnections()) {
        auto *socket = qobject_cast<QSslSocket *>(m_server->nextPendingConnection());
        if (!socket)
            continue;
        if (m_peers.size() >= 6 || !localPeer(socket->peerAddress())
            || (m_passive && route(socket->peerAddress(), normalizedAddress(socket->localAddress())).isEmpty())) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        m_peers.insert(socket);
        m_roles.insert(socket, Role::Unknown);
        m_buffers.insert(socket, {});
        connect(socket, &QSslSocket::readyRead, this, [this, socket] {
            handleSocketBytes(socket, socket->readAll());
        });
        connect(socket, &QSslSocket::disconnected, this,
                [this, socket] {
            m_peers.remove(socket);
            m_buffers.remove(socket);
            m_roles.remove(socket);
            if (socket == m_requestSocket || socket == m_grantSocket)
                finishSession("pair-denied");
            socket->deleteLater();
        });
        QTimer::singleShot(5000, socket, [this, socket] {
            if (m_roles.value(socket) == Role::Unknown)
                socket->abort();
        });
        connect(socket, &QSslSocket::errorOccurred, this,
                [socket](QAbstractSocket::SocketError) { socket->abort(); });
        if (socket->bytesAvailable() > 0)
            handleSocketBytes(socket, socket->readAll());
    }
}

void MirrorSession::handleSocketBytes(QTcpSocket *socket, const QByteArray &data)
{
    if (!socket || !m_roles.contains(socket))
        return;
    m_buffers[socket].append(data);
    while (m_roles.contains(socket)) {
        const Role role = m_roles.value(socket);
        if (role == Role::Video) {
            const QByteArray videoData = m_buffers.take(socket);
            if (!videoData.isEmpty())
                onVideoReady(socket, videoData);
            return;
        }
        QByteArray &buffer = m_buffers[socket];
        const qsizetype newline = buffer.indexOf('\n');
        if (newline < 0) {
            if (buffer.size() > 49152)
                socket->abort();
            return;
        }
        if (newline > 4096) {
            socket->abort();
            return;
        }
        const QByteArray line = buffer.left(newline).trimmed();
        buffer.remove(0, newline + 1);
        if (line.isEmpty())
            continue;
        bool ok = false;
        const QJsonObject message = parseJsonObject(line, &ok);
        if (!ok) {
            if (role == Role::Unknown)
                socket->abort();
            continue;
        }
        if (role == Role::Unknown) {
            auto *sslSocket = qobject_cast<QSslSocket *>(socket);
            if (!sslSocket || !handleAuthLine(sslSocket, message)) {
                socket->abort();
                return;
            }
            continue;
        }
        if (role == Role::Control)
            onLine(socket, message);
    }
}

bool MirrorSession::handleAuthLine(QSslSocket *socket, const QJsonObject &message)
{
    const QString role = message.value(QStringLiteral("role")).toString();
    if (role == QStringLiteral("discover")) {
        acceptDiscovery(socket, message);
        return true;
    }
    const QByteArray provided = decodedHex(message.value(QStringLiteral("token")), 20);
    if (provided.isEmpty())
        return false;
    if (role == QStringLiteral("control")) {
        if (m_requestSocket || (!m_invitation.isEmpty() && m_grantToken.isEmpty()))
            return false;
        const bool valid = m_grantToken.size() == 20
            ? (normalizedAddress(socket->peerAddress()) == m_grantPeer
               && constantTimeEquals(provided, m_grantToken))
            : constantTimeEquals(provided, m_expectedToken);
        if (!valid)
            return false;
        acceptControl(socket, provided, message);
        return true;
    }
    if (role == QStringLiteral("video")) {
        if (!m_connected || !m_control || m_control->peerAddress() != socket->peerAddress()
            || !constantTimeEquals(provided, m_controlToken) || !m_waitingVideo) {
            return false;
        }
        acceptVideo(socket);
        return true;
    }
    return false;
}

void MirrorSession::acceptControl(QSslSocket *socket, const QByteArray &token,
                                  const QJsonObject &message)
{
    const QString peer = normalizedAddress(socket->peerAddress());
    const QByteArray proof = decodedHex(message.value(QStringLiteral("resume")), 20);
    if (m_control || m_resumeUntil > 0) {
        if (m_control || !m_recovering || proof.isEmpty() || m_originalPeer != peer
            || !constantTimeEquals(m_resumeKey, proof)
            || QDateTime::currentMSecsSinceEpoch() > m_resumeUntil) {
            socket->abort();
            return;
        }
        closeVideo();
        m_expiryTimer.start(10000);
        m_resumeUntil = 0;
        m_resumeTimer.stop();
    } else if (!proof.isEmpty()) {
        m_resumeKey = proof;
        m_originalPeer = peer;
    }

    if (m_grantSocket) {
        auto *held = m_grantSocket.data();
        m_grantSocket = nullptr;
        held->disconnectFromHost();
    }
    m_control = socket;
    m_controlToken = token;
    m_roles.insert(socket, Role::Control);
    m_controlConfirmed = false;
    m_connected = false;
    m_lastControl = QDateTime::currentMSecsSinceEpoch();
    setState(QStringLiteral("connecting"));
    socket->write(jsonLine({{QStringLiteral("event"), QStringLiteral("accepted")}}));
    socket->flush();
    connect(socket, &QSslSocket::disconnected, this, [this, socket] {
        if (m_control != socket || m_disconnectRequested)
            return;
        m_control = nullptr;
        m_buffers.remove(socket);
        m_roles.remove(socket);
        if (m_connected && m_sessionMode == QStringLiteral("reverse")
            && !m_resumeKey.isEmpty() && paused()) {
            closeVideo();
            m_connected = false;
            m_recovering = true;
            m_resumeUntil = QDateTime::currentMSecsSinceEpoch() + kResumeWindowMs;
            m_resumeTimer.start(kResumeWindowMs);
            setState(QStringLiteral("recovering"));
            emit controlStatusChanged();
            setHint(hintTitle(), hintText());
            emit hintChanged();
        } else {
            finishSession(QStringLiteral("closed"));
        }
    });
}

void MirrorSession::acceptVideo(QSslSocket *socket)
{
    m_retryTimer.stop();
    m_video = socket;
    m_roles.insert(socket, Role::Video);
    m_waitingVideo = false;
    m_videoBinary = true;
    m_packetParser.clear();
    m_wireFrames = m_displayFrames = 0;
    m_fpsStamp = QDateTime::currentMSecsSinceEpoch();
    m_lastPacket = m_noFrameSince = m_fpsStamp;
    m_videoRetry = 0;
    socket->write(jsonLine({{QStringLiteral("event"), QStringLiteral("accepted")}}));
    socket->flush();
    connect(socket, &QSslSocket::disconnected, this, [this, socket] {
        if (m_video != socket)
            return;
        closeVideo();
        if (m_connected && !paused())
            requestVideoRetry();
    });
    connect(socket, &QSslSocket::errorOccurred, this,
            [this, socket](QAbstractSocket::SocketError) {
        if (m_video != socket)
            return;
        closeVideo();
        if (m_connected && !paused())
            requestVideoRetry();
    });
    setHint(QStringLiteral("正在接收画面"), QStringLiteral("安全通道已建立，正在等待第一帧。"));
    emit hintChanged();
}

void MirrorSession::acceptDiscovery(QSslSocket *socket, const QJsonObject &message)
{
    const auto reject = [socket](const QByteArray &line = QByteArrayLiteral("{\"event\":\"rejected\"}\n")) {
        socket->write(line);
        socket->flush();
        socket->disconnectFromHost();
    };
    static const QRegularExpression idPattern(QStringLiteral("^[a-f0-9]{32}$"));
    const QString id = message.value(QStringLiteral("id")).toString();
    const QString name = message.value(QStringLiteral("name")).toString();
    const QString peer = normalizedAddress(socket->peerAddress());
    const auto invite = message.value("invite").toString();
    // Both users may tap before the next UDP reply. Coalesce only the same
    // foreground presence. Approval and identity checks still run below.
    const bool crossed = !m_invitation.isEmpty() && invite.isEmpty() && message.value("hold").toBool()
        && message.value("presence").toString() == m_invitedNonce;
    if ((!m_invitation.isEmpty() && m_invitedPeer != peer)
        || (!crossed && invite != m_invitation)
        || !m_discoveryAvailable || !m_approvalAllowed || m_control || !m_requestInfo.isEmpty()
        || m_grantToken.size() == 20 || !idPattern.match(id).hasMatch()
        || name.isEmpty() || name.size() > 64) {
        reject();
        return;
    }
    const QString fingerprint = verifyNearbyIdentity(
        message.value(QStringLiteral("identity")).toString(),
        message.value(QStringLiteral("signature")).toString(), m_pin, id);
    if (m_passive) {
        const auto link = route(socket->peerAddress(), normalizedAddress(socket->localAddress()));
        if (link.isEmpty()) {
            reject();
            return;
        }
        m_interfaceAddress = link.value("address").toString();
        m_interfaceName = link.value("name").toString();
        m_interfaceNetmask = link.value("netmask").toString();
        m_ipv4Address = ipv4ToUint(m_interfaceAddress);
        m_ipv4Mask = ipv4ToUint(m_interfaceNetmask);
        m_networkTimer.start();
        m_expiryTimer.start(30000);
        setState("connecting");
    }
    m_roles.insert(socket, Role::Discover);
    m_requestSocket = socket;
    const QVariantMap request{
        {QStringLiteral("id"), id},
        {QStringLiteral("name"), cleanDeviceName(name)},
        {QStringLiteral("peer"), normalizedAddress(socket->peerAddress())},
        {QStringLiteral("check"), nearbyCheck(m_pin, id)},
        {QStringLiteral("identity"), fingerprint},
        {QStringLiteral("canRemember"), !fingerprint.isEmpty()},
        {"hold", message.value("hold").toBool()},
    };
    if (!fingerprint.isEmpty() && m_trusted && !m_trusted->find(fingerprint).isEmpty()
        && (!m_askBeforeConnect || !m_invitation.isEmpty()) && m_approvalAllowed) {
        m_requestInfo = request;
        answerNearby(id, true, false);
        return;
    }
    m_requestInfo = request;
    emit nearbyRequestChanged();
    const int revision = m_revision;
    QTimer::singleShot(30000, this, [this, id, revision] {
        if (revision == m_revision && m_requestInfo.value(QStringLiteral("id")).toString() == id)
            answerNearby(id, false, false);
    });
}

bool MirrorSession::answerNearby(const QString &id, bool allow, bool remember)
{
    if (id.isEmpty() || m_requestInfo.value(QStringLiteral("id")).toString() != id
        || !m_requestSocket || m_requestSocket->state() != QAbstractSocket::ConnectedState)
        return false;
    QSslSocket *socket = m_requestSocket;
    m_requestSocket = nullptr;
    const QVariantMap request = m_requestInfo;
    m_requestInfo.clear();
    emit nearbyRequestChanged();
    if (!allow) {
        socket->write("{\"event\":\"rejected\"}\n");
        socket->flush();
        socket->disconnectFromHost();
        finishSession("disconnected");
        return true;
    }
    const QString identity = request.value(QStringLiteral("identity")).toString();
    if (remember && !identity.isEmpty() && m_trusted) {
        const QVariantMap record{
            {QStringLiteral("id"), identity},
            {QStringLiteral("mode"), QStringLiteral("lan")},
            {QStringLiteral("name"), request.value(QStringLiteral("name")).toString()},
        };
        if (!m_trusted->remember(record)) {
            socket->write("{\"event\":\"rejected\"}\n");
            socket->flush();
            socket->disconnectFromHost();
            finishSession("disconnected");
            return false;
        }
        emit trustedDeviceRemembered(record);
    }
    m_passive = false;
    setState("connecting");
    m_expiryTimer.start(45000);
    const bool hold = request.value("hold").toBool();
    if (hold)
        m_grantSocket = socket;
    m_grantToken = QByteArray::fromHex(randomHex(20));
    m_grantPeer = request.value(QStringLiteral("peer")).toString();
    QJsonObject approval{
        {QStringLiteral("event"), QStringLiteral("approved")},
        {"hold", hold},
        {QStringLiteral("token"), QString::fromLatin1(m_grantToken.toHex())},
    };
    if (hold && !identity.isEmpty() && m_trusted && !m_trusted->find(identity).isEmpty()) {
        const auto proof = signComputerOffer(m_computerKeyFile, m_pin, id);
        if (!proof.signature.isEmpty()) {
            approval.insert("pcKey", QString::fromLatin1(proof.publicKey.toBase64()));
            approval.insert("pcSig", QString::fromLatin1(proof.signature.toBase64()));
        }
    }
    socket->write(jsonLine(approval));
    socket->flush();
    if (!hold)
        socket->disconnectFromHost();
    closeDiscovery();
    return true;
}

void MirrorSession::onDiscoveryDatagram()
{
    if (!m_discovery || !m_discoveryAvailable)
        return;
    static const QRegularExpression pattern(QStringLiteral("^CP-DISCOVER-1\\|([a-f0-9]{32})$"));
    static const QRegularExpression presence(QStringLiteral("^CP-PHONE-1\\|([a-f0-9]{32})\\|([a-f0-9]{32})\\|(.{1,64})$"));
    while (m_discovery && m_discovery->hasPendingDatagrams()) {
        QByteArray data;
        data.resize(static_cast<qsizetype>(m_discovery->pendingDatagramSize()));
        QHostAddress peer;
        quint16 port = 0;
        if (m_discovery->readDatagram(data.data(), data.size(), &peer, &port) < 0)
            continue;
        const auto remote = normalizedAddress(peer);
        QString address = m_interfaceAddress;
        if (m_passive) {
            // Pick the actual reply route, including when two adapters share a subnet.
            QUdpSocket replyRoute;
            replyRoute.setProxy(QNetworkProxy::NoProxy);
            replyRoute.connectToHost(peer, port);
            address = route(peer, normalizedAddress(replyRoute.localAddress())).value("address").toString();
        }
        if (m_control || !m_grantToken.isEmpty() || !m_approvalAllowed || !localPeer(peer) || address.isEmpty()
            || data.size() > 384 || m_requestSocket || (!m_invitedPeer.isEmpty() && remote != m_invitedPeer))
            continue;
        auto match = pattern.match(QString::fromLatin1(data));
        QString invitation;
        if (!match.hasMatch()) {
            match = presence.match(QString::fromUtf8(data));
            if (!match.hasMatch() || (!m_phones.contains(remote) && m_phones.size() >= 32))
                continue;
            const auto name = cleanDeviceName(match.captured(3));
            const auto nonce = match.captured(2);
            const bool changed = !m_phones.contains(remote) || m_phones.value(remote).name != name;
            m_phones.insert(remote, {name, nonce, QDateTime::currentMSecsSinceEpoch()});
            if (changed)
                emit phonesChanged();
            if (nonce == m_invitedNonce)
                invitation = m_invitation;
        }
        const QJsonObject offer{
            {QStringLiteral("type"), QStringLiteral("CP-OFFER-1")},
            {QStringLiteral("nonce"), match.captured(1)},
            {"invite", invitation},
            {QStringLiteral("name"), cleanDeviceName(QHostInfo::localHostName())},
            {QStringLiteral("address"), address},
            {QStringLiteral("port"), m_serverPort},
            {QStringLiteral("pin"), QString::fromLatin1(m_pin)},
        };
        const QByteArray response = QJsonDocument(offer).toJson(QJsonDocument::Compact);
        m_discovery->writeDatagram(response, peer, port);
    }
}

bool MirrorSession::localPeer(const QHostAddress &address) const
{
    bool ok = false;
    const quint32 ipv4 = address.toIPv4Address(&ok);
    return ok && isPrivateIpv4(ipv4)
        && (m_passive ? !route(address).isEmpty() : sameSubnet(ipv4, m_ipv4Address, m_ipv4Mask));
}

void MirrorSession::onLine(QTcpSocket *socket, const QJsonObject &message)
{
    if (socket != m_control)
        return;
    m_lastControl = QDateTime::currentMSecsSinceEpoch();
    const QString event = message.value(QStringLiteral("event")).toString();
    if (event == "ended") {
        finishSession("closed");
        return;
    }
    if (event == QStringLiteral("rejected")) {
        finishSession(QStringLiteral("pair-denied"));
        return;
    }
    if (event == QStringLiteral("connected")) {
        m_controlConfirmed = true;
        m_connected = true;
        m_recovering = false;
        m_resumeUntil = 0;
        m_resumeTimer.stop();
        m_expiryTimer.stop();
        closeDiscovery();
        applyControlStatus(message);
        setState(QStringLiteral("connected"));
        setHint(QStringLiteral("正在接收画面"), QStringLiteral("安全连接已建立，正在等待第一帧。"));
        emit hintChanged();
        emit controlStatusChanged();
        sendConfigNow();
        if (m_sessionMode == QStringLiteral("reverse")) {
            requestVideo();
        } else if (m_sessionMode == QStringLiteral("phone")) {
            startPhoneVideo();
        }
        return;
    }
    if (event == QStringLiteral("status") || event == QStringLiteral("notice")) {
        applyControlStatus(message);
        const QString text = message.value(QStringLiteral("message")).toString();
        if (!text.isEmpty() && event == QStringLiteral("notice"))
            emit notice(text);
        return;
    }
    if (event == QStringLiteral("keepalive")) {
        applyControlStatus(message);
        return;
    }
}

void MirrorSession::applyControlStatus(const QJsonObject &message)
{
    const bool wasPaused = paused();
    if (message.contains(QStringLiteral("audioAllowed")))
        m_audioAllowed = message.value(QStringLiteral("audioAllowed")).toBool();
    if (message.contains(QStringLiteral("touch")))
        m_touchAllowed = message.value(QStringLiteral("touch")).toBool();
    if (message.contains(QStringLiteral("nav")))
        m_navAllowed = message.value(QStringLiteral("nav")).toBool();
    if (message.contains(QStringLiteral("tap")))
        m_tapAllowed = message.value(QStringLiteral("tap")).toBool();
    if (message.contains(QStringLiteral("liveDrag")))
        m_liveDragAllowed = message.value(QStringLiteral("liveDrag")).toBool();
    if (message.contains(QStringLiteral("touchSlopPx")))
        m_touchSlop = std::clamp(message.value(QStringLiteral("touchSlopPx")).toInt(8), 1, 96);
    if (message.contains(QStringLiteral("longPressMs")))
        m_longPressMs = std::clamp(message.value(QStringLiteral("longPressMs")).toInt(450), 200, 2000);
    if (message.contains(QStringLiteral("locked")))
        m_locked = message.value(QStringLiteral("locked")).toBool();
    if (message.contains(QStringLiteral("grantRequired")))
        m_grantRequired = message.value(QStringLiteral("grantRequired")).toBool();
    if (message.contains(QStringLiteral("controlMessage")))
        m_controlHint = message.value(QStringLiteral("controlMessage")).toString();
    if (m_locked || m_grantRequired) {
        m_touchAllowed = m_navAllowed = false;
    }
    const bool nowPaused = paused();
    if (wasPaused != nowPaused)
        applyPauseState(wasPaused);
    if (!m_audioAllowed && m_audioRequested) {
        m_audioRequested = false;
        closeAudio();
        emit notice(QStringLiteral("手机未允许共享媒体声音，电脑播放已停止。"));
    }
    const bool fullyReady = m_touchAllowed && m_navAllowed;
    const int pingInterval = fullyReady ? 4000 : 900;
    if (m_pingTimer.interval() != pingInterval || !m_pingTimer.isActive())
        m_pingTimer.start(pingInterval);
    emit controlStatusChanged();
}

void MirrorSession::applyPauseState(bool wasPaused)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (paused()) {
        ++m_decodeGeneration;
        closeAudio();
        // The TLS video stream remains framed across lock and resume.
        // Clearing an incomplete packet would misalign the next length.
        m_dropForSync = true;
        m_decoderPending = 0;
        m_lastPacket = m_noFrameSince = now;
        emit resetDecoder();
        m_videoLive = false;
        m_frame = QImage();
        emit frameChanged();
        emit videoChanged();
        sendTouch({{QStringLiteral("kind"), QStringLiteral("cancel")}});
        setHint(hintTitle(), hintText());
        emit hintChanged();
        return;
    }
    m_skipPartialMedia = m_packetParser.bufferedBytes() > 0;
    m_lastPacket = m_noFrameSince = now;
    m_videoRetry = 0;
    setHint(QStringLiteral("正在接收画面"), QStringLiteral("已恢复连接，正在等待新关键帧。"));
    emit hintChanged();
    sendSync();
    sendConfigNow();
    if (!m_video)
        requestVideoRetry();
}

void MirrorSession::onVideoReady(QTcpSocket *socket, const QByteArray &data)
{
    if (socket != m_video)
        return;
    m_lastPacket = QDateTime::currentMSecsSinceEpoch();
    try {
        const std::vector<Packet> packets = m_packetParser.feed(data);
        for (const Packet &packet : packets) {
            // A fresh descriptor may beat the resume event on the separate
            // control socket. Never play media that started during the pause.
            const bool partial = m_skipPartialMedia;
            m_skipPartialMedia = false;
            if (packet.kind == 0 || (!partial && !paused()))
                processPacket(packet);
        }
    } catch (...) {
        closeVideo();
        requestVideoRetry();
    }
}

void MirrorSession::processPacket(const Packet &packet)
{
    if (packet.kind == 4) {
        if (m_audioRequested && m_audioAllowed && m_epoch != 0 && packet.epoch == m_epoch) {
            if (!m_audioSink)
                startAudioSink();
            if (m_audioDevice && m_resampler) {
                const auto *src = reinterpret_cast<const uint8_t *>(packet.payload.constData());
                const int samples = int(packet.payload.size() / 2);
                const int capacity = swr_get_out_samples(m_resampler, samples);
                if (capacity <= 0 || capacity > 48000)
                    return;
                QByteArray buffer(capacity * 8, Qt::Uninitialized);
                auto *dst = reinterpret_cast<uint8_t *>(buffer.data());
                const int frames = swr_convert(m_resampler, &dst, capacity, &src, samples);
                if (frames > 0)
                    m_audioDevice->write(buffer.constData(), frames * 8);
            } else if (m_audioDevice) {
                m_audioDevice->write(packet.payload);
            }
        }
        return;
    }
    if (packet.kind == 0) {
        bool ok = false;
        const QJsonObject descriptor = parseJsonObject(packet.payload, &ok);
        if (!ok)
            return;
        const int sourceWidth = descriptor.value(QStringLiteral("sourceW")).toInt();
        const int sourceHeight = descriptor.value(QStringLiteral("sourceH")).toInt();
        const int width = descriptor.value(QStringLiteral("width")).toInt();
        const int height = descriptor.value(QStringLiteral("height")).toInt();
        if (sourceWidth <= 0 || sourceHeight <= 0 || width <= 0 || height <= 0
            || sourceWidth > 8192 || sourceHeight > 8192 || width > 8192 || height > 8192) {
            return;
        }
        const bool sameGeometry = m_epoch == packet.epoch && m_sourceWidth == sourceWidth
            && m_sourceHeight == sourceHeight && m_videoWidth == width && m_videoHeight == height;
        if (sameGeometry)
            return;
        ++m_decodeGeneration;
        m_epoch = packet.epoch;
        m_sourceWidth = sourceWidth;
        m_sourceHeight = sourceHeight;
        m_videoWidth = width;
        m_videoHeight = height;
        m_decoderPending = 0;
        m_dropForSync = paused();
        emit resetDecoder();
        m_wireFrames = m_displayFrames = 0;
        m_fpsStamp = QDateTime::currentMSecsSinceEpoch();
        m_noFrameSince = m_fpsStamp;
        m_videoLive = false;
        emit videoChanged();
        if (paused())
            return;
        setHint(QStringLiteral("正在接收画面"), QStringLiteral("编码器已就绪，正在等待第一帧。"));
        emit hintChanged();
        sendSync();
        sendConfigNow();
        return;
    }
    if (m_epoch == 0 || packet.epoch != m_epoch || (packet.kind != 1 && packet.kind != 2))
        return;
    if (packet.kind == 2 && m_dropForSync)
        return;
    if (packet.kind == 1 && m_dropForSync) {
        m_dropForSync = false;
        m_decoderPending = 0;
        emit resetDecoder();
    }
    if (packet.kind == 2 && m_decoderPending > 3) {
        m_pressure += 2;
        m_dropForSync = true;
        m_decoderPending = 0;
        emit resetDecoder();
        sendSync();
        return;
    }
    ++m_wireFrames;
    ++m_decoderPending;
    emit decodePacket(packet.payload, static_cast<qint64>(packet.pts), m_decodeGeneration,
                      packet.kind == 1);
}

void MirrorSession::onFrameDecoded(const QImage &image, quint32 epoch, qint64 pts)
{
    Q_UNUSED(pts);
    if (epoch != m_decodeGeneration || !m_connected || paused())
        return;
    m_decoderPending = std::max(0, m_decoderPending - 1);
    m_frame = image;
    ++m_displayFrames;
    m_lastFrameAt = QDateTime::currentMSecsSinceEpoch();
    if (!m_videoLive) {
        m_videoLive = true;
        m_videoRetry = 0;
        setHint({}, {});
        emit videoChanged();
        const int revision = m_revision;
        sendControl({{QStringLiteral("type"), QStringLiteral("ping")}});
        for (const int delay : {220, 900}) {
            QTimer::singleShot(delay, this, [this, revision] {
                if (revision == m_revision && m_connected && !paused() && m_videoLive
                    && (!m_touchAllowed || !m_navAllowed)) {
                    sendControl({{QStringLiteral("type"), QStringLiteral("ping")}});
                }
            });
        }
    }
    emit frameChanged();
}

void MirrorSession::onDecoderError(const QString &message, quint32 epoch)
{
    if (epoch != m_decodeGeneration)
        return;
    m_decoderPending = 0;
    m_dropForSync = true;
    if (m_connected && !paused()) {
        emit notice(message);
        sendSync();
    }
}

void MirrorSession::startAudioSink()
{
    const QAudioDevice device = QMediaDevices::defaultAudioOutput();
    if (device.isNull()) {
        emit notice(QStringLiteral("没有可用的电脑音频输出设备。"));
        m_audioRequested = false;
        emit audioChanged();
        return;
    }
    QAudioFormat format;
    format.setSampleRate(24000);
    format.setChannelCount(1);
    format.setSampleFormat(QAudioFormat::Int16);
    if (!device.isFormatSupported(format)) {
        // WASAPI endpoints can reject 24 kHz mono. Use the same output
        // format as the native player without changing the LAN wire format.
        format.setChannelCount(2);
        format.setSampleRate(48000);
        format.setSampleFormat(QAudioFormat::Float);
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        AVChannelLayout mono = AV_CHANNEL_LAYOUT_MONO;
        if (!device.isFormatSupported(format)
            || swr_alloc_set_opts2(&m_resampler, &stereo, AV_SAMPLE_FMT_FLT, 48000,
                                   &mono, AV_SAMPLE_FMT_S16, 24000, 0, nullptr) < 0
            || swr_init(m_resampler) < 0) {
            m_audioRequested = false;
            closeAudio();
            emit notice(QStringLiteral("当前音频设备不支持手机声音格式。"));
            return;
        }
    }
    m_audioSink = new QAudioSink(device, format, this);
    m_audioSink->setBufferSize(format.bytesForDuration(80000));
    m_audioDevice = m_audioSink->start();
    if (!m_audioDevice) {
        m_audioRequested = false;
        closeAudio();
        emit notice(QStringLiteral("无法启动电脑声音输出。"));
        return;
    }
    emit audioChanged();
}

void MirrorSession::setAudioEnabled(bool enabled)
{
    if (enabled && !m_audioAllowed) {
        emit notice(QStringLiteral("请先在手机共享页允许本次共享媒体声音。"));
        return;
    }
    if (enabled == m_audioRequested)
        return;
    m_audioRequested = enabled;
    if (enabled) {
        startAudioSink();
        if (!m_audioRequested)
            return;
        sendControl({{QStringLiteral("type"), QStringLiteral("audio")},
                     {QStringLiteral("enabled"), true}});
    } else {
        closeAudio();
        sendControl({{QStringLiteral("type"), QStringLiteral("audio")},
                     {QStringLiteral("enabled"), false}});
    }
}

void MirrorSession::sendControl(const QJsonObject &message)
{
    if (!m_control || m_control->state() != QAbstractSocket::ConnectedState)
        return;
    m_control->write(jsonLine(message));
    m_control->flush();
}

void MirrorSession::sendSync()
{
    if (m_connected)
        sendControl({{QStringLiteral("type"), QStringLiteral("sync")}});
}

void MirrorSession::sendConfigNow()
{
    if (!m_connected)
        return;
    QString quality = m_qualitySetting;
    int fps = m_fpsLimit;
    if (m_qualitySetting == QStringLiteral("auto")) {
        const int level = std::clamp(m_qualityLevel, 0, int(kQualityLevels.size()) - 1);
        quality = kQualityLevels.at(level).first;
        fps = std::min(m_fpsLimit, kQualityLevels.at(level).second);
    }
    m_changedAt = QDateTime::currentMSecsSinceEpoch();
    sendControl({{QStringLiteral("type"), QStringLiteral("config")},
                 {QStringLiteral("quality"), quality},
                 {QStringLiteral("fps"), fps}});
}

void MirrorSession::setQualitySetting(const QString &setting)
{
    static const QStringList allowed{
        QStringLiteral("auto"), QStringLiteral("native"), QStringLiteral("4k"),
        QStringLiteral("2k"), QStringLiteral("1080p"), QStringLiteral("720p"),
    };
    if (!allowed.contains(setting) || m_qualitySetting == setting)
        return;
    m_qualitySetting = setting;
    m_qualityLevel = 2;
    m_pressure = m_stableFrames = 0;
    emit configChanged();
    sendConfigNow();
}

void MirrorSession::setFpsLimit(int limit)
{
    if ((limit != 30 && limit != 60 && limit != 120) || m_fpsLimit == limit)
        return;
    m_fpsLimit = limit;
    m_qualityLevel = std::min(m_qualityLevel, 2);
    emit configChanged();
    sendConfigNow();
}

void MirrorSession::sendNav(const QString &action)
{
    if (!m_connected || paused() || !m_videoLive
        || !m_navAllowed
        || (action != QStringLiteral("back") && action != QStringLiteral("home")
            && action != QStringLiteral("recents"))) {
        return;
    }
    sendControl({{QStringLiteral("type"), QStringLiteral("nav")},
                 {QStringLiteral("action"), action},
                 {QStringLiteral("epoch"), static_cast<qint64>(m_epoch)}});
}

void MirrorSession::sendTouch(const QJsonObject &event)
{
    const QString kind = event.value(QStringLiteral("kind")).toString();
    static const QStringList allowed{
        QStringLiteral("down"), QStringLiteral("tap"), QStringLiteral("drag-start"),
        QStringLiteral("hold-start"), QStringLiteral("move"), QStringLiteral("up"),
        QStringLiteral("keep"), QStringLiteral("cancel"),
    };
    if (!allowed.contains(kind) || !m_control)
        return;
    if (kind == QStringLiteral("cancel")) {
        sendControl({{QStringLiteral("type"), QStringLiteral("touch")},
                     {QStringLiteral("kind"), kind},
                     {QStringLiteral("epoch"), static_cast<qint64>(m_epoch)},
                     {QStringLiteral("x"), 0},
                     {QStringLiteral("y"), 0}});
        return;
    }
    if (!m_connected || paused() || !m_videoLive || m_epoch == 0)
        return;
    if (!m_touchAllowed)
        return;
    if (kind == QStringLiteral("tap") && !m_tapAllowed)
        return;
    if (kind != QStringLiteral("tap") && !m_liveDragAllowed)
        return;
    const auto coordinate = [&](const QString &key) {
        const double value = event.value(key).toDouble(-1);
        return std::isfinite(value) && value >= 0.0 && value <= 1.0;
    };
    if (!coordinate(QStringLiteral("x")) || !coordinate(QStringLiteral("y"))
        || (kind == QStringLiteral("drag-start")
            && (!coordinate(QStringLiteral("fromX")) || !coordinate(QStringLiteral("fromY"))))) {
        return;
    }
    QJsonObject message = event;
    message.insert(QStringLiteral("type"), QStringLiteral("touch"));
    message.insert(QStringLiteral("kind"), kind);
    message.insert(QStringLiteral("epoch"), static_cast<qint64>(m_epoch));
    if (kind == QStringLiteral("down"))
        message.insert(QStringLiteral("lease"), true);
    sendControl(message);
}

void MirrorSession::refreshControlStatus()
{
    if (m_connected && m_control)
        sendControl({{QStringLiteral("type"), QStringLiteral("ping")}});
}

void MirrorSession::setInteracting(bool interacting)
{
    m_interacting = interacting;
}

void MirrorSession::requestVideo()
{
    if (!m_connected || paused() || m_video)
        return;
    if (m_sessionMode == QStringLiteral("reverse")) {
        if (m_control) {
            m_waitingVideo = true;
            sendControl({{QStringLiteral("type"), QStringLiteral("video")}});
            const int revision = m_revision;
            QTimer::singleShot(6500, this, [this, revision] {
                if (revision == m_revision && m_connected && !m_video && !paused())
                    requestVideoRetry();
            });
        }
    } else if (m_sessionMode == QStringLiteral("phone")) {
        startPhoneVideo();
    }
}

void MirrorSession::requestVideoRetry()
{
    if (!m_connected || paused())
        return;
    ++m_videoRetry;
    const int power = std::min(4, std::max(0, m_videoRetry - 1));
    const int delay = std::min(8000, 550 * (1 << power));
    m_retryTimer.start(delay);
}

void MirrorSession::tick()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_phones.removeIf([now](auto i) { return now - i.value().seen > 10000; }))
        emit phonesChanged();
    if (m_connected && paused() && m_lastControl > 0 && now - m_lastControl > kResumeWindowMs) {
        finishSession("resume-expired");
        return;
    }
    if (!m_connected || paused()) {
        m_wireFrames = m_displayFrames = 0;
        m_fpsStamp = now;
        return;
    }
    if (m_lastControl > 0 && now - m_lastControl > 15000) {
        finishSession(QStringLiteral("control-stalled"));
        return;
    }
    if (m_video && m_lastPacket > 0 && now - m_lastPacket > 8500) {
        closeVideo();
        requestVideoRetry();
        return;
    }
    // Discovery and user consent may take minutes. Until a video socket
    // exists, only the channel handshake timer owns the retry.
    if (m_video && !m_videoLive && m_noFrameSince > 0 && now - m_noFrameSince > 15500) {
        closeVideo();
        requestVideoRetry();
        return;
    }
    if (m_fpsStamp == 0)
        m_fpsStamp = now;
    if (now - m_fpsStamp >= 1000) {
        const double factor = 1000.0 / double(now - m_fpsStamp);
        m_wireFps = qRound(m_wireFrames * factor);
        m_displayFps = qRound(m_displayFrames * factor);
        m_wireFrames = m_displayFrames = 0;
        m_fpsStamp = now;
        emit statsChanged();
        if (m_qualitySetting == QStringLiteral("auto")) {
            if (m_pressure > 0)
                m_stableFrames = 0;
            else if (m_displayFps >= 12)
                ++m_stableFrames;
            const int maxLevel = m_fpsLimit == 120 ? 3 : 2;
            int next = m_qualityLevel;
            if (m_pressure >= 2)
                next = std::max(0, m_qualityLevel - 1);
            else if (m_stableFrames >= 20)
                next = std::min(maxLevel, m_qualityLevel + 1);
            if (next != m_qualityLevel && !m_interacting && now - m_changedAt > 6000) {
                m_qualityLevel = next;
                m_stableFrames = m_pressure = 0;
                sendConfigNow();
            } else if (m_pressure > 0 && now - m_changedAt > 6000 && !m_interacting) {
                --m_pressure;
            }
        }
    }
}

void MirrorSession::finishSession(const QString &reason)
{
    if (m_disconnectRequested && m_state == QStringLiteral("disconnected"))
        return;
    m_disconnectRequested = true;
    resetInternal();
    setState(reason == QStringLiteral("disconnected") ? QStringLiteral("disconnected") : reason);
    static const QHash<QString, QString> notices{
        {QStringLiteral("expired"), QStringLiteral("未收到配对。请核对网卡与专用网络。")},
        {QStringLiteral("interface-changed"), QStringLiteral("所选网卡地址已改变，请重新选择并配对。")},
        {QStringLiteral("resume-expired"), QStringLiteral("原手机未在 90 秒内恢复连接，请重新配对。")},
        {QStringLiteral("pin-mismatch"), QStringLiteral("手机证书指纹不匹配，已停止连接。")},
        {QStringLiteral("connect-timeout"), QStringLiteral("连线超时，请确认手机仍在等待配对。")},
        {QStringLiteral("pair-denied"), QStringLiteral("手机拒绝或结束了这次配对。")},
        {QStringLiteral("tls-closed"), QStringLiteral("安全通道被手机关闭。")},
        {QStringLiteral("tcp-unreachable"), QStringLiteral("无法联系手机端口，请核对地址和网络。")},
        {QStringLiteral("control-stalled"), QStringLiteral("控制通道长时间无响应，已断开。")},
        {QStringLiteral("closed"), QStringLiteral("手机已停止投屏。")},
    };
    emit sessionEnded(reason);
    if (notices.contains(reason))
        emit notice(notices.value(reason));
}

void MirrorSession::disconnectSession()
{
    if (m_connected && m_control && m_control->state() == QAbstractSocket::ConnectedState) {
        m_control->write(jsonLine({{QStringLiteral("type"), QStringLiteral("end-session")}}));
        m_control->flush();
        // Let TLS drain the explicit end before tearing down the server.
        auto *ending = m_control.data();
        m_control = nullptr;
        m_peers.remove(ending);
        ending->disconnect(this);
        ending->setParent(this);
        connect(ending, &QSslSocket::disconnected, ending, &QObject::deleteLater);
        QTimer::singleShot(500, ending, &QObject::deleteLater);
        ending->disconnectFromHost();
    }
    finishSession(QStringLiteral("disconnected"));
}

} // namespace clearphone

