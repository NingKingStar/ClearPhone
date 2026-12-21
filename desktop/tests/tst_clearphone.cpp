#include "CryptoIdentity.h"
#include "DeviceStore.h"
#include "MirrorSession.h"
#include "Protocol.h"
#include "VideoDecoder.h"

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QNetworkProxy>
#include <QSignalSpy>
#include <QSslConfiguration>
#include <QSslServer>
#include <QSslSocket>
#include <QTemporaryDir>
#include <QtTest>

#include <cstring>
#include <functional>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
}

using namespace clearphone;

namespace {

QByteArray encodeH264Sample()
{
    const AVCodec *codec = avcodec_find_encoder_by_name("libopenh264");
    if (!codec)
        return {};
    AVCodecContext *context = avcodec_alloc_context3(codec);
    if (!context)
        return {};
    context->width = 160;
    context->height = 96;
    context->pix_fmt = AV_PIX_FMT_YUV420P;
    context->time_base = AVRational{1, 30};
    context->framerate = AVRational{30, 1};
    context->gop_size = 1;
    context->max_b_frames = 0;
    if (avcodec_open2(context, codec, nullptr) < 0) {
        avcodec_free_context(&context);
        return {};
    }

    AVFrame *frame = av_frame_alloc();
    AVPacket *packet = av_packet_alloc();
    frame->format = context->pix_fmt;
    frame->width = context->width;
    frame->height = context->height;
    const int alloc = av_frame_get_buffer(frame, 32);
    if (alloc < 0) {
        av_packet_free(&packet);
        av_frame_free(&frame);
        avcodec_free_context(&context);
        return {};
    }
    av_frame_make_writable(frame);
    for (int y = 0; y < frame->height; ++y)
        std::memset(frame->data[0] + y * frame->linesize[0], 96 + y / 3, frame->width);
    for (int y = 0; y < frame->height / 2; ++y) {
        std::memset(frame->data[1] + y * frame->linesize[1], 128, frame->width / 2);
        std::memset(frame->data[2] + y * frame->linesize[2], 128, frame->width / 2);
    }
    frame->pts = 0;

    QByteArray encoded;
    if (avcodec_send_frame(context, frame) >= 0
        && avcodec_receive_packet(context, packet) >= 0) {
        if (context->extradata && context->extradata_size > 0)
            encoded.append(reinterpret_cast<const char *>(context->extradata),
                           context->extradata_size);
        encoded.append(reinterpret_cast<const char *>(packet->data), packet->size);
    }
    av_packet_unref(packet);
    av_frame_free(&frame);
    av_packet_free(&packet);
    avcodec_free_context(&context);
    return encoded;
}

struct LocalNetwork {
    QString address;
    QString netmask;
    QString name;
};

bool findLocalNetwork(LocalNetwork &network)
{
    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        if (!(flags & QNetworkInterface::IsUp) || !(flags & QNetworkInterface::IsRunning)
            || (flags & QNetworkInterface::IsLoopBack)) {
            continue;
        }
        for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol)
                continue;
            bool ok = false;
            const quint32 address = entry.ip().toIPv4Address(&ok);
            const quint32 mask = entry.netmask().toIPv4Address();
            const quint32 inverse = ~mask;
            if (!ok || !isPrivateIpv4(address) || mask == 0
                || (inverse & (inverse + 1U)) != 0) {
                continue;
            }
            network.address = uintToIpv4(address);
            network.netmask = uintToIpv4(mask);
            network.name = iface.name();
            return true;
        }
    }
    return false;
}

bool readJsonMessage(QTcpSocket *socket, QByteArray &buffer, QJsonObject &message,
                     int timeoutMs = 5000)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        buffer.append(socket->readAll());
        const qsizetype newline = buffer.indexOf('\n');
        if (newline >= 0) {
            const QByteArray line = buffer.left(newline).trimmed();
            buffer.remove(0, newline + 1);
            bool ok = false;
            message = parseJsonObject(line, &ok);
            if (ok)
                return true;
            continue;
        }
        if (socket->state() != QAbstractSocket::ConnectedState)
            return false;
        QTest::qWait(10);
    }
    return false;
}

bool readJsonUntil(QTcpSocket *socket, QByteArray &buffer, QJsonObject &message,
                   const std::function<bool(const QJsonObject &)> &accept,
                   int timeoutMs = 5000)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        if (!readJsonMessage(socket, buffer, message,
                             static_cast<int>(timeoutMs - timer.elapsed()))) {
            return false;
        }
        if (accept(message))
            return true;
    }
    return false;
}

QByteArray videoPackets(quint32 epoch, const QByteArray &sample)
{
    const QJsonObject descriptor{
        {QStringLiteral("sourceW"), 160},
        {QStringLiteral("sourceH"), 96},
        {QStringLiteral("width"), 160},
        {QStringLiteral("height"), 96},
    };
    QByteArray packets = framePacket(
        Packet{0, epoch, 0, QJsonDocument(descriptor).toJson(QJsonDocument::Compact)});
    packets += framePacket(Packet{1, epoch, 1, sample});
    return packets;
}

} // namespace

class ClearPhoneTests : public QObject {
    Q_OBJECT

private slots:
    void pairingCodes();
    void packetStream();
    void deviceStore();
    void cryptoIdentity();
    void nearbyIdentity();
    void tlsLoopback();
    void reverseMirrorFlow();
    void nearbyApproval();
    void phoneMirrorFlow();
    void h264Decode();
};

void ClearPhoneTests::pairingCodes()
{
    QString error;
    const QString phoneCode = QStringLiteral(
        "CP02|192.168.1.24|45678|%1|%2")
                                  .arg(QString(64, QLatin1Char('a')),
                                       QString(40, QLatin1Char('b')));
    const auto phone = parsePhonePairCode(phoneCode, &error);
    QVERIFY2(phone.has_value(), qPrintable(error));
    QCOMPARE(phone->ip, QStringLiteral("192.168.1.24"));
    QCOMPARE(phone->port, quint16(45678));
    QCOMPARE(phone->pin.size(), 64);
    QCOMPARE(phone->token.size(), 40);
    QVERIFY(!parseReversePairCode(phoneCode).has_value());

    const QString reverse = QStringLiteral(
        "CP03R|10.0.0.8|54321|%1|%2")
                                .arg(QString(64, QLatin1Char('c')),
                                     QString(40, QLatin1Char('d')));
    const auto server = parseReversePairCode(reverse, &error);
    QVERIFY2(server.has_value(), qPrintable(error));
    QCOMPARE(server->port, quint16(54321));
    QVERIFY(!parsePhonePairCode(reverse).has_value());

    QVERIFY(!parsePhonePairCode(QStringLiteral("CP02|8.8.8.8|22|bad|bad"), &error).has_value());
    QVERIFY(!error.isEmpty());
}

void ClearPhoneTests::packetStream()
{
    PacketParser parser;
    QByteArray stream;
    stream += framePacket(Packet{1, 7, 100, QByteArrayLiteral("key")});
    stream += framePacket(Packet{4, 7, 120, QByteArrayLiteral("pcm")});
    stream += framePacket(Packet{3, 7, 130, {}});

    std::vector<Packet> packets;
    for (int offset = 0; offset < stream.size(); offset += 3) {
        const auto parsed = parser.feed(stream.mid(offset, 3));
        packets.insert(packets.end(), parsed.begin(), parsed.end());
    }
    QCOMPARE(parser.bufferedBytes(), qsizetype(0));
    QCOMPARE(packets.size(), std::size_t(3));
    QCOMPARE(packets[0].kind, quint8(1));
    QCOMPARE(packets[0].epoch, quint32(7));
    QCOMPARE(packets[0].pts, quint64(100));
    QCOMPARE(packets[0].payload, QByteArrayLiteral("key"));
    QCOMPARE(packets[1].kind, quint8(4));
    QCOMPARE(packets[1].payload, QByteArrayLiteral("pcm"));
    QCOMPARE(packets[2].kind, quint8(3));
    QVERIFY(packets[2].payload.isEmpty());
}

void ClearPhoneTests::deviceStore()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("devices.json"));
    DeviceStore store(path);
    const QString id = store.identify(QStringLiteral("usb"), QStringLiteral("serial-1"),
                                      QStringLiteral("guid-1"), QStringLiteral("android-1"));
    QCOMPARE(id.size(), 64);
    QVERIFY(store.identify(QStringLiteral("wireless"), QStringLiteral("serial-1"),
                           QStringLiteral("guid-1"), QStringLiteral("android-1"))
            != id);
    QVERIFY(store.remember({
        {QStringLiteral("id"), id},
        {QStringLiteral("name"), QStringLiteral("Pixel")},
        {QStringLiteral("mode"), QStringLiteral("usb")},
        {QStringLiteral("auto"), true},
    }));
    QVERIFY(QFile::exists(path));
    QVERIFY(store.update(id, {{QStringLiteral("fps"), 30}}));

    DeviceStore reloaded(path);
    QCOMPARE(reloaded.list().size(), 1);
    QCOMPARE(reloaded.find(id).value(QStringLiteral("fps")).toInt(), 30);
    QVERIFY(reloaded.forget(id));
    QVERIFY(DeviceStore(path).list().isEmpty());
}

void ClearPhoneTests::cryptoIdentity()
{
    const CryptoIdentity identity = generateCryptoIdentity();
    QVERIFY2(!identity.certificateDer.isEmpty(), "CNG identity generation failed");
    QVERIFY2(!identity.certificate.isNull(), "Qt rejected the generated X.509 certificate");
    QVERIFY2(!identity.privateKey.isNull(), "Qt rejected the generated PKCS#8 RSA private key");
    QVERIFY2(!identity.certificate.publicKey().isNull(), "Qt could not read the certificate public key");
    QCOMPARE(identity.certificate.publicKey().algorithm(), QSsl::Rsa);
    QCOMPARE(identity.privateKey.algorithm(), QSsl::Rsa);
    QVERIFY(identity.isValid());
    const QString pin = QString::fromLatin1(
        QCryptographicHash::hash(identity.certificateDer, QCryptographicHash::Sha256).toHex());
    QCOMPARE(identity.pin, pin);
}

void ClearPhoneTests::nearbyIdentity()
{
    const QString pin = QString(64, QLatin1Char('a'));
    const QString id = QStringLiteral("0123456789abcdef0123456789abcdef");
    const QString identity =
        QStringLiteral("MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEmiam7N6zCKPAGs2VQfuSPZHxm7vM01RJJJX21cil4MVAO+BJ8UadEZ+2rnBq83DGQJ0WJ7VHCdDkTkKGJYVOkA==");
    const QString signature =
        QStringLiteral("MEUCIQDUTAxxBTl1mIfol1Tdu8KtLN0wztjfMgbKhnb18FVT9QIgP8W69b1YgfSne4i8200tCtMvQ6lGinQbLP8hRLH/40g=");
    QCOMPARE(verifyNearbyIdentity(identity, signature, pin.toLatin1(), id),
             QStringLiteral("12b0239c4769f4b0d0f3da396e6d2c60fe86339454277d15a979c996396c2bd3"));
    QVERIFY(verifyNearbyIdentity(identity, signature, pin.toLatin1(),
                                QStringLiteral("0123456789abcdef0123456789abcdee"))
                .isEmpty());
    QVERIFY(verifyNearbyIdentity(identity, signature, QByteArray(64, 'b'), id).isEmpty());
    QVERIFY(verifyNearbyIdentity(QStringLiteral("not-base64"), signature,
                                pin.toLatin1(), id)
                .isEmpty());
}

void ClearPhoneTests::tlsLoopback()
{
    const CryptoIdentity identity = generateCryptoIdentity();
    QVERIFY(identity.isValid());

    QSslConfiguration serverConfiguration = QSslConfiguration::defaultConfiguration();
    serverConfiguration.setLocalCertificate(identity.certificate);
    serverConfiguration.setPrivateKey(identity.privateKey);
    serverConfiguration.setPeerVerifyMode(QSslSocket::VerifyNone);
    serverConfiguration.setProtocol(QSsl::TlsV1_2OrLater);

    QSslServer server;
    server.setSslConfiguration(serverConfiguration);
    server.setHandshakeTimeout(3000);
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));

    QSslConfiguration clientConfiguration = QSslConfiguration::defaultConfiguration();
    clientConfiguration.setPeerVerifyMode(QSslSocket::VerifyNone);
    clientConfiguration.setProtocol(QSsl::TlsV1_2OrLater);
    QSslSocket client;
    client.setSslConfiguration(clientConfiguration);
    connect(&client, &QSslSocket::sslErrors, &client,
            [&client](const QList<QSslError> &) { client.ignoreSslErrors(); });
    client.connectToHostEncrypted(QStringLiteral("localhost"), server.serverPort());
    QTRY_VERIFY_WITH_TIMEOUT(client.isEncrypted(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 5000);
    QScopedPointer<QTcpSocket> accepted(server.nextPendingConnection());
    QVERIFY(accepted);

    const QByteArray fingerprint = QCryptographicHash::hash(
        client.peerCertificate().toDer(), QCryptographicHash::Sha256).toHex();
    QCOMPARE(QString::fromLatin1(fingerprint), identity.pin);
    client.write("ok");
    QVERIFY(client.waitForBytesWritten(1000));
    QTRY_COMPARE_WITH_TIMEOUT(accepted->bytesAvailable() >= 2, true, 3000);
}

void ClearPhoneTests::reverseMirrorFlow()
{
    LocalNetwork network;
    if (!findLocalNetwork(network))
        QSKIP("No private IPv4 interface is available for the reverse-flow test");
    const QByteArray sample = encodeH264Sample();
    if (sample.isEmpty())
        QSKIP("Bundled FFmpeg build does not expose the libopenh264 encoder");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    DeviceStore trusted(directory.filePath(QStringLiteral("nearby.json")));
    MirrorSession session(&trusted);
    QString error;
    QVERIFY2(session.startReverse(network.address, network.netmask, network.name, false, &error),
             qPrintable(error));
    const auto parsed = parseReversePairCode(session.pairCode(), &error);
    QVERIFY2(parsed.has_value(), qPrintable(error));
    QCOMPARE(parsed->ip, network.address);
    QVERIFY(parsed->port >= 1024);

    QSslSocket control;
    QSslConfiguration clientConfiguration = QSslConfiguration::defaultConfiguration();
    clientConfiguration.setPeerVerifyMode(QSslSocket::QueryPeer);
    clientConfiguration.setProtocol(QSsl::TlsV1_2OrLater);
    control.setSslConfiguration(clientConfiguration);
    connect(&control, &QSslSocket::sslErrors, &control,
            [&control](const QList<QSslError> &) { control.ignoreSslErrors(); });
    control.setProxy(QNetworkProxy::NoProxy);
    control.connectToHostEncrypted(parsed->ip, parsed->port);
    QTRY_VERIFY_WITH_TIMEOUT(control.isEncrypted(), 5000);
    QCOMPARE(QString::fromLatin1(QCryptographicHash::hash(
                 control.peerCertificate().toDer(), QCryptographicHash::Sha256).toHex()),
             QString::fromLatin1(parsed->pin));

    const QByteArray resume = QByteArray(20, '\x5a').toHex();
    control.write(jsonLine({
        {QStringLiteral("role"), QStringLiteral("control")},
        {QStringLiteral("token"), QString::fromLatin1(parsed->token)},
        {QStringLiteral("resume"), QString::fromLatin1(resume)},
    }));
    control.flush();
    QByteArray controlBuffer;
    QJsonObject message;
    QVERIFY(readJsonMessage(&control, controlBuffer, message));
    QCOMPARE(message.value(QStringLiteral("event")).toString(), QStringLiteral("accepted"));

    control.write(jsonLine({
        {QStringLiteral("event"), QStringLiteral("connected")},
        {QStringLiteral("audioAllowed"), false},
        {QStringLiteral("touch"), true},
        {QStringLiteral("nav"), true},
        {QStringLiteral("tap"), true},
        {QStringLiteral("liveDrag"), true},
        {QStringLiteral("touchSlopPx"), 12},
        {QStringLiteral("longPressMs"), 500},
        {QStringLiteral("locked"), false},
        {QStringLiteral("grantRequired"), false},
    }));
    QTRY_VERIFY_WITH_TIMEOUT(session.connected(), 3000);
    QVERIFY(readJsonUntil(&control, controlBuffer, message, [](const QJsonObject &value) {
        return value.value(QStringLiteral("type")).toString() == QStringLiteral("video");
    }));

    QSslSocket videoSocket;
    videoSocket.setSslConfiguration(clientConfiguration);
    connect(&videoSocket, &QSslSocket::sslErrors, &videoSocket,
            [&videoSocket](const QList<QSslError> &) { videoSocket.ignoreSslErrors(); });
    videoSocket.setProxy(QNetworkProxy::NoProxy);
    videoSocket.connectToHostEncrypted(parsed->ip, parsed->port);
    QTRY_VERIFY_WITH_TIMEOUT(videoSocket.isEncrypted(), 5000);
    videoSocket.write(jsonLine({
        {QStringLiteral("role"), QStringLiteral("video")},
        {QStringLiteral("token"), QString::fromLatin1(parsed->token)},
    }));
    QByteArray videoBuffer;
    QVERIFY(readJsonMessage(&videoSocket, videoBuffer, message));
    QCOMPARE(message.value(QStringLiteral("event")).toString(), QStringLiteral("accepted"));
    videoSocket.write(videoPackets(7, sample));
    QTRY_VERIFY_WITH_TIMEOUT(session.videoLive(), 5000);
    QCOMPARE(session.sourceWidth(), 160);
    QCOMPARE(session.sourceHeight(), 96);
    QCOMPARE(session.frame().size(), QSize(160, 96));

    session.sendNav(QStringLiteral("home"));
    QVERIFY(readJsonUntil(&control, controlBuffer, message, [](const QJsonObject &value) {
        return value.value(QStringLiteral("type")).toString() == QStringLiteral("nav");
    }));
    QCOMPARE(message.value(QStringLiteral("action")).toString(), QStringLiteral("home"));
    QCOMPARE(message.value(QStringLiteral("epoch")).toInt(), 7);

    session.sendTouch({
        {QStringLiteral("kind"), QStringLiteral("tap")},
        {QStringLiteral("x"), 0.25},
        {QStringLiteral("y"), 0.75},
    });
    QVERIFY(readJsonUntil(&control, controlBuffer, message, [](const QJsonObject &value) {
        return value.value(QStringLiteral("type")).toString() == QStringLiteral("touch");
    }));
    QCOMPARE(message.value(QStringLiteral("kind")).toString(), QStringLiteral("tap"));
    QCOMPARE(message.value(QStringLiteral("epoch")).toInt(), 7);
    QCOMPARE(message.value(QStringLiteral("x")).toDouble(), 0.25);
    QCOMPARE(message.value(QStringLiteral("y")).toDouble(), 0.75);

    session.disconnectSession();
    QCOMPARE(session.state(), QStringLiteral("disconnected"));
    QVERIFY(!session.connected());
}

void ClearPhoneTests::nearbyApproval()
{
    LocalNetwork network;
    if (!findLocalNetwork(network))
        QSKIP("No private IPv4 interface is available for the nearby-approval test");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    DeviceStore trusted(directory.filePath(QStringLiteral("nearby.json")));
    MirrorSession session(&trusted);
    QString error;
    QVERIFY2(session.startReverse(network.address, network.netmask, network.name, true, &error),
             qPrintable(error));
    if (!session.discoveryAvailable())
        QSKIP("UDP discovery port is already in use");
    const auto parsed = parseReversePairCode(session.pairCode(), &error);
    QVERIFY2(parsed.has_value(), qPrintable(error));

    QSslSocket discover;
    QSslConfiguration clientConfiguration = QSslConfiguration::defaultConfiguration();
    clientConfiguration.setPeerVerifyMode(QSslSocket::QueryPeer);
    clientConfiguration.setProtocol(QSsl::TlsV1_2OrLater);
    discover.setSslConfiguration(clientConfiguration);
    connect(&discover, &QSslSocket::sslErrors, &discover,
            [&discover](const QList<QSslError> &) { discover.ignoreSslErrors(); });
    discover.setProxy(QNetworkProxy::NoProxy);
    discover.connectToHostEncrypted(parsed->ip, parsed->port);
    QTRY_VERIFY_WITH_TIMEOUT(discover.isEncrypted(), 5000);
    const QString id = QStringLiteral("0123456789abcdef0123456789abcdef");
    discover.write(jsonLine({
        {QStringLiteral("role"), QStringLiteral("discover")},
        {QStringLiteral("id"), id},
        {QStringLiteral("name"), QStringLiteral("Test Pixel")},
    }));
    QTRY_VERIFY_WITH_TIMEOUT(
        session.nearbyRequest().value(QStringLiteral("id")).toString() == id, 3000);
    const QVariantMap request = session.nearbyRequest();
    QCOMPARE(request.value(QStringLiteral("name")).toString(), QStringLiteral("Test Pixel"));
    QCOMPARE(request.value(QStringLiteral("check")).toString(),
             nearbyCheck(parsed->pin, id));
    QCOMPARE(request.value(QStringLiteral("canRemember")).toBool(), false);
    QVERIFY(session.answerNearby(id, true, false));

    QByteArray buffer;
    QJsonObject reply;
    QVERIFY(readJsonMessage(&discover, buffer, reply));
    QCOMPARE(reply.value(QStringLiteral("event")).toString(), QStringLiteral("approved"));
    const QByteArray token = reply.value(QStringLiteral("token")).toString().toLatin1();
    QCOMPARE(token.size(), 40);
    QCOMPARE(QByteArray::fromHex(token).size(), 20);
    QVERIFY(session.nearbyRequest().isEmpty());
    session.disconnectSession();
}

void ClearPhoneTests::phoneMirrorFlow()
{
    LocalNetwork network;
    if (!findLocalNetwork(network))
        QSKIP("No private IPv4 interface is available for the phone-flow test");
    const QByteArray sample = encodeH264Sample();
    if (sample.isEmpty())
        QSKIP("Bundled FFmpeg build does not expose the libopenh264 encoder");

    const CryptoIdentity identity = generateCryptoIdentity();
    QVERIFY(identity.isValid());
    QSslConfiguration serverConfiguration = QSslConfiguration::defaultConfiguration();
    serverConfiguration.setLocalCertificate(identity.certificate);
    serverConfiguration.setPrivateKey(identity.privateKey);
    serverConfiguration.setPeerVerifyMode(QSslSocket::VerifyNone);
    serverConfiguration.setProtocol(QSsl::TlsV1_2OrLater);
    QSslServer server;
    server.setSslConfiguration(serverConfiguration);
    server.setHandshakeTimeout(3000);
    QVERIFY(server.listen(QHostAddress(network.address), 0));

    const QString token = QString(40, QLatin1Char('c'));
    const QString code = QStringLiteral("CP02|%1|%2|%3|%4")
                             .arg(network.address)
                             .arg(server.serverPort())
                             .arg(identity.pin, token);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    DeviceStore trusted(directory.filePath(QStringLiteral("nearby.json")));
    MirrorSession session(&trusted);
    QString error;
    QVERIFY2(session.connectPhoneCode(code, &error), qPrintable(error));

    QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 5000);
    QScopedPointer<QTcpSocket> control(server.nextPendingConnection());
    QVERIFY(control);
    QByteArray controlBuffer;
    QJsonObject message;
    QVERIFY(readJsonMessage(control.data(), controlBuffer, message));
    QCOMPARE(message.value(QStringLiteral("role")).toString(), QStringLiteral("control"));
    QCOMPARE(message.value(QStringLiteral("token")).toString(), token);

    control->write(jsonLine({
        {QStringLiteral("event"), QStringLiteral("connected")},
        {QStringLiteral("audioAllowed"), true},
        {QStringLiteral("touch"), true},
        {QStringLiteral("nav"), true},
        {QStringLiteral("tap"), true},
        {QStringLiteral("liveDrag"), true},
        {QStringLiteral("locked"), false},
        {QStringLiteral("grantRequired"), false},
    }));
    QTRY_VERIFY_WITH_TIMEOUT(session.connected(), 3000);
    QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 5000);
    QScopedPointer<QTcpSocket> videoSocket(server.nextPendingConnection());
    QVERIFY(videoSocket);
    QByteArray videoBuffer;
    QVERIFY(readJsonMessage(videoSocket.data(), videoBuffer, message));
    QCOMPARE(message.value(QStringLiteral("role")).toString(), QStringLiteral("video"));
    QCOMPARE(message.value(QStringLiteral("token")).toString(), token);
    videoSocket->write(videoPackets(11, sample));
    videoSocket->flush();
    QTRY_VERIFY_WITH_TIMEOUT(session.videoLive(), 5000);
    QCOMPARE(session.frame().size(), QSize(160, 96));

    session.sendTouch({
        {QStringLiteral("kind"), QStringLiteral("tap")},
        {QStringLiteral("x"), 0.4},
        {QStringLiteral("y"), 0.6},
    });
    QVERIFY(readJsonUntil(control.data(), controlBuffer, message, [](const QJsonObject &value) {
        return value.value(QStringLiteral("type")).toString() == QStringLiteral("touch");
    }));
    QCOMPARE(message.value(QStringLiteral("kind")).toString(), QStringLiteral("tap"));
    QCOMPARE(message.value(QStringLiteral("epoch")).toInt(), 11);

    QSignalSpy notices(&session, &MirrorSession::notice);
    session.setAudioEnabled(true);
    if (session.audioActive()) {
        QVERIFY(readJsonUntil(control.data(), controlBuffer, message, [](const QJsonObject &value) {
            return value.value(QStringLiteral("type")).toString() == QStringLiteral("audio");
        }));
        QCOMPARE(message.value(QStringLiteral("enabled")).toBool(), true);
    } else {
        QTRY_VERIFY_WITH_TIMEOUT(notices.count() > 0, 1000);
    }

    session.disconnectSession();
    QCOMPARE(session.state(), QStringLiteral("disconnected"));
    server.close();
}

void ClearPhoneTests::h264Decode()
{
    const QByteArray sample = encodeH264Sample();
    if (sample.isEmpty())
        QSKIP("Bundled FFmpeg build does not expose the libopenh264 encoder");
    QVERIFY(sample.startsWith(QByteArrayLiteral("\x00\x00\x00\x01"))
            || sample.startsWith(QByteArrayLiteral("\x00\x00\x01")));

    VideoDecoder decoder;
    QSignalSpy frames(&decoder, &VideoDecoder::frameDecoded);
    QSignalSpy errors(&decoder, &VideoDecoder::decoderError);
    decoder.decodePacket(sample, 0, 9, true);
    QTRY_VERIFY_WITH_TIMEOUT(frames.count() > 0, 3000);
    const QImage image = qvariant_cast<QImage>(frames.first().at(0));
    QCOMPARE(image.size(), QSize(160, 96));
    QVERIFY(errors.isEmpty());
}

QTEST_MAIN(ClearPhoneTests)
#include "tst_clearphone.moc"
