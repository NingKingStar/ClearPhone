#include "WindowHotkey.h"
#include "AppController.h"
#include "CryptoIdentity.h"
#include "DeviceStore.h"
#include "DirectAudio.h"
#include "DirectController.h"
#include "DirectKeyboard.h"
#include "MirrorSession.h"
#include "Protocol.h"
#include "PcFileSender.h"
#include "PcPendingFile.h"
#include "PcMedia.h"
#include "PcTimestamps.h"
#include "PcInput.h"
#include "PcPolicy.h"
#include "VideoDecoder.h"
#include "VideoItem.h"
#include "native/Wire.h"

#include <QAccessible>
#include <QAudioDevice>
#include <QAudioSink>
#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QInputMethodEvent>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMediaDevices>
#include <QNetworkInterface>
#include <QNetworkProxy>
#include <QProcess>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScreen>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSslConfiguration>
#include <QSslServer>
#include <QSslSocket>
#include <QTemporaryDir>
#include <QtTest>
#include <QUdpSocket>

#include <cstring>
#include <cwchar>
#include <algorithm>
#include <cmath>
#include <functional>

#ifdef Q_OS_WIN
#include <windows.h>
#include <commctrl.h>
#endif

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
}

using namespace clearphone;

namespace {

QQuickItem *findQuickItemByObjectName(QQuickItem *root, const QString &name)
{
    if (!root)
        return nullptr;
    if (root->objectName() == name)
        return root;
    for (QQuickItem *child : root->childItems()) {
        if (QQuickItem *match = findQuickItemByObjectName(child, name))
            return match;
    }
    return nullptr;
}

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

class MirrorStub : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool videoLive READ videoLive WRITE setVideoLive NOTIFY videoChanged)
    Q_PROPERTY(bool frameAvailable READ frameAvailable WRITE setFrameAvailable NOTIFY frameChanged)
    Q_PROPERTY(QImage frame READ frame WRITE setFrame NOTIFY frameChanged)
    Q_PROPERTY(bool connected READ connected NOTIFY controlStatusChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY controlStatusChanged)
    Q_PROPERTY(bool locked READ locked NOTIFY controlStatusChanged)
    Q_PROPERTY(bool grantRequired READ grantRequired NOTIFY controlStatusChanged)
    Q_PROPERTY(QString hintTitle READ hintTitle CONSTANT)
    Q_PROPERTY(QString hintText READ hintText CONSTANT)
    Q_PROPERTY(bool touchAllowed READ touchAllowed NOTIFY controlStatusChanged)
    Q_PROPERTY(bool navAllowed READ navAllowed NOTIFY controlStatusChanged)
    Q_PROPERTY(bool tapAllowed READ tapAllowed NOTIFY controlStatusChanged)
    Q_PROPERTY(bool liveDragAllowed READ liveDragAllowed NOTIFY controlStatusChanged)
    Q_PROPERTY(QString controlHint READ controlHint NOTIFY controlStatusChanged)
    Q_PROPERTY(int touchSlop READ touchSlop CONSTANT)
    Q_PROPERTY(int longPressMs READ longPressMs CONSTANT)

public:
    bool videoLive() const { return m_videoLive; }
    void setVideoLive(bool live)
    {
        if (m_videoLive == live)
            return;
        m_videoLive = live;
        emit videoChanged();
    }
    bool frameAvailable() const { return m_frameAvailable; }
    void setFrameAvailable(bool available)
    {
        if (m_frameAvailable == available)
            return;
        m_frameAvailable = available;
        emit frameChanged();
    }
    QImage frame() const { return m_frame; }
    void setFrame(const QImage &frame)
    {
        m_frame = frame;
        emit frameChanged();
    }
    bool connected() const { return m_connected; }
    void setConnected(bool connected)
    {
        if (m_connected == connected)
            return;
        m_connected = connected;
        emit controlStatusChanged();
    }
    bool paused() const { return m_paused; }
    void setPaused(bool paused)
    {
        if (m_paused == paused)
            return;
        m_paused = paused;
        emit controlStatusChanged();
    }
    bool locked() const { return m_locked; }
    void setLocked(bool locked)
    {
        if (m_locked == locked)
            return;
        m_locked = locked;
        emit controlStatusChanged();
    }
    bool grantRequired() const { return m_grantRequired; }
    void setGrantRequired(bool required)
    {
        if (m_grantRequired == required)
            return;
        m_grantRequired = required;
        emit controlStatusChanged();
    }
    QString hintTitle() const { return {}; }
    QString hintText() const { return {}; }
    bool touchAllowed() const { return m_touchAllowed; }
    void setTouchAllowed(bool allowed)
    {
        if (m_touchAllowed == allowed)
            return;
        m_touchAllowed = allowed;
        emit controlStatusChanged();
    }
    bool navAllowed() const { return m_navAllowed; }
    void setNavAllowed(bool allowed)
    {
        if (m_navAllowed == allowed)
            return;
        m_navAllowed = allowed;
        emit controlStatusChanged();
    }
    bool tapAllowed() const { return m_tapAllowed; }
    void setTapAllowed(bool allowed)
    {
        if (m_tapAllowed == allowed)
            return;
        m_tapAllowed = allowed;
        emit controlStatusChanged();
    }
    bool liveDragAllowed() const { return m_liveDragAllowed; }
    void setLiveDragAllowed(bool allowed)
    {
        if (m_liveDragAllowed == allowed)
            return;
        m_liveDragAllowed = allowed;
        emit controlStatusChanged();
    }
    int touchSlop() const { return 12; }
    int longPressMs() const { return 450; }
    QString controlHint() const { return m_controlHint; }

    Q_INVOKABLE void sendTouch(const QJsonObject &event) { touches.append(event); }
    Q_INVOKABLE void setInteracting(bool interacting) { interactingChanges.append(interacting); }
    Q_INVOKABLE void sendNav(const QString &action) { navigationActions.append(action); }
    Q_INVOKABLE void refreshControlStatus() { ++controlRefreshRequests; }

    QList<QJsonObject> touches;
    QList<bool> interactingChanges;
    QStringList navigationActions;
    int controlRefreshRequests = 0;

signals:
    void controlStatusChanged();
    void videoChanged();
    void frameChanged();

private:
    bool m_videoLive = false;
    bool m_frameAvailable = false;
    bool m_connected = true;
    bool m_paused = false;
    bool m_locked = false;
    bool m_grantRequired = false;
    bool m_touchAllowed = true;
    bool m_navAllowed = true;
    bool m_tapAllowed = true;
    bool m_liveDragAllowed = true;
    QString m_controlHint;
    QImage m_frame;
};

class HotkeyStub : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool alwaysAdmin READ alwaysAdmin NOTIFY selectionChanged)
    Q_PROPERTY(bool elevated READ elevated CONSTANT)
    Q_PROPERTY(QString selectedOption READ selectedOption NOTIFY selectionChanged)
    Q_PROPERTY(QString keyName READ keyName CONSTANT)
    Q_PROPERTY(QString statusText READ statusText CONSTANT)
    Q_PROPERTY(QString warning READ warning CONSTANT)

public:
    bool elevated() const { return false; }
    bool alwaysAdmin() const { return m_admin; }
    Q_INVOKABLE bool setAlwaysAdmin(bool enabled)
    {
        m_admin = enabled;
        emit selectionChanged();
        return true;
    }
    QString selectedOption() const { return m_option; }
    QString keyName() const { return QStringLiteral("Alt+W"); }
    QString statusText() const { return QStringLiteral("已就绪"); }
    QString warning() const { return {}; }

    Q_INVOKABLE bool setOption(const QString &option)
    {
        if (m_option == option)
            return true;
        m_option = option;
        emit selectionChanged();
        return true;
    }

signals:
    void selectionChanged();

private:
    bool m_admin = false;
    QString m_option = QStringLiteral("AUTO");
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
    void pcControl();
    void pcRememberedAccess();
    void pcSaveAfterReconfigure();
    void pcSaveStaleDialog();
    void pcFileReceipts();
    void pcFileTimeoutAndLegacy();
    void pcFileWriteLimits();
    void pcPrivacyScreen();
    void pcBitrateRecovery();
    void pcPointer();
    void pcMicrophonePcm();
    void pcCaptureTimes();
    void pcLoopbackRecovery();
    void pcEncoderTimes();
    void pairingCodes();
    void packetStream();
    void deviceStore();
    void displayPreferences();
    void cryptoIdentity();
    void nearbyIdentity();
    void tlsLoopback();
    void reverseMirrorFlow();
    void nearbyApproval();
    void presenceCancellation();
    void phoneMirrorFlow();
    void h264Decode();
    void viewerAspect();
    void videoFrameQml();
    void directSettingsQml();
    void directDisplayProbe();
    void directPanelSummary();
    void directFpsReadout();
    void nativeDirectQuality();
    void adaptiveRate();
    void keyboardOrder();
    void wirelessRecovery_data();
    void bridgeRequestExpiry();
    void bridgeConsent_data();
    void bridgeConsent();
    void directCompanionSelection();
    void wirelessRecovery();
    void directRefreshPolicy();
    void directWindowLayout();
    void nativeProtocol();
    void nativeResumeFallback_data();
    void nativeResumeFallback();
    void savedDirectAudio();
    void directAudioFailure();
    void directAudioPlayback();
    void liveAudioSwitch();
    void closeDuringAdbStartup();
    void lanEmulatorFlow();
    void directEmulatorPolicy();
    void directRecentsOnDevice();
};

void ClearPhoneTests::pcSaveAfterReconfigure()
{
    using Result = pc::PendingFile::Result;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QSslSocket phone;
    pc::PendingFile incoming;
    const QByteArray bytes = QByteArray(65536, '\0') + 'x';
    const auto current = [&] { return &phone; };
    for (int step = 0; step < 4; ++step) {
        const QString name = QString("test-%1.bin").arg(step);
        const QString path = dir.filePath(name);
        incoming.set(name, bytes);
        pc::StreamTarget target{0, 16};
        const auto result = incoming.save(current, [&](QString suggested) {
            // Only the video stream changes during the modal selection.
            if (step == 1 || step == 3)
                target.rate = pc::nextRate(target.rate, 16, true, 4, 0);
            if (step == 2)
                target = {1, target.rate};
            if (step == 3)
                target.rate = pc::nextRate(target.rate, 16, true, 4, 0);
            return dir.filePath(suggested);
        });
        QCOMPARE(target.screen, step == 2 ? 1 : 0);
        QCOMPARE(target.rate, step == 1 ? 12 : step == 3 ? 8 : 16);
        QCOMPARE(result, Result::Saved);
        QVERIFY(incoming.isEmpty());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), bytes);
    }

    incoming.set("retry.bin", bytes);
    QCOMPARE(incoming.save(current, [](QString) { return QString(); }), Result::Unchanged);
    QCOMPARE(incoming.size(), bytes.size());
    const auto unavailable = [&](QString name) { return dir.filePath("missing/" + name); };
    QCOMPARE(incoming.save(current, unavailable), Result::Failed);
    QCOMPARE(incoming.size(), bytes.size());
    const auto retry = [&](QString name) { return dir.filePath(name); };
    QCOMPARE(incoming.save(current, retry), Result::Saved);
    QFile saved(dir.filePath("retry.bin"));
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), bytes);
}

void ClearPhoneTests::pcSaveStaleDialog()
{
    using Result = pc::PendingFile::Result;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile original(dir.filePath("existing.bin"));
    QVERIFY(original.open(QIODevice::WriteOnly));
    QCOMPARE(original.write("original"), 8);
    original.close();
    QSslSocket first, second;
    QSslSocket *peer = &first;
    bool writable = true;
    const auto current = [&] { return writable ? peer : nullptr; };
    pc::PendingFile incoming;
    const auto stale = [&](auto change) {
        incoming.set("same.bin", "old");
        peer = &first;
        writable = true;
        const auto result = incoming.save(current, [&](const QString &) {
            change();
            return original.fileName();
        });
        QCOMPARE(result, Result::Unchanged);
        QVERIFY(original.open(QIODevice::ReadOnly));
        QCOMPARE(original.readAll(), QByteArray("original"));
        original.close();
    };
    stale([&] { peer = nullptr; });
    stale([&] { peer = &second; });
    stale([&] { writable = false; });
    stale([&] { incoming.clear(); });
    stale([&] { incoming.set("same.bin", "old"); });
    stale([&] { incoming.set("same.bin", "new"); });
    // A stale confirmation must leave the replacement available to its own picker.
    const auto choose = [&](QString name) { return dir.filePath(name); };
    QCOMPARE(incoming.save(current, choose), Result::Saved);
    QFile saved(dir.filePath("same.bin"));
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), QByteArray("new"));
    int prompts = 0;
    const auto unexpected = [&](QString) { ++prompts; return original.fileName(); };
    QCOMPARE(incoming.save(current, unexpected), Result::Unchanged);
    incoming.set("same.bin", "old");
    writable = false;
    QCOMPARE(incoming.save(current, unexpected), Result::Unchanged);
    QCOMPARE(prompts, 0);
}

void ClearPhoneTests::pcFileReceipts()
{
    using Phase = pc::FileSender::Phase;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString first = dir.filePath("first.bin"), second = dir.filePath("second.bin");
    const auto bytes = QByteArray(65536, 'a') + 'b';
    QFile file(first);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(bytes), bytes.size());
    file.close();
    file.setFileName(second);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write("xyz"), 3);
    file.close();

    pc::FileSender sender;
    QBuffer wire;
    QVERIFY(wire.open(QIODevice::WriteOnly));
    const QJsonObject hello{{"fileReceipt", true}};
    auto reply = [&](const QString &id, const QString &state) {
        sender.feedback({{"op", "fileStatus"}, {"id", id}, {"state", state}});
    };
    QVERIFY(sender.begin(first, hello, wire));
    QCOMPARE(sender.phase(), Phase::Sending);
    const auto header = wire.data();
    QCOMPARE(readU32(header), header.size() - 4);
    QCOMPARE(header.at(4), 'J');
    const auto data = parseJsonObject(header.mid(5));
    const auto id = data["id"].toString();
    QVERIFY(QRegularExpression("^[a-f0-9]{32}$").match(id).hasMatch());
    QCOMPARE(data, QJsonObject({{"op", "file"}, {"name", "first.bin"}, {"size", 65537}, {"id", id}}));
    // Congestion, a second click, and premature receipts cannot displace the first file.
    QVERIFY(sender.tick(wire, false));
    QVERIFY(sender.begin(second, hello, wire));
    QCOMPARE(wire.data(), header);
    QVERIFY(sender.tick(wire, true));
    reply(id, "received");
    reply(id, "saved");
    QCOMPARE(sender.phase(), Phase::Sending);
    QVERIFY(sender.tick(wire, true));
    QCOMPARE(sender.phase(), Phase::Queued);
    const auto blocks = wire.data().mid(header.size());
    QCOMPARE(readU32(blocks), 65537u);
    QCOMPARE(blocks.at(4), 'F');
    QCOMPARE(readU32(blocks, 65541), 2u);
    QCOMPARE(blocks.at(65545), 'F');
    QCOMPARE(blocks.mid(5, 65536) + blocks.mid(65546), bytes);
    for (const auto &invalid : {"unknown", "saved", "cancelled"})
        reply(id, invalid);
    reply("", "received");
    reply(id + "0", "received");
    sender.feedback({{"op", "received"}, {"id", id}, {"state", "received"}});
    QCOMPARE(sender.phase(), Phase::Queued);
    const auto queued = wire.size();
    QVERIFY(sender.begin(second, hello, wire));
    QCOMPARE(wire.size(), queued);
    reply(id, "received");
    QCOMPARE(sender.phase(), Phase::Received);
    reply(id, "busy");
    QVERIFY(sender.begin(second, hello, wire));
    QCOMPARE(sender.phase(), Phase::Received);
    QCOMPARE(wire.size(), queued);
    reply(id, "cancelled");
    QCOMPARE(sender.phase(), Phase::Cancelled);
    QVERIFY(!sender.pending());
    reply(id, "saved");
    QCOMPARE(sender.phase(), Phase::Cancelled);

    QString previous = id;
    for (const auto &[terminal, accepted] : {std::pair{Phase::Busy, false}, std::pair{Phase::Failed, false},
                                            std::pair{Phase::Failed, true}, std::pair{Phase::Saved, true}}) {
        const auto offset = wire.size();
        QVERIFY(sender.begin(second, hello, wire));
        const auto current = parseJsonObject(wire.data().mid(offset + 5))["id"].toString();
        QVERIFY(!current.isEmpty() && current != previous);
        const auto body = wire.size();
        QVERIFY(sender.tick(wire, true));
        QCOMPARE(wire.data().mid(body), QByteArray::fromHex("000000044678797a"));
        reply(previous, "received");
        reply(previous, "saved");
        QCOMPARE(sender.phase(), Phase::Queued);
        if (accepted) {
            reply(current, "received");
            QCOMPARE(sender.phase(), Phase::Received);
        }
        reply(current, terminal == Phase::Busy ? "busy" : terminal == Phase::Failed ? "failed" : "saved");
        QCOMPARE(sender.phase(), terminal);
        QVERIFY(!sender.pending());
        previous = current;
    }
}

void ClearPhoneTests::pcFileTimeoutAndLegacy()
{
    using Phase = pc::FileSender::Phase;
    using namespace std::chrono_literals;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile file(dir.filePath("sample"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.resize(pc::FileSender::limit + 1));
    file.close();
    pc::FileSender sender;
    QBuffer wire;
    QVERIFY(wire.open(QIODevice::WriteOnly));
    QJsonObject hello{{"fileReceipt", true}};
    const auto now = pc::FileSender::Clock::now();
    QVERIFY(sender.begin(file.fileName(), hello, wire, now));
    QCOMPARE(sender.phase(), Phase::Invalid);
    QVERIFY(file.resize(0));
    QVERIFY(sender.begin(file.fileName(), hello, wire, now));
    QCOMPARE(sender.phase(), Phase::Invalid);
    QCOMPARE(wire.size(), 0);
    QVERIFY(file.resize(1));
    QVERIFY(sender.begin(file.fileName(), hello, wire, now));
    QVERIFY(sender.tick(wire, false, now + 29s));
    QVERIFY(!sender.tick(wire, false, now + 30s));
    sender.resetSession();
    QCOMPARE(sender.phase(), Phase::Interrupted);
    QVERIFY(!sender.pending());
    sender.resetSession();
    QCOMPARE(sender.phase(), Phase::Interrupted);

    for (bool received : {false, true}) {
        for (bool disconnect : {false, true}) {
            sender.resetSession();
            const auto offset = wire.size();
            QVERIFY(sender.begin(file.fileName(), hello, wire, now));
            const auto id = parseJsonObject(wire.data().mid(offset + 5))["id"].toString();
            QVERIFY(sender.tick(wire, true, now));
            const QJsonObject receipt{{"op", "fileStatus"}, {"id", id}, {"state", "received"}};
            if (received) {
                sender.feedback(receipt, now + 1s);
                sender.feedback(receipt, now + 60s); // Duplicates cannot extend a deadline.
            }
            const auto deadline = received ? now + 301s : now + 30s;
            QVERIFY(sender.tick(wire, false, deadline - 1ms));
            QVERIFY(sender.pending());
            if (disconnect)
                sender.resetSession();
            else
                QVERIFY(sender.tick(wire, false, deadline));
            for (int retry = 0; retry < 4; ++retry) {
                sender.resetSession();
                sender.feedback(receipt, deadline);
                sender.feedback({{"op", "fileStatus"}, {"id", id}, {"state", "saved"}}, deadline);
                QCOMPARE(sender.phase(), disconnect ? Phase::Interrupted : Phase::TimedOut);
                QVERIFY(!sender.pending());
            }
            const auto retryOffset = wire.size();
            QVERIFY(sender.begin(file.fileName(), hello, wire, deadline));
            const auto fresh = parseJsonObject(wire.data().mid(retryOffset + 5))["id"].toString();
            QVERIFY(!fresh.isEmpty() && fresh != id);
            QVERIFY(sender.tick(wire, true, deadline));
            sender.feedback(receipt, deadline);
            sender.feedback({{"op", "fileStatus"}, {"id", id}, {"state", "failed"}}, deadline);
            QCOMPARE(sender.phase(), Phase::Queued);
            sender.feedback({{"op", "fileStatus"}, {"id", fresh}, {"state", "received"}}, deadline);
            sender.feedback({{"op", "fileStatus"}, {"id", id}, {"state", "saved"}}, deadline);
            QCOMPARE(sender.phase(), Phase::Received);
            sender.feedback({{"op", "fileStatus"}, {"id", fresh}, {"state", "saved"}}, deadline);
            QCOMPARE(sender.phase(), Phase::Saved);
            sender.resetSession();
            QCOMPARE(sender.phase(), Phase::Idle);
        }
    }

    // Only an explicit boolean opt-in changes the legacy packet format.
    for (const auto &legacy : {QJsonObject{}, QJsonObject{{"fileReceipt", false}},
                               QJsonObject{{"fileReceipt", "true"}}}) {
        const auto offset = wire.size();
        QVERIFY(sender.begin(file.fileName(), legacy, wire, now));
        QCOMPARE(parseJsonObject(wire.data().mid(offset + 5)),
                 QJsonObject({{"op", "file"}, {"name", "sample"}, {"size", 1}}));
        QVERIFY(sender.tick(wire, true, now));
        sender.feedback({{"op", "fileStatus"}, {"id", ""}, {"state", "saved"}}, now);
        QCOMPARE(sender.phase(), Phase::Legacy);
        QVERIFY(!sender.pending());
    }
}

void ClearPhoneTests::pcFileWriteLimits()
{
    using Phase = pc::FileSender::Phase;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile file(dir.filePath("limit.bin"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.resize(pc::FileSender::limit));
    file.close();
    struct Sink : QIODevice {
        int chunks = 0;
        bool fail = false;
        qint64 readData(char *, qint64) override { return -1; }
        qint64 writeData(const char *data, qint64 length) override {
            if (fail)
                return length - 1;
            if (data[4] == 'F') {
                if (length != 65541)
                    return -1;
                ++chunks;
            }
            return length;
        }
    } wire;
    QVERIFY(wire.open(QIODevice::WriteOnly));
    pc::FileSender sender;
    const QJsonObject hello{{"fileReceipt", true}};
    wire.fail = true;
    QVERIFY(!sender.begin(file.fileName(), hello, wire));
    sender.resetSession();
    QCOMPARE(sender.phase(), Phase::Interrupted);
    wire.fail = false;
    QVERIFY(sender.begin(file.fileName(), hello, wire));
    wire.fail = true;
    QVERIFY(!sender.tick(wire, true));
    sender.resetSession();
    QCOMPARE(sender.phase(), Phase::Interrupted);
    wire.fail = false;
    auto now = pc::FileSender::Clock::now();
    QVERIFY(sender.begin(file.fileName(), hello, wire, now));
    // At 200 ms per tick the largest upload takes longer than the receipt timeout.
    for (int i = 0; i < 256; ++i) {
        now += std::chrono::milliseconds(200);
        QCOMPARE(sender.phase(), Phase::Sending);
        QVERIFY(sender.tick(wire, true, now));
    }
    QCOMPARE(wire.chunks, 256);
    QCOMPARE(sender.phase(), Phase::Queued);
    QVERIFY(sender.tick(wire, true, now + std::chrono::seconds(29)));
    QCOMPARE(sender.phase(), Phase::Queued);
    QVERIFY(sender.tick(wire, true, now + std::chrono::seconds(30)));
    QCOMPARE(sender.phase(), Phase::TimedOut);
    QVERIFY(!sender.pending());
}

void ClearPhoneTests::pcCaptureTimes()
{
    constexpr qint64 ms = 10000, frequency = 24000000;
    constexpr qint64 base = 5000 * ms, ticks = frequency * 5;
    pc::DesktopTime video;
    pc::LoopbackTime audio;
    // One event, desktop acquired 3 ms later, PCM drained another 30 ms later.
    const auto v = video.capture(ticks, 0, ticks + 72000, frequency);
    const auto a = audio.capture(base, 480, base + 33 * ms, false, false);
    QCOMPARE(v, base);
    QCOMPARE(a, v);
    QCOMPARE(pc::counter100ns(0, frequency), 0);
    QCOMPARE(pc::counter100ns(ticks, 0), 0);
    QCOMPARE(pc::counter100ns(frequency * 3600 * 24 * 365, frequency), 315360000000000LL);
    QCOMPARE(video.capture(0, ticks + 240000, ticks + 288000, frequency), base + 10 * ms);
    QCOMPARE(video.capture(0, 0, ticks + 480000, frequency), base + 20 * ms);
    QCOMPARE(video.capture(ticks + frequency, 0, ticks + 720000, frequency), base + 30 * ms);
    QCOMPARE(video.capture(ticks, 0, ticks + 960000, frequency), base + 40 * ms);

    // Timestamp errors and out-of-range driver values use the previous packet end.
    QCOMPARE(audio.capture(0, 480, base + 40 * ms, true, false), base + 10 * ms);
    QCOMPARE(audio.capture(base + 999 * ms, 480, base + 40 * ms, false, false), base + 20 * ms);
    QCOMPARE(audio.capture(1, 480, base + 40 * ms, false, false), base + 30 * ms);
    QCOMPARE(audio.capture(base + 200 * ms, 480, base + 230 * ms, false, true), base + 200 * ms);
    QCOMPARE(audio.capture(0, 240, base + 300 * ms, true, true), base + 295 * ms);
    QCOMPARE(audio.capture(0, 480, base + 800 * ms, true, false), base + 790 * ms);
    pc::LoopbackTime restarted;
    QCOMPARE(restarted.capture(0, 480, base + 1000 * ms, true, false), base + 990 * ms);
    QCOMPARE(restarted.capture(0, 480, base + 1000 * ms, true, false), base + 1000 * ms);
    QCOMPARE(restarted.capture(0, 480, base + 1000 * ms, true, false), base + 1010 * ms);
    QCOMPARE(restarted.capture(base + 1020 * ms, 1440, base + 1060 * ms, false, false), base + 1020 * ms);
    // A valid packet entirely inside the previous batch must not extend the timeline.
    QCOMPARE(restarted.capture(base + 1030 * ms, 480, base + 1060 * ms, false, false), 0);
    QCOMPARE(restarted.capture(0, 480, base + 1060 * ms, true, false), base + 1050 * ms);
    for (int i = 0; i <= 20; ++i)
        QCOMPARE(restarted.capture(0, 480, base + 1060 * ms, true, false), base + (1060 + i * 10) * ms);
    QCOMPARE(restarted.capture(0, 480, base + 1060 * ms, true, false), 0);
    QCOMPARE(restarted.capture(base + 1400 * ms, 480, base + 1412 * ms, false, true), base + 1400 * ms);

    const QByteArray pcm = QByteArray(480 * 4, 'a') + QByteArray(480 * 4, 'b') + QByteArray(240 * 4, 'c');
    QList<quint64> stamps;
    QByteArray joined;
    const auto collect = [&](char tag, const QByteArray &packet) {
        if (tag != 'A' || packet.size() <= 8 || packet.size() > 1928)
            return false;
        stamps.append(qFromBigEndian<quint64>(packet.constData()));
        joined += packet.mid(8);
        return true;
    };
    QVERIFY(pc::sendPcm(a, pcm, 1200, collect));
    QCOMPARE(stamps, QList<quint64>({5000, 5010, 5020}));
    QCOMPARE(joined, pcm);
    joined.clear();
    QVERIFY(pc::sendPcm(a, {}, 480, collect));
    QCOMPARE(joined, QByteArray(1920, 0));
    QVERIFY(!pc::sendPcm(a, "bad", 480, collect));
}

void ClearPhoneTests::pcLoopbackRecovery()
{
    constexpr qint64 ms = 10000, base = 5000;
    for (int step : {30, 10}) {
        const quint32 frames = step * 48;
        for (int mode : {0, 1, 2}) {
            pc::LoopbackTime time;
            if (mode) {
                QCOMPARE(time.capture((base - 80) * ms, 480, base * ms, false, false), (base - 80) * ms);
                if (mode == 1)
                    time.restart();
            }
            // The first read trails capture by 60 ms. The 10 ms case then catches up.
            int dropped = 0;
            qint64 wire = base + 60 - step;
            int count = step == 30 ? 200 : 601;
            for (int i = 0; i < count; ++i) {
                const qint64 source = base + step * i;
                const auto read = step == 30 ? source + 60 : qMax(base + 60, source + 10);
                const auto stamp = time.capture(source * ms, frames, read * ms, i == 0, mode == 2 && i == 0);
                if (i && source < base + 60) {
                    QCOMPARE(stamp, 0);
                    ++dropped;
                    continue;
                }
                QCOMPARE(stamp, (i ? source : base + 60 - step) * ms);
                QCOMPARE(time.skippedFrames(), 0u);
                QVERIFY(pc::sendPcm(stamp, {}, frames, [&](char tag, const QByteArray &packet) {
                    const auto pts = qFromBigEndian<quint64>(packet.constData());
                    if (tag != 'A' || packet.size() != 1928 || pts != quint64(wire))
                        return false;
                    wire += 10;
                    return true;
                }, time.skippedFrames()));
            }
            QCOMPARE(dropped, step == 30 ? 1 : 5);
            QCOMPARE(wire, base + count * step);
        }
    }
    pc::LoopbackTime time;
    QCOMPARE(time.capture(0, 1440, 5060 * ms, true, false), 5030 * ms);
    // Keep the 20 ms suffix of a 25 ms packet, including when it contains silence.
    const auto stamp = time.capture(5055 * ms, 1200, 5100 * ms, false, false);
    QCOMPARE(stamp, 5060 * ms);
    QCOMPARE(time.skippedFrames(), 240u);
    const auto samples = QByteArray(960, 'x') + QByteArray(1920, 'a') + QByteArray(1920, 'b');
    for (bool silent : {false, true}) {
        QByteArray received;
        QList<quint64> times;
        QVERIFY(pc::sendPcm(stamp, silent ? QByteArray() : samples, 1200, [&](char tag, const QByteArray &p) {
            times.append(qFromBigEndian<quint64>(p.constData()));
            received += p.mid(8);
            return tag == 'A';
        }, time.skippedFrames()));
        QCOMPARE(times, QList<quint64>({5060, 5070}));
        QCOMPARE(received, silent ? QByteArray(3840, 0) : samples.mid(960));
    }
    QCOMPARE(time.capture(5080 * ms, 480, 5100 * ms, false, false), 5080 * ms);
    QCOMPARE(time.capture(5090 * ms - 3, 480, 5100 * ms, false, false), 5090 * ms - 3);
    QCOMPARE(time.skippedFrames(), 0u);
    // A restart must not let a stale driver timestamp roll back this session.
    time.restart();
    QCOMPARE(time.capture(5040 * ms, 480, 5100 * ms, false, false), 0);
    QCOMPARE(time.capture(5040 * ms, 480, 5100 * ms, false, true), 0);
    QCOMPARE(time.capture(0, 480, 5140 * ms, true, false), 5130 * ms);
    QCOMPARE(time.capture(5140 * ms - 209, 480, 5160 * ms, false, false), 5140 * ms - 209 + 416);
    QCOMPARE(time.skippedFrames(), 2u);
    QCOMPARE(time.capture(5150 * ms, 480, 5170 * ms, false, false), 5150 * ms);
    QCOMPARE(time.skippedFrames(), 0u);
}

void ClearPhoneTests::pcEncoderTimes()
{
    pc::EncoderTimes pending;
    QVERIFY(!pending.submit(0));
    // Receiving several delayed packets after the third submit must preserve each source time.
    for (int i = 0; i < 3; ++i)
        QCOMPARE(pending.submit(50000000 + i * 160000).value(), i);
    QCOMPARE(pending.take(1, 0).value(), 50160000);
    QCOMPARE(pending.take(-1, 0).value(), 50000000);
    QCOMPARE(pending.take(-1, -1).value(), 50320000);
    QVERIFY(!pending.take(2, 2));
    for (int i = 0; i < 64; ++i)
        QVERIFY(pending.submit(60000000 + i * 160000));
    QVERIFY(!pending.submit(80000000));
    QVERIFY(!pending.take(999, -1));
    pc::EncoderTimes reconfigured;
    QVERIFY(!reconfigured.take(0, 0));
    QCOMPARE(reconfigured.submit(90000000).value(), 0);
    const auto stamp = reconfigured.take(0, 0).value();
    const auto wire = pc::mediaPayload(stamp, "test", 4);
    QCOMPARE(qFromBigEndian<quint64>(wire.constData()), quint64(9000));
    QCOMPARE(wire.mid(8), "test");
}

void ClearPhoneTests::pcMicrophonePcm()
{
    QAudioFormat format;
    format.setSampleRate(48000);
    format.setChannelCount(1);
    format.setSampleFormat(QAudioFormat::Int16);
    const auto samples = QByteArray::fromHex("008000000040ff7f");
    QCOMPARE(pc::microphonePcm(samples, format), samples);
    format.setChannelCount(2);
    QCOMPARE(pc::microphonePcm(samples, format), QByteArray::fromHex("008000800000000000400040ff7fff7f"));
    format.setSampleFormat(QAudioFormat::Float);
    const auto floats = QByteArray::fromHex("000080bf000000000000003f00fe7f3f");
    QByteArray stereo;
    for (int i = 0; i < floats.size(); i += 4)
        stereo += floats.mid(i, 4).repeated(2);
    QCOMPARE(pc::microphonePcm(samples, format), stereo);
    format.setChannelCount(1);
    QCOMPARE(pc::microphonePcm(samples, format), floats);
    QVERIFY(pc::microphonePcm(samples.left(3), format).isEmpty());
    QVERIFY(pc::microphonePcm(QByteArray(4098, 0), format).isEmpty());
    format.setSampleRate(44100);
    QVERIFY(pc::microphonePcm(samples, format).isEmpty());
    format.setSampleRate(48000);
    format.setChannelCount(6);
    QVERIFY(pc::microphonePcm(samples, format).isEmpty());
}

void ClearPhoneTests::pcPointer()
{
    const QRect desktop(-1920, -120, 1920, 1080), bounds(-1920, -120, 4480, 1560);
    for (QPoint pixel : {bounds.topLeft(), bounds.bottomRight(), desktop.bottomRight(), QPoint(0, 0),
                         QPoint(-137, 689), QPoint(2549, 777)}) {
        const auto p = pc::absoluteMousePoint(pixel, bounds);
        QVERIFY(p.has_value());
        QCOMPARE(bounds.x() + p->x() * bounds.width() / 65536, pixel.x());
        QCOMPARE(bounds.y() + p->y() * bounds.height() / 65536, pixel.y());
    }
    QVERIFY(!pc::absoluteMousePoint({-1921, 0}, bounds));
    QVERIFY(!pc::absoluteMousePoint({0, 0}, {}));
    QCOMPARE(pc::absoluteMousePoint({0, 0}, {0, 0, 1, 1}).value(), QPoint(32768, 32768));

    struct Probe final : pc::MouseOutput {
        QPoint cursor;
        bool acceptPosition = true, acceptButton = true;
        QList<int> calls;
        bool position(QPoint pixel) override {
            if (acceptPosition)
                cursor = pixel;
            return acceptPosition;
        }
        bool at(QPoint pixel) override { return pixel == cursor; }
        bool move(int dx, int dy) override {
            cursor += QPoint(dx, dy);
            return true;
        }
        bool button(int index, bool down) override {
            calls.append((down ? 1 : -1) * (index + 1));
            return acceptButton;
        }
        bool wheel(int) override { return true; }
    } probe;
    pc::Input input(probe);
    auto apply = [&](QJsonObject obj) { return input.apply(obj, desktop); };
    const QJsonObject position{{"op", "move"}, {"x", 1}, {"y", 0}, {"forButton", 0}};
    const QJsonObject press{{"op", "button"}, {"k", 0}, {"down", true}};
    const QJsonObject lift{{"op", "button"}, {"k", 0}, {"down", false}};
    const QJsonObject delta{{"op", "move"}, {"relative", true}, {"x", 7}, {"y", -3}};
    const QJsonObject release{{"op", "release"}};
    QVERIFY(apply(position));
    QCOMPARE(probe.cursor, desktop.topRight());
    ++probe.cursor.rx(); // Cursor was clipped or moved before the press.
    QVERIFY(!apply(press));
    QVERIFY(apply(lift));
    QVERIFY(probe.calls.isEmpty());
    QVERIFY(!apply({{"op", "move"}, {"forButton", 0}, {"y", 0}}));
    QVERIFY(!apply(press));
    QVERIFY(apply(lift));
    probe.acceptPosition = false;
    QVERIFY(!apply(position));
    QVERIFY(!apply(press));
    QVERIFY(apply(lift));
    QVERIFY(probe.calls.isEmpty());
    // A separate relative drag must still work after an absolute rejection.
    QVERIFY(apply(press));
    const QPoint previous = probe.cursor;
    QVERIFY(apply(delta));
    QCOMPARE(probe.cursor, previous + QPoint(7, -3));
    QVERIFY(apply(lift));
    QCOMPARE(probe.calls, QList<int>({1, -1}));
    probe.calls.clear();
    probe.acceptPosition = true;
    QVERIFY(apply(position));
    QVERIFY(apply(press));
    probe.acceptPosition = false;
    QVERIFY(!apply({{"op", "move"}, {"x", 0}, {"y", 1}}));
    QVERIFY(apply(lift));
    QVERIFY(apply(release));
    QCOMPARE(probe.calls, QList<int>({1, -1}));
    probe.calls.clear();
    probe.acceptButton = false;
    QVERIFY(!apply(press));
    QVERIFY(apply(lift));
    QVERIFY(apply(release));
    QCOMPARE(probe.calls, QList<int>({1}));
    probe.calls.clear();
    probe.acceptButton = true;
    QVERIFY(apply(press));
    probe.acceptButton = false;
    QVERIFY(!apply(lift));
    probe.acceptButton = true;
    QVERIFY(apply(release));
    QVERIFY(apply(release));
    QCOMPARE(probe.calls, QList<int>({1, -1, -1}));
}

void ClearPhoneTests::pcPrivacyScreen()
{
    using Decision = pc::ScreenDecision;
    const pc::StreamTarget current{0, 16};
    const pc::Display left{"Left", QRect(-1920, 0, 1920, 1080), 1, 0};
    const pc::Display right{"Right", QRect(0, 0, 2560, 1440), 0, 0};
    const QList<pc::Display> initial{right, left};
    auto live = initial;
    int queries = 0;
    const auto decide = [&](int requested, bool privacy) {
        return current.screenRequest(requested, initial.size(), privacy, [&](int index) {
            ++queries;
            return live.contains(initial.at(index));
        });
    };
    QCOMPARE(decide(0, true), Decision::Unchanged);
    QCOMPARE(decide(1, true), Decision::Private);
    QCOMPARE(decide(-1, true), Decision::Unavailable);
    QCOMPARE(decide(2, true), Decision::Unavailable);
    QCOMPARE(queries, 0);
    QCOMPARE(decide(1, false), Decision::Switch);
    live.removeLast();
    QCOMPARE(decide(1, true), Decision::Private);
    QCOMPARE(queries, 1);
    QCOMPARE(decide(1, false), Decision::Unavailable);
    live.append(left);
    live[1].rect.moveTo(-1920, 80);
    QCOMPARE(decide(1, false), Decision::Unavailable);
    live[1].rect = QRect(-1080, 0, 1080, 1920);
    QCOMPARE(decide(1, false), Decision::Unavailable);
    live[1] = left;
    live[1].output = 1;
    QCOMPARE(decide(1, false), Decision::Unavailable);
    QCOMPARE(current.screen, 0);
    QCOMPARE(current.rate, 16);
}

void ClearPhoneTests::pcBitrateRecovery()
{
    // At the 8 Mbps floor a single encoded frame was 16,680 bytes on PJZ110.
    int score = 0;
    for (int i = 1; i <= 40; ++i) {
        score = pc::recoveryScore(score, 8, i % 7 == 0 ? 16680 : 0);
        QCOMPARE(pc::nextRate(8, 16, true, 0, score), i < 40 ? 8 : 12);
    }
    QCOMPARE(pc::recoveryScore(30, 8, 0), 30);
    QCOMPARE(pc::recoveryScore(29, 8, 16000), 28);
    QCOMPARE(pc::recoveryScore(29, 8, 120001), 0);
    for (int i = 0; i < 60; ++i)
        score = pc::recoveryScore(score, 8, 16680);
    QCOMPARE(score, 0);
    for (int i = 0; i < 120; ++i)
        score = pc::recoveryScore(score, 8, i % 2 ? 0 : 45000);
    QVERIFY(score < 30);
    QCOMPARE(pc::nextRate(8, 16, true, 0, score), 8);
    QCOMPARE(pc::nextRate(8, 16, false, 4, score), 16);
    QCOMPARE(pc::nextRate(12, 16, true, 4, 0), 8);
}

void ClearPhoneTests::pcRememberedAccess()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString phone(64, 'a');
    for (bool elevated : {false, true}) {
        const auto filename = dir.filePath(pc::grantFile(elevated));
        QSettings other(dir.filePath(pc::grantFile(!elevated)), QSettings::IniFormat);
        {
            QSettings first(filename, QSettings::IniFormat);
            QVERIFY(!pc::savedGrant(first, phone));
            QVERIFY(pc::updateGrant(first, phone, "test", false));
        }
        QSettings saved(filename, QSettings::IniFormat);
        auto grant = pc::savedGrant(saved, phone);
        QVERIFY(pc::mayResume(grant, true, false, false));
        QVERIFY(!pc::mayResume(grant, true, true, false));
        QVERIFY(!pc::savedGrant(other, phone));
        QVERIFY(pc::updateGrant(saved, phone, "test", true));
        grant = pc::savedGrant(saved, phone);
        QVERIFY(pc::mayResume(grant, true, true, false));
        QVERIFY(!pc::mayResume(grant, false, true, false));
        QVERIFY(!pc::mayResume(grant, true, true, true));
        QVERIFY(!pc::savedGrant(other, phone));
        QVERIFY(!pc::savedGrant(saved, QString(64, 'b')));
        QVERIFY(pc::updateGrant(saved, phone, {}, std::nullopt));
        QVERIFY(!pc::savedGrant(saved, phone));
        saved.setValue(phone + "/control", "invalid");
        QVERIFY(!pc::savedGrant(saved, phone));
        QVERIFY(pc::updateGrant(saved, phone, {}, std::nullopt));
    }
}

void ClearPhoneTests::pcControl()
{
#ifdef Q_OS_WIN
    // Shift+Left must select text even when the layout reports the keypad scan.
    QVERIFY(pc::extendedKey(VK_LEFT, 0x4b));
    QVERIFY(pc::extendedKey(VK_LEFT, 0xe04b));
    QVERIFY(pc::extendedKey(VK_DELETE, 0x53));
    QVERIFY(pc::extendedKey(VK_RCONTROL, 0x1d));
    QVERIFY(!pc::extendedKey(VK_NUMPAD4, 0x4b));
    QVERIFY(!pc::extendedKey(VK_LSHIFT, 0x2a));
#endif
    QCOMPARE(pc::grantFile(false), QStringLiteral("phones.ini"));
    QCOMPARE(pc::identityFile(false), QStringLiteral("host.dpapi"));
    QVERIFY(pc::grantFile(true) != pc::grantFile(false));
    QVERIFY(pc::identityFile(true) != pc::identityFile(false));
    QVERIFY(!pc::mayResume(std::nullopt, true, false, false));
    QVERIFY(!pc::mayResume(true, false, true, false));
    QVERIFY(!pc::mayResume(false, true, true, false));
    QVERIFY(pc::mayResume(false, true, false, false));
    QVERIFY(pc::mayResume(true, true, true, false));
    QVERIFY(!pc::mayResume(true, true, true, true));
    QVERIFY(!pc::mayResume(true, true, false, true));
    QVERIFY(!pc::mayResume(false, true, false, true));
    QVERIFY(pc::mayResume(true, true, false, false));
    QCOMPARE(pc::nextRate(16, 16, false, 90, 0), 16);
    QCOMPARE(pc::nextRate(16, 16, true, 4, 0), 12);
    QCOMPARE(pc::nextRate(8, 16, true, 4, 0), 8);
    QCOMPARE(pc::nextRate(12, 16, true, 0, 30), 16);
    const pc::StreamTarget inactive, primary{0, 16}, reduced{0, 12};
    QVERIFY(!inactive.onlyRateChanges(primary));
    QVERIFY(primary.onlyRateChanges(reduced));
    QVERIFY(reduced.onlyRateChanges(primary));
    QVERIFY(!primary.onlyRateChanges({1, 16}));
    QVERIFY(!primary.onlyRateChanges({1, 12}));
    QVERIFY(!primary.onlyRateChanges(primary));
    QVERIFY(!primary.onlyRateChanges(inactive));
    pc::Profile settings;
    QCOMPARE(settings.fit({2560, 1440}), QSize(1920, 1080));
    QCOMPARE(settings.fit({1440, 2560}), QSize(1080, 1920));
    QCOMPARE(settings.fit({1280, 720}), QSize(1280, 720));
    settings.height = 2160;
    QCOMPARE(settings.fit({5120, 1440}), QSize(3840, 1080));

    QTemporaryDir temp;
    const QByteArray pin(64, 'a'), nonce(32, '1');
    auto legacy = signComputerOffer(temp.filePath("legacy"), pin, QString::fromLatin1(nonce));
    QVERIFY(!legacy.signature.isEmpty());
    QJsonObject old{{"key", QString::fromLatin1(legacy.publicKey.toBase64())},
                    {"sig", QString::fromLatin1(legacy.signature.toBase64())}};
    QVERIFY(pc::verifyPhone(old, pin, nonce).isEmpty());
    old["sig"] = QString::fromLatin1(QByteArray::fromHex("3006028002010100").toBase64());
    QVERIFY(pc::verifyPhone(old, pin, nonce).isEmpty());
}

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

void ClearPhoneTests::displayPreferences()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray previousLocalAppData = qgetenv("LOCALAPPDATA");
    qputenv("LOCALAPPDATA", directory.path().toUtf8());
    bool defaultDualScreen = true;
    bool toggledDualScreen = false;
    bool reloadedDualScreen = false;
    bool resetDualScreen = true;
    QString defaultDirectQuality;
    QString changedDirectQuality;
    QString defaultDirectAudio;
    QString changedDirectAudio;
    int defaultDirectFps = 0;
    int changedDirectFps = 0;
    QString reloadedDirectQuality;
    QString reloadedDirectAudio;
    int reloadedDirectFps = 0;
    {
        AppController controller;
        defaultDualScreen = controller.dualScreen();
        defaultDirectQuality = controller.directQuality();
        defaultDirectFps = controller.directFps();
        defaultDirectAudio = controller.directAudio();
        controller.setDualScreen(true);
        controller.setDirectQuality(QStringLiteral("720p"));
        controller.setDirectFps(30);
        controller.setDirectAudio(QStringLiteral("pc"));
        toggledDualScreen = controller.dualScreen();
        changedDirectQuality = controller.directQuality();
        changedDirectFps = controller.directFps();
        changedDirectAudio = controller.directAudio();
    }
    {
        AppController controller;
        reloadedDualScreen = controller.dualScreen();
        reloadedDirectQuality = controller.directQuality();
        reloadedDirectFps = controller.directFps();
        reloadedDirectAudio = controller.directAudio();
        controller.setDualScreen(false);
        resetDualScreen = controller.dualScreen();
    }
    if (previousLocalAppData.isEmpty())
        qunsetenv("LOCALAPPDATA");
    else
        qputenv("LOCALAPPDATA", previousLocalAppData);
    QCOMPARE(defaultDualScreen, false);
    QCOMPARE(toggledDualScreen, true);
    QCOMPARE(reloadedDualScreen, true);
    QCOMPARE(resetDualScreen, false);
    QCOMPARE(defaultDirectQuality, QStringLiteral("1080p"));
    QCOMPARE(defaultDirectFps, 60);
    QCOMPARE(defaultDirectAudio, QStringLiteral("phone"));
    QCOMPARE(changedDirectQuality, QStringLiteral("720p"));
    QCOMPARE(changedDirectFps, 30);
    QCOMPARE(changedDirectAudio, QStringLiteral("pc"));
    QCOMPARE(reloadedDirectQuality, QStringLiteral("720p"));
    QCOMPARE(reloadedDirectFps, 30);
    QCOMPARE(reloadedDirectAudio, QStringLiteral("pc"));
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
    QTemporaryDir keys;
    QVERIFY(keys.isValid());
    const auto path = keys.filePath("computer.dat");
    const QByteArray tlsPin(64, 'a');
    const QString challenge(32, 'b');
    const auto proof = signComputerOffer(path, tlsPin, challenge);
    const auto signedMessage = "ClearPhone-computer-v1|" + tlsPin + '|' + challenge.toLatin1();
    QVERIFY(verifyEcdsaP256(proof.publicKey, signedMessage, proof.signature));
    QVERIFY(!verifyEcdsaP256(proof.publicKey, signedMessage.chopped(1) + 'c', proof.signature));
    const auto next = signComputerOffer(path, QByteArray(64, 'd'), challenge);
    QCOMPARE(proof.publicKey, next.publicKey);
    QVERIFY(!verifyEcdsaP256(next.publicKey, signedMessage, next.signature));
    QVERIFY(signComputerOffer(keys.filePath("other.dat"), tlsPin, challenge).publicKey != proof.publicKey);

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
    session.setQualitySetting(QStringLiteral("1080p"));
    session.setFpsLimit(30);
    QString error;
    QVERIFY2(session.startReverse(network.address, network.netmask, network.name, false, &error),
             qPrintable(error));
    const auto parsed = parseReversePairCode(session.pairCode(), &error);
    QVERIFY2(parsed.has_value(), qPrintable(error));
    QCOMPARE(parsed->ip, network.address);
    QVERIFY(parsed->port >= 1024);

    // Reproduce slow Android consent on an otherwise idle listener.
    const bool slowConsent = qEnvironmentVariableIsSet("CLEARPHONE_TEST_SLOW_CONSENT");
    if (slowConsent)
        QTest::qWait(16000);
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
    QVERIFY(readJsonMessage(&control, controlBuffer, message));
    QCOMPARE(message.value(QStringLiteral("type")).toString(), QStringLiteral("config"));
    QCOMPARE(message.value(QStringLiteral("quality")).toString(), QStringLiteral("1080p"));
    QCOMPARE(message.value(QStringLiteral("fps")).toInt(), 30);
    QVERIFY(readJsonMessage(&control, controlBuffer, message));
    QCOMPARE(message.value(QStringLiteral("type")).toString(), QStringLiteral("video"));
    if (slowConsent) {
        // Allow one watchdog tick, shorter than the handshake retry.
        QTest::qWait(850);
        QVERIFY(session.connected());
    }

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

    control.write(jsonLine({
        {QStringLiteral("event"), QStringLiteral("keepalive")},
        {QStringLiteral("touch"), false},
        {QStringLiteral("nav"), false},
        {QStringLiteral("tap"), false},
        {QStringLiteral("liveDrag"), false},
        {QStringLiteral("locked"), false},
        {QStringLiteral("grantRequired"), false},
    }));
    QTRY_VERIFY_WITH_TIMEOUT(!session.touchAllowed() && !session.navAllowed()
                                 && !session.tapAllowed() && !session.liveDragAllowed(), 3000);
    QVERIFY2(readJsonUntil(&control, controlBuffer, message, [](const QJsonObject &value) {
        return value.value(QStringLiteral("type")).toString() == QStringLiteral("ping");
    }, 2000), "desktop must refresh unavailable touch capability quickly");

    const auto expectNoCommands = [&](const QString &blockedType) {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 450) {
            QJsonObject received;
            if (!readJsonMessage(&control, controlBuffer, received, 40))
                continue;
            QVERIFY2(received.value(QStringLiteral("type")).toString() != blockedType,
                     qPrintable(QStringLiteral("unexpected %1 command while touch is unavailable")
                                    .arg(blockedType)));
        }
    };
    session.sendNav(QStringLiteral("home"));
    session.sendTouch({
        {QStringLiteral("kind"), QStringLiteral("tap")},
        {QStringLiteral("x"), 0.25},
        {QStringLiteral("y"), 0.75},
    });
    session.sendTouch({
        {QStringLiteral("kind"), QStringLiteral("drag-start")},
        {QStringLiteral("fromX"), 0.2},
        {QStringLiteral("fromY"), 0.2},
        {QStringLiteral("x"), 0.5},
        {QStringLiteral("y"), 0.5},
    });
    expectNoCommands(QStringLiteral("touch"));
    expectNoCommands(QStringLiteral("nav"));

    control.write(jsonLine({
        {QStringLiteral("event"), QStringLiteral("keepalive")},
        {QStringLiteral("touch"), true},
        {QStringLiteral("nav"), true},
        {QStringLiteral("tap"), true},
        {QStringLiteral("liveDrag"), true},
        {QStringLiteral("locked"), false},
        {QStringLiteral("grantRequired"), false},
    }));
    QTRY_VERIFY_WITH_TIMEOUT(session.touchAllowed() && session.navAllowed()
                                 && session.tapAllowed() && session.liveDragAllowed(), 3000);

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

    session.sendTouch({
        {QStringLiteral("kind"), QStringLiteral("drag-start")},
        {QStringLiteral("fromX"), 0.2},
        {QStringLiteral("fromY"), 0.3},
        {QStringLiteral("x"), 0.4},
        {QStringLiteral("y"), 0.5},
    });
    QVERIFY(readJsonUntil(&control, controlBuffer, message, [](const QJsonObject &value) {
        return value.value(QStringLiteral("type")).toString() == QStringLiteral("touch")
               && value.value(QStringLiteral("kind")).toString() == QStringLiteral("drag-start");
    }));
    QCOMPARE(message.value(QStringLiteral("epoch")).toInt(), 7);
    QCOMPARE(message.value(QStringLiteral("fromX")).toDouble(), 0.2);
    QCOMPARE(message.value(QStringLiteral("fromY")).toDouble(), 0.3);

    session.sendTouch({
        {QStringLiteral("kind"), QStringLiteral("move")},
        {QStringLiteral("x"), 0.45},
        {QStringLiteral("y"), 0.55},
    });
    QVERIFY(readJsonUntil(&control, controlBuffer, message, [](const QJsonObject &value) {
        return value.value(QStringLiteral("type")).toString() == QStringLiteral("touch")
               && value.value(QStringLiteral("kind")).toString() == QStringLiteral("move");
    }));

    session.sendTouch({
        {QStringLiteral("kind"), QStringLiteral("up")},
        {QStringLiteral("x"), 0.45},
        {QStringLiteral("y"), 0.55},
    });
    QVERIFY(readJsonUntil(&control, controlBuffer, message, [](const QJsonObject &value) {
        return value.value(QStringLiteral("type")).toString() == QStringLiteral("touch")
               && value.value(QStringLiteral("kind")).toString() == QStringLiteral("up");
    }));

    control.write(jsonLine({
        {QStringLiteral("event"), QStringLiteral("keepalive")},
        {QStringLiteral("touch"), false},
        {QStringLiteral("nav"), true},
        {QStringLiteral("tap"), false},
        {QStringLiteral("liveDrag"), false},
        {QStringLiteral("locked"), false},
        {QStringLiteral("grantRequired"), false},
    }));
    QTRY_VERIFY_WITH_TIMEOUT(!session.touchAllowed(), 3000);
    session.sendTouch({
        {QStringLiteral("kind"), QStringLiteral("tap")},
        {QStringLiteral("x"), 0.5},
        {QStringLiteral("y"), 0.5},
    });
    expectNoCommands(QStringLiteral("touch"));

    // Android can send the new codec descriptor before the permission
    // update. Discard media across the pause without losing stream framing.
    control.write(jsonLine({{"event", "status"}, {"locked", true}, {"grantRequired", true}}));
    QTRY_VERIFY(session.paused() && !session.frameAvailable());
    const auto fresh = framePacket(Packet{1, 8, 2, sample});
    const auto pausedData = videoPackets(8, sample) + fresh.left(10);
    videoSocket.write(pausedData);
    QTRY_COMPARE(session.epoch(), 8);
    QVERIFY(!session.frameAvailable() && !session.videoLive() && !session.audioActive());
    control.write(jsonLine({{"event", "status"}, {"locked", false}, {"grantRequired", true}}));
    QTRY_VERIFY(!session.locked() && session.paused());
    control.write(jsonLine({{"event", "status"}, {"locked", false}, {"grantRequired", false}}));
    QTRY_VERIFY(!session.paused());
    videoSocket.write(fresh.mid(10));
    QTest::qWait(150);
    QVERIFY(!session.frameAvailable());
    videoSocket.write(fresh);
    QTRY_VERIFY_WITH_TIMEOUT(session.videoLive() && session.frameAvailable(), 2500);
    QCOMPARE(videoSocket.state(), QAbstractSocket::ConnectedState);

    // If the phone loses its control socket while locked, wait for the
    // original session to resume. A fresh grant is still required for video.
    control.write(jsonLine({{"event", "status"}, {"locked", true}, {"grantRequired", true}}));
    QTRY_VERIFY(session.paused() && !session.frameAvailable());
    control.abort();
    QTRY_COMPARE(session.state(), QStringLiteral("recovering"));
    QTRY_COMPARE(videoSocket.state(), QAbstractSocket::UnconnectedState);
    QVERIFY(!session.connected() && !session.videoLive());
    controlBuffer.clear();
    control.connectToHostEncrypted(parsed->ip, parsed->port);
    QTRY_VERIFY_WITH_TIMEOUT(control.isEncrypted(), 5000);
    QCOMPARE(control.peerCertificate().digest(QCryptographicHash::Sha256).toHex(), parsed->pin);
    control.write(jsonLine({{"role", "control"}, {"token", QString::fromLatin1(parsed->token)},
                            {"resume", QString::fromLatin1(resume)}}));
    QVERIFY(readJsonMessage(&control, controlBuffer, message));
    QCOMPARE(message.value("event").toString(), QStringLiteral("accepted"));
    control.write(jsonLine({{"event", "connected"}, {"locked", false}, {"grantRequired", true}}));
    QTRY_VERIFY(session.connected() && session.paused());
    QVERIFY(!session.frameAvailable() && !session.touchAllowed());
    control.write(jsonLine({{"event", "status"}, {"locked", false}, {"grantRequired", false}}));
    QVERIFY(readJsonUntil(&control, controlBuffer, message, [](const QJsonObject &value) {
        return value.value("type").toString() == QStringLiteral("video");
    }, 4000));
    videoBuffer.clear();
    videoSocket.connectToHostEncrypted(parsed->ip, parsed->port);
    QTRY_VERIFY_WITH_TIMEOUT(videoSocket.isEncrypted(), 5000);
    QCOMPARE(videoSocket.peerCertificate().digest(QCryptographicHash::Sha256).toHex(), parsed->pin);
    videoSocket.write(jsonLine({{"role", "video"}, {"token", QString::fromLatin1(parsed->token)}}));
    QVERIFY(readJsonMessage(&videoSocket, videoBuffer, message));
    QCOMPARE(message.value("event").toString(), QStringLiteral("accepted"));
    videoSocket.write(videoPackets(9, sample));
    QTRY_VERIFY_WITH_TIMEOUT(session.videoLive() && session.frameAvailable(), 5000);
    QCOMPARE(session.epoch(), 9);
    QVERIFY(!session.touchAllowed());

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

void ClearPhoneTests::presenceCancellation()
{
    LocalNetwork network;
    if (!findLocalNetwork(network))
        QSKIP("No private IPv4 adapter");
    const QVariantList links{QVariantMap{{"address", network.address}, {"name", network.name},
                                         {"netmask", network.netmask}}};
    QTemporaryDir directory;
    DeviceStore trusted(directory.filePath("nearby.json"));
    MirrorSession session(&trusted);
    session.maintainPresence(links, true);
    QVERIFY(!session.busy());
    QVERIFY(session.pairCode().isEmpty());
    QVERIFY(session.discoveryAvailable());
    QVERIFY(!session.invitePhone("192.0.2.1"));
    // Isolate the simulated phone from any desktop instance sharing port 47731.
    auto *discovery = session.findChild<QUdpSocket *>();
    QVERIFY(discovery);
    discovery->close();
    QVERIFY(discovery->bind(QHostAddress::AnyIPv4, 0));
    QUdpSocket phone;
    const auto local = QHostAddress(network.address);
    QVERIFY(phone.bind(local, 0));
    const QByteArray query = "CP-PHONE-1|" + QByteArray(32, 'd') + "|" + QByteArray(32, 'e') + "|Pixel";
    QVERIFY(phone.writeDatagram(query, local, discovery->localPort()) > 0);
    QTRY_VERIFY(phone.hasPendingDatagrams());
    QByteArray data(1024, 0);
    data.resize(phone.readDatagram(data.data(), data.size()));
    auto offer = QJsonDocument::fromJson(data).object();
    QVERIFY(!offer.contains("token"));
    QVERIFY(offer.value("invite").toString().isEmpty());
    QCOMPARE(session.phones().size(), 1);
    QVERIFY(session.invitePhone(network.address));
    QVERIFY(!session.invitePhone(network.address));
    QVERIFY(phone.writeDatagram(query, local, discovery->localPort()) > 0);
    QTRY_VERIFY(phone.hasPendingDatagrams());
    data.resize(1024);
    data.resize(phone.readDatagram(data.data(), data.size()));
    offer = QJsonDocument::fromJson(data).object();
    QCOMPARE(offer.value("invite").toString().size(), 32);
    // Crossed requests require the selected foreground instance. Neither
    // discovery nor a matching invitation grants access to the screen.
    for (const bool stale : {true, false}) {
        QSslSocket crossed;
        crossed.setPeerVerifyMode(QSslSocket::VerifyNone);
        crossed.setProxy(QNetworkProxy::NoProxy);
        crossed.connectToHostEncrypted(network.address, offer.value("port").toInt());
        QTRY_VERIFY_WITH_TIMEOUT(crossed.isEncrypted(), 5000);
        const QString id(32, 'a');
        crossed.write(jsonLine({{"role", "discover"}, {"id", id}, {"name", "Android"},
                                {"hold", true}, {"presence", QString(32, stale ? 'b' : 'e')}}));
        if (stale) {
            QTRY_COMPARE(crossed.state(), QAbstractSocket::UnconnectedState);
            QVERIFY(session.nearbyRequest().isEmpty());
        } else {
            QTRY_COMPARE(session.nearbyRequest().value("id").toString(), id);
            QVERIFY(!session.connected());
            session.disconnectSession();
            QTRY_COMPARE(crossed.state(), QAbstractSocket::UnconnectedState);
        }
    }
    QVERIFY(!session.connected());
    session.disconnectSession();
    session.maintainPresence(links, true);
    session.maintainPresence(links, false);
    QVERIFY(!session.discoveryAvailable());

    // A closed request must revoke a grant even before Android returns consent.
    for (int pass = 0; pass < 3; ++pass) {
        QVERIFY(session.startReverse(network.address, network.netmask, network.name, true));
        const auto endpoint = parseReversePairCode(session.pairCode());
        QVERIFY(endpoint.has_value());
        QSslSocket socket;
        socket.setPeerVerifyMode(QSslSocket::VerifyNone);
        socket.setProxy(QNetworkProxy::NoProxy);
        socket.connectToHostEncrypted(endpoint->ip, endpoint->port);
        QTRY_VERIFY_WITH_TIMEOUT(socket.isEncrypted(), 5000);
        const QString id(32, QChar('a' + pass));
        socket.write(jsonLine({{"role", "discover"}, {"id", id}, {"name", "Android"}, {"hold", true}}));
        QTRY_COMPARE(session.nearbyRequest().value("id").toString(), id);
        QVERIFY(!session.answerNearby("stale", true, true));
        if (pass == 0) {
            socket.abort();
        } else if (pass == 1) {
            QVERIFY(session.answerNearby(id, true, false));
            QByteArray buffer;
            QJsonObject reply;
            QVERIFY(readJsonMessage(&socket, buffer, reply));
            QVERIFY(reply.value("hold").toBool());
            QCOMPARE(session.state(), "connecting");
            socket.abort();
        } else {
            QVERIFY(session.answerNearby(id, false, false));
        }
        QTRY_VERIFY(!session.busy());
        QVERIFY(!session.answerNearby(id, true, true));
        QVERIFY(!session.connected() && !session.frameAvailable() && !session.audioActive());
        session.maintainPresence(links, true);
        QVERIFY(session.discoveryAvailable());
        QVERIFY(trusted.list().isEmpty());
    }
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

    // Losing just the video channel should preserve control, discard the
    // stale picture and reconnect before accepting input for the new epoch.
    videoSocket->abort();
    QTRY_VERIFY_WITH_TIMEOUT(!session.videoLive() && !session.frameAvailable(), 2500);
    QVERIFY(session.connected());
    QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 5000);
    videoSocket.reset(server.nextPendingConnection());
    QVERIFY(videoSocket);
    videoBuffer.clear();
    QVERIFY(readJsonMessage(videoSocket.data(), videoBuffer, message));
    QCOMPARE(message.value("role").toString(), QStringLiteral("video"));
    QCOMPARE(message.value("token").toString(), token);
    videoSocket->write(videoPackets(12, sample));
    QTRY_VERIFY_WITH_TIMEOUT(session.videoLive() && session.frameAvailable(), 5000);
    QCOMPARE(session.epoch(), 12);
    session.sendTouch({{"kind", "tap"}, {"x", 0.25}, {"y", 0.75}});
    QVERIFY(readJsonUntil(control.data(), controlBuffer, message, [](const QJsonObject &value) {
        return value.value("type").toString() == QStringLiteral("touch");
    }));
    QCOMPARE(message.value("epoch").toInt(), 12);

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

void ClearPhoneTests::viewerAspect()
{
    QWindow window;
    window.setMinimumSize(QSize(160, 180));
    window.resize(440, 480);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ViewerAspect aspect;
    for (int rows : {34, 82}) {
        for (const QSize &frame : {QSize(1080, 2400), QSize(2400, 1080), QSize(1440, 3120)}) {
            aspect.setFrame(&window, frame, rows);
            auto fits = [&] {
                return qAbs(window.width() * frame.height()
                       - (window.height() - rows) * frame.width()) <= qMax(frame.width(), frame.height());
            };
            QTRY_VERIFY(fits());
            window.resize(530, 430);
            QTRY_VERIFY(fits());
            const QSize before = window.size();
            aspect.toggleZoom();
            QTRY_VERIFY(fits());
            aspect.toggleZoom();
            QTRY_COMPARE(window.size(), before);
#ifdef Q_OS_WIN
            // The offscreen plugin uses synthetic window IDs, not HWNDs.
            // Keep all Qt geometry checks above on every platform.
            if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
                continue;
            const HWND hwnd = reinterpret_cast<HWND>(window.winId());
            RECT rect{}, client{};
            QVERIFY(GetWindowRect(hwnd, &rect));
            QVERIFY(GetClientRect(hwnd, &client));
            const int dx = rect.right - rect.left - client.right;
            const int dy = rect.bottom - rect.top - client.bottom + qRound(rows * window.devicePixelRatio());
            for (int side = WMSZ_LEFT; side <= WMSZ_BOTTOMRIGHT; ++side) {
                RECT proposed = rect;
                proposed.right += 73;
                proposed.bottom += 29;
                SendMessageW(hwnd, WM_SIZING, side, reinterpret_cast<LPARAM>(&proposed));
                const int w = proposed.right - proposed.left - dx;
                const int h = proposed.bottom - proposed.top - dy;
                QVERIFY(qAbs(w * frame.height() - h * frame.width()) <= qMax(frame.width(), frame.height()));
                if (side == WMSZ_LEFT || side == WMSZ_TOPLEFT || side == WMSZ_BOTTOMLEFT)
                    QCOMPARE(proposed.right, rect.right + 73);
                else
                    QCOMPARE(proposed.left, rect.left);
            }
#endif
        }
        aspect.clear();
        window.resize(340, 310);
        QTest::qWait(50);
        QCOMPARE(window.size(), QSize(340, 310));
    }
}

void ClearPhoneTests::videoFrameQml()
{
    qmlRegisterType<VideoItem>("ClearPhone.Native", 1, 0, "VideoItem");
    MirrorStub mirror;
    QQuickView view;
    view.rootContext()->setContextProperty(QStringLiteral("mirror"), &mirror);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl::fromLocalFile(QStringLiteral(CLEARPHONE_QML_DIR "/VideoFrame.qml")));
    const QString qmlErrors = view.errors().isEmpty()
        ? QString() : view.errors().first().toString();
    QVERIFY2(view.status() == QQuickView::Ready, qPrintable(qmlErrors));
    view.resize(520, 900);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    auto *frame = qobject_cast<QQuickItem *>(view.rootObject());
    QVERIFY(frame);

    QImage image(360, 640, QImage::Format_RGB32);
    image.fill(QColor(QStringLiteral("#3b7f65")));
    mirror.setFrame(image);
    mirror.setFrameAvailable(true);
    mirror.setVideoLive(true);
    QTest::qWait(40);

    QCOMPARE(frame->property("hasFrame").toBool(), true);
    auto *video = frame->findChild<QQuickItem *>(QStringLiteral("video"));
    auto *navigation = frame->findChild<QQuickItem *>(QStringLiteral("viewerNavigation"));
    QVERIFY(video);
    QVERIFY(navigation);
    QRectF content = video->property("contentRect").toRectF();
    QVERIFY(!content.isEmpty());
    const auto navigationAligned = [&]() -> bool {
        const QRectF current = video->property("contentRect").toRectF();
        if (current.isEmpty() || !navigation->isVisible())
            return false;
        if (qAbs(navigation->x() - current.x()) > 0.01
            || qAbs(navigation->y() - (current.y() + current.height())) > 0.01
            || qAbs(navigation->width() - current.width()) > 0.01
            || qAbs(navigation->height() - 34.0) > 0.01
            || navigation->y() + navigation->height() > frame->height() + 0.01)
            return false;
        for (const QString &action :
             {QStringLiteral("recents"), QStringLiteral("home"), QStringLiteral("back")}) {
            auto *button = findQuickItemByObjectName(
                frame, QStringLiteral("viewerNavButton_") + action);
            if (!button)
                return false;
            const QRectF bounds =
                button->mapRectToItem(frame, QRectF(0, 0, button->width(), button->height()));
            if (bounds.left() < current.x() - 0.01
                || bounds.right() > current.x() + current.width() + 0.01
                || bounds.top() < navigation->y() - 0.01
                || bounds.bottom() > navigation->y() + navigation->height() + 0.01
                || bounds.width() < current.width() / 3 - 0.01)
                return false;
        }
        return true;
    };
    QVERIFY2(navigationAligned(),
             "viewer navigation must attach directly below the video frame with matching width");

    // A wide window letterboxes the portrait picture horizontally; the keys
    // must follow the actual picture instead of stretching to the window edge.
    view.resize(900, 520);
    QTRY_VERIFY(qAbs(frame->width() - 900.0) < 0.5);
    QTRY_VERIFY(qAbs(frame->height() - 520.0) < 0.5);
    QTest::qWait(40);
    QVERIFY2(navigationAligned(),
             "viewer navigation must realign when the window aspect changes");
    view.resize(520, 900);
    QTRY_VERIFY(qAbs(frame->width() - 520.0) < 0.5);
    QTRY_VERIFY(qAbs(frame->height() - 900.0) < 0.5);
    QTest::qWait(40);
    QVERIFY2(navigationAligned(),
             "viewer navigation must realign after restoring the window size");
    content = video->property("contentRect").toRectF();

    const auto sendMouse = [&](QEvent::Type type, const QPointF &point,
                               Qt::MouseButton button, Qt::MouseButtons buttons) {
        const QPointF global = view.mapToGlobal(point.toPoint());
        QMouseEvent event(type, point, point, global, button, buttons, Qt::NoModifier);
        QCoreApplication::sendEvent(&view, &event);
        QCoreApplication::processEvents();
    };
    const QPointF center = content.center();

    mirror.setTouchAllowed(false);
    mirror.touches.clear();
    sendMouse(QEvent::MouseButtonPress, center, Qt::LeftButton, Qt::LeftButton);
    sendMouse(QEvent::MouseButtonRelease, center, Qt::LeftButton, Qt::NoButton);
    QTest::qWait(1100);
    QVERIFY2(mirror.touches.isEmpty(),
             "the surface must ignore pointer input while the phone reports touch disabled");
    QCOMPARE(frame->property("controlHintVisible").toBool(), true);
    auto *touchHint = findQuickItemByObjectName(frame, QStringLiteral("touchHint"));
    QVERIFY(touchHint);
    QCOMPARE(touchHint->isVisible(), true);
    const QPointF hintCenter = touchHint->mapToScene(
        QPointF(touchHint->width() / 2, touchHint->height() / 2));
    sendMouse(QEvent::MouseButtonPress, hintCenter, Qt::LeftButton, Qt::LeftButton);
    sendMouse(QEvent::MouseButtonRelease, hintCenter, Qt::LeftButton, Qt::NoButton);
    QTRY_COMPARE(mirror.controlRefreshRequests, 1);

    mirror.setTouchAllowed(true);
    QTRY_COMPARE(frame->property("controlHintVisible").toBool(), false);

    // A short press without movement is sent as one tap; the phone never sees a
    // broken down/up chain that some Android versions reject.
    mirror.touches.clear();
    sendMouse(QEvent::MouseButtonPress, center, Qt::LeftButton, Qt::LeftButton);
    sendMouse(QEvent::MouseButtonRelease, center, Qt::LeftButton, Qt::NoButton);
    QTRY_COMPARE(mirror.touches.size(), 1);
    QCOMPARE(mirror.touches.first().value(QStringLiteral("kind")).toString(),
             QStringLiteral("tap"));
    QVERIFY(qAbs(mirror.touches.first().value(QStringLiteral("x")).toDouble() - 0.5) < 0.01);
    QVERIFY(qAbs(mirror.touches.first().value(QStringLiteral("y")).toDouble() - 0.5) < 0.01);

    // Movement below the phone's drag threshold still counts as a tap.
    mirror.touches.clear();
    sendMouse(QEvent::MouseButtonPress, center, Qt::LeftButton, Qt::LeftButton);
    const QPointF subtle = center + QPointF(3, 2);
    sendMouse(QEvent::MouseMove, subtle, Qt::NoButton, Qt::LeftButton);
    QTest::qWait(30);
    sendMouse(QEvent::MouseButtonRelease, subtle, Qt::LeftButton, Qt::NoButton);
    QTRY_COMPARE(mirror.touches.size(), 1);
    QCOMPARE(mirror.touches.first().value(QStringLiteral("kind")).toString(),
             QStringLiteral("tap"));

    mirror.touches.clear();
    sendMouse(QEvent::MouseButtonPress, center, Qt::LeftButton, Qt::LeftButton);
    const QPointF dragged = center + QPointF(40, 30);
    sendMouse(QEvent::MouseMove, dragged, Qt::NoButton, Qt::LeftButton);
    QTest::qWait(30);
    sendMouse(QEvent::MouseButtonRelease, dragged, Qt::LeftButton, Qt::NoButton);
    QTRY_VERIFY(!mirror.touches.isEmpty());
    QCOMPARE(mirror.touches.first().value(QStringLiteral("kind")).toString(),
             QStringLiteral("drag-start"));
    QCOMPARE(mirror.touches.first().value(QStringLiteral("fromX")).toDouble(), 0.5);
    QCOMPARE(mirror.touches.first().value(QStringLiteral("fromY")).toDouble(), 0.5);
    QVERIFY(mirror.touches.first().value(QStringLiteral("x")).toDouble() > 0.55);
    QCOMPARE(mirror.touches.last().value(QStringLiteral("kind")).toString(),
             QStringLiteral("up"));
    QVERIFY(mirror.touches.last().value(QStringLiteral("x")).toDouble() > 0.55);
    QVERIFY(mirror.touches.last().value(QStringLiteral("y")).toDouble() > 0.5);

    mirror.touches.clear();
    sendMouse(QEvent::MouseButtonPress, center, Qt::LeftButton, Qt::LeftButton);
    const QPointF outside(content.x() - 4, content.center().y());
    sendMouse(QEvent::MouseMove, outside, Qt::NoButton, Qt::LeftButton);
    QTest::qWait(30);
    sendMouse(QEvent::MouseButtonRelease, outside, Qt::LeftButton, Qt::NoButton);
    QTRY_VERIFY(!mirror.touches.isEmpty());
    QCOMPARE(mirror.touches.first().value(QStringLiteral("kind")).toString(),
             QStringLiteral("drag-start"));
    QCOMPARE(mirror.touches.last().value(QStringLiteral("kind")).toString(),
             QStringLiteral("up"));
    QCOMPARE(mirror.touches.last().value(QStringLiteral("x")).toDouble(), 0.0);

    mirror.touches.clear();
    sendMouse(QEvent::MouseButtonPress, center, Qt::LeftButton, Qt::LeftButton);
    QTest::qWait(640);
    QVERIFY(std::any_of(mirror.touches.cbegin(), mirror.touches.cend(),
                        [](const QJsonObject &event) {
                            return event.value(QStringLiteral("kind")).toString()
                                   == QStringLiteral("hold-start");
                        }));
    QVERIFY(std::any_of(mirror.touches.cbegin(), mirror.touches.cend(),
                        [](const QJsonObject &event) {
                            return event.value(QStringLiteral("kind")).toString()
                                   == QStringLiteral("keep");
                        }));
    sendMouse(QEvent::MouseButtonRelease, center, Qt::LeftButton, Qt::NoButton);
    QCOMPARE(mirror.touches.last().value(QStringLiteral("kind")).toString(),
             QStringLiteral("up"));

    // Losing touch permission during a drag releases the phone-side gesture.
    mirror.touches.clear();
    sendMouse(QEvent::MouseButtonPress, center, Qt::LeftButton, Qt::LeftButton);
    sendMouse(QEvent::MouseMove, dragged, Qt::NoButton, Qt::LeftButton);
    QTest::qWait(20);
    mirror.setTouchAllowed(false);
    QTRY_VERIFY(!mirror.touches.isEmpty());
    QCOMPARE(mirror.touches.last().value(QStringLiteral("kind")).toString(),
             QStringLiteral("cancel"));
    const int cancelledCount = mirror.touches.size();
    sendMouse(QEvent::MouseButtonRelease, dragged, Qt::LeftButton, Qt::NoButton);
    QTest::qWait(40);
    QCOMPARE(mirror.touches.size(), cancelledCount);
    mirror.setTouchAllowed(true);

    mirror.navigationActions.clear();
    mirror.setNavAllowed(false);
    for (const QString &action :
         {QStringLiteral("recents"), QStringLiteral("home"), QStringLiteral("back")}) {
        auto *button = findQuickItemByObjectName(
            frame, QStringLiteral("viewerNavButton_") + action);
        QVERIFY(button);
        const QPointF buttonCenter = button->mapToScene(
            QPointF(button->width() / 2, button->height() / 2));
        sendMouse(QEvent::MouseButtonPress, buttonCenter, Qt::LeftButton, Qt::LeftButton);
        sendMouse(QEvent::MouseButtonRelease, buttonCenter, Qt::LeftButton, Qt::NoButton);
    }
    QTest::qWait(80);
    QVERIFY(mirror.navigationActions.isEmpty());

    mirror.setNavAllowed(true);
    for (const QString &action :
         {QStringLiteral("recents"), QStringLiteral("home"), QStringLiteral("back")}) {
        auto *button = findQuickItemByObjectName(
            frame, QStringLiteral("viewerNavButton_") + action);
        QVERIFY(button);
        const QPointF buttonCenter = button->mapToScene(
            QPointF(button->width() / 2, button->height() / 2));
        sendMouse(QEvent::MouseButtonPress, buttonCenter, Qt::LeftButton, Qt::LeftButton);
        sendMouse(QEvent::MouseButtonRelease, buttonCenter, Qt::LeftButton, Qt::NoButton);
    }
    QTRY_COMPARE(mirror.navigationActions,
                 QStringList({QStringLiteral("recents"), QStringLiteral("home"),
                              QStringLiteral("back")}));

    const QImage capture = view.grabWindow();
    QVERIFY(!capture.isNull());
    const QString capturePath =
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("video-frame-qml.png"));
    QVERIFY2(capture.save(capturePath), qPrintable(capturePath));

    ViewerAspect aspect;
    QCOMPARE(frame->property("frameSize").toSize(), image.size());
    for (const QSize &size : {image.size(), image.size().transposed()}) {
        mirror.setFrame(image.scaled(size));
        QTRY_COMPARE(frame->property("frameSize").toSize(), size);
        aspect.setFrame(&view, size, 34);
        QTRY_COMPARE(video->property("contentRect").toRectF(), video->boundingRect());
        QTRY_VERIFY(navigationAligned());
    }
}

void ClearPhoneTests::directSettingsQml()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray previousLocalAppData = qgetenv("LOCALAPPDATA");
    const auto restore = qScopeGuard([previousLocalAppData] {
        if (previousLocalAppData.isNull())
            qunsetenv("LOCALAPPDATA");
        else
            qputenv("LOCALAPPDATA", previousLocalAppData);
    });
    qputenv("LOCALAPPDATA", directory.path().toUtf8());

#ifdef Q_OS_WIN
    {
        WindowHotkey first;
        QVERIFY(!first.alwaysAdmin());
        QVERIFY(first.setAlwaysAdmin(true));
        WindowHotkey reopened;
        QVERIFY(reopened.alwaysAdmin());
        QCOMPARE(reopened.elevated(), first.elevated());
        QVERIFY(reopened.setAlwaysAdmin(false));
        WindowHotkey restored;
        QVERIFY(!restored.alwaysAdmin());
    }
#endif
    QQuickView::Status qmlStatus = QQuickView::Error;
    QString qmlErrors;
    QString quality;
    int fps = 0;
    QString audio;
    bool dualScreen = false;
    int qualityIndex = -1;
    int fpsIndex = -1;
    int audioIndex = -1;
    int dualScreenIndex = -1;
    {
        AppController controller;
        HotkeyStub hotkey;
        QQuickView view;
        view.rootContext()->setContextProperty(QStringLiteral("app"), &controller);
        view.rootContext()->setContextProperty(QStringLiteral("direct"), controller.direct());
        view.rootContext()->setContextProperty(QStringLiteral("mirror"), controller.mirror());
        view.rootContext()->setContextProperty(QStringLiteral("hotkey"), &hotkey);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.setSource(QUrl::fromLocalFile(QStringLiteral(CLEARPHONE_QML_DIR "/SetupView.qml")));
        qmlStatus = view.status();
        if (!view.errors().isEmpty())
            qmlErrors = view.errors().first().toString();
        if (qmlStatus == QQuickView::Ready) {
            auto *setup = qobject_cast<QQuickItem *>(view.rootObject());
            auto *admin = findQuickItemByObjectName(setup, "alwaysAdminToggle");
            auto *status = findQuickItemByObjectName(setup, "adminStatus");
            QVERIFY(admin && status && admin->isEnabled());
            QVERIFY(!admin->property("checked").toBool());
            QVERIFY(QMetaObject::invokeMethod(admin, "click"));
            QVERIFY(hotkey.alwaysAdmin());
            QVERIFY(status->property("text").toString().contains("普通权限"));
            QVERIFY(QMetaObject::invokeMethod(admin, "click"));
            QVERIFY(!hotkey.alwaysAdmin());
            auto *qualityControl = findQuickItemByObjectName(
                setup, QStringLiteral("directQualityRuler"));
            auto *fpsControl = findQuickItemByObjectName(
                setup, QStringLiteral("directFpsSegment"));
            auto *audioControl = findQuickItemByObjectName(
                setup, QStringLiteral("directAudioSegment"));
            auto *dualScreenControl = findQuickItemByObjectName(
                setup, QStringLiteral("directDualScreenSegment"));
            auto *decoder = findQuickItemByObjectName(
                setup, QStringLiteral("directSoftwareDecodingToggle"));
            auto *adaptive = findQuickItemByObjectName(setup, "directAdaptiveToggle");
            auto *codec = findQuickItemByObjectName(setup, "directCodecSegment");
            QVERIFY(adaptive && codec);
            QVERIFY(!adaptive->property("checked").toBool());
            QCOMPARE(codec->property("currentIndex").toInt(), 0);
            QVERIFY(QMetaObject::invokeMethod(adaptive, "click"));
            QVERIFY(QMetaObject::invokeMethod(codec, "selected", Q_ARG(int, 1)));
            QVERIFY(controller.directAdaptive() && controller.directHevc());
            QVERIFY(decoder);
            QVERIFY(!decoder->property("checked").toBool());
            QCOMPARE(controller.direct()->decoderArgument(), QStringLiteral("--hwdec=auto"));
            QVERIFY(QMetaObject::invokeMethod(decoder, "click"));
            QVERIFY(controller.directSoftwareDecoding());
            QCOMPARE(controller.direct()->decoderArgument(), QStringLiteral("--hwdec=disabled"));
            if (setup && qualityControl && fpsControl && audioControl && dualScreenControl) {
                QVERIFY(QMetaObject::invokeMethod(
                    qualityControl, "selected", Q_ARG(int, 4)));
                QVERIFY(QMetaObject::invokeMethod(
                    fpsControl, "selected", Q_ARG(int, 2)));
                QVERIFY(QMetaObject::invokeMethod(
                    audioControl, "selected", Q_ARG(int, 1)));
                QVERIFY(QMetaObject::invokeMethod(
                    dualScreenControl, "selected", Q_ARG(int, 1)));
                QCoreApplication::processEvents();
                quality = controller.directQuality();
                fps = controller.directFps();
                audio = controller.directAudio();
                dualScreen = controller.dualScreen();
                qualityIndex = qualityControl->property("currentIndex").toInt();
                fpsIndex = fpsControl->property("currentIndex").toInt();
                audioIndex = audioControl->property("currentIndex").toInt();
                dualScreenIndex = dualScreenControl->property("currentIndex").toInt();
            }
        }
    }
    QVERIFY2(qmlStatus == QQuickView::Ready, qPrintable(qmlErrors));
    {
        AppController restored;
        QVERIFY(restored.directAdaptive() && restored.directHevc());
        restored.setDirectAdaptive(false);
        restored.setDirectHevc(false);
        QVERIFY(!AppController().directAdaptive());
        QVERIFY(restored.directSoftwareDecoding());
        restored.setDirectSoftwareDecoding(false);
        QCOMPARE(restored.direct()->decoderArgument(), QStringLiteral("--hwdec=auto"));
    }
    QCOMPARE(quality, QStringLiteral("720p"));
    QCOMPARE(fps, 30);
    QCOMPARE(audio, QStringLiteral("pc"));
    QCOMPARE(dualScreen, true);
    QCOMPARE(qualityIndex, 4);
    QCOMPARE(fpsIndex, 2);
    QCOMPARE(audioIndex, 1);
    QCOMPARE(dualScreenIndex, 1);
}

void ClearPhoneTests::directRefreshPolicy()
{
    DirectController direct(nullptr);
    QFile script(":/clearphone/prepare-refresh.sh");
    QVERIFY(script.open(QIODevice::ReadOnly | QIODevice::Text));
    QVERIFY(!script.readAll().contains('\r'));
    for (int fps : {30, 60, 120}) {
        for (bool dual : {false, true}) {
            direct.m_activePlan = {{"fps", fps}, {"dualScreen", dual}};
            QCOMPARE(direct.shouldPrepareRefresh(false), fps == 120 && !dual);
            QVERIFY(!direct.shouldPrepareRefresh(true));
        }
    }
}

void ClearPhoneTests::directDisplayProbe()
{
    const QString compact = QStringLiteral("  mWakefulness=Asleep\r\n"
                                           "  mLastSleepReason=power_button\r\n"
                                           "  isPoweredOn=0\r\n");
    const QString full = compact + QStringLiteral("mWakefulness=Awake\nmLastSleepReason=timeout\n"
                                                  "mState=ON\nisPoweredOn=1\n");
    QString reason;
    for (const auto &dump : {compact, full}) {
        QCOMPARE(DirectController::wakefulnessFromDumps(dump, &reason), 0);
        QCOMPARE(reason, QStringLiteral("power_button"));
        QCOMPARE(DirectController::displayStateFromDumps(dump), 0);
    }
    QCOMPARE(DirectController::wakefulnessFromDumps("mWakefulness=Awake\n", &reason), 1);
    QVERIFY(reason.isEmpty());
    QCOMPARE(DirectController::displayStateFromDumps("  mScreenState = ON\r\n"), 1);
    QCOMPARE(DirectController::displayStateFromDumps("Display State=OFF\n"), 0);
    QCOMPARE(DirectController::displayStateFromDumps(""), -1);
    QCOMPARE(DirectController::wakefulnessFromDumps("", &reason), -1);

    DirectController direct(nullptr);
    QSignalSpy status(&direct, &DirectController::statusChanged);
    direct.parseScrcpyLine("INFO: 120 fps");
    QCOMPARE(status.size(), 0);
}

void ClearPhoneTests::directPanelSummary()
{
    using Mode = DirectController::PanelProbe;
    const QString panel = "Display 123\r\n    connectionType=Internal\r\n    powerMode=";
    const QString external = "Display 789\n    connectionType=External\n    powerMode=On\n";
    const QString off = panel + "Off\r\n";
    const QString on = panel + "On\r\n";
    const QString virtualOn = "Virtual Display 987654\n    powerMode=On\n";
    const QString legacy = "  orientation=ROTATION_90, isPoweredOn=0\n";
    const QString wake = "  mWakefulness=Awake\n  mLastSleepReason=timeout\n";
    DirectController direct(nullptr);
    QCOMPARE(direct.readDisplayProbe(wake + on + "isPoweredOn=1\n"), 1);
    QCOMPARE(direct.m_panelProbe, Mode::Compare);
    QCOMPARE(direct.readDisplayProbe(wake + off + virtualOn + legacy), 0);
    QCOMPARE(direct.m_panelProbe, Mode::Summary);
    QCOMPARE(direct.readDisplayProbe(off + virtualOn + virtualOn), 0);
    QCOMPARE(direct.readDisplayProbe(virtualOn + on), 1);
    QCOMPARE(direct.readDisplayProbe(off + virtualOn + "connectionType=Internal\npowerMode=On\n"), 0);
    QCOMPARE(direct.m_panelProbe, Mode::Summary);
    direct.m_panelProbe = Mode::Compare;
    QCOMPARE(direct.readDisplayProbe(wake + off + external + legacy), 0);
    QCOMPARE(direct.m_panelProbe, Mode::Summary);
    QCOMPARE(direct.readDisplayProbe(wake + external + off), 0);
    QCOMPARE(direct.readDisplayProbe(wake + on), 1);
    QCOMPARE(direct.readDisplayProbe(wake + panel + "Doze\n"), -1);
    QCOMPARE(direct.m_panelProbe, Mode::Full);
    QCOMPARE(direct.readDisplayProbe(wake + legacy), 0);
    for (const QString &bad : {QString(), external, on, off + on, panel + "Unknown\n",
                               panel + "Off\npowerMode=On\n", panel + "On\n" + external}) {
        direct.m_panelProbe = Mode::Compare;
        QCOMPARE(direct.readDisplayProbe(wake + bad + legacy), 0);
        QCOMPARE(direct.m_panelProbe, Mode::Full);
    }
    direct.m_panelProbe = Mode::Compare;
    QCOMPARE(direct.readDisplayProbe(wake + off + "mScreenState=OFF\n"), 0);
    QCOMPARE(direct.m_panelProbe, Mode::Full);
}

void ClearPhoneTests::keyboardOrder()
{
    DirectKeyboard keys(nullptr);
    keys.m_state = DirectKeyboard::Ready;
    // Hold dispatch behind an asynchronous paste and inspect the FIFO as
    // complete wire messages. No physical keyboard, foreground app or ADB.
    keys.m_pace.start(100);
    keys.text("中文");
    keys.key(Qt::Key_Backspace, 0);
    keys.text("a");
    keys.key(Qt::Key_Return, Qt::ShiftModifier);
    QCOMPARE(keys.m_queue.size(), 4);
    const auto paste = keys.m_queue.dequeue();
    QCOMPARE(paste.at(0), char(9));
    QVERIFY(paste.endsWith(QStringLiteral("中文").toUtf8()));
    QCOMPARE(keys.m_queue.dequeue().toHex(),
             QByteArray("00000000004300000000000000000001000000430000000000000000"));
    QCOMPARE(keys.m_queue.dequeue().toHex(), QByteArray("010000000161"));
    QCOMPARE(keys.m_queue.dequeue().toHex(),
             QByteArray("00000000004200000000000000010001000000420000000000000001"));
    keys.text("discard on focus loss");
    keys.cancel();
    QVERIFY(!keys.pending());
}

void ClearPhoneTests::adaptiveRate()
{
    DirectController direct(nullptr);
    QCOMPARE(direct.fixedRate("native", 30, "usb"), 12000000);
    for (auto mode : {"usb", "wireless"})
        for (auto res : {"4k", "2k", "1080p", "720p"})
            QCOMPARE(direct.fixedRate(res, 120, mode), 8000000);
    DirectRate rate;
    rate.reset(24000000, 24000000);
    for (int i = 0; i < 60; ++i) {
        QCOMPARE(rate.sample(400, 0, 120), 0);
        QCOMPARE(rate.sample(400, 30, 120), 0);
        QCOMPARE(rate.sample(i % 2 ? 160 : 70, 100, 120), 0);
    }
    rate.idle();
    for (int i = 0; i < 3; ++i)
        QCOMPARE(rate.sample(150, 100, 120), 0);
    QCOMPARE(rate.sample(150, 100, 120), 18000000);
    for (int i = 0; i < 33; ++i)
        QCOMPARE(rate.sample(150, 100, 120), 0);
    QCOMPARE(rate.sample(150, 100, 120), 12000000);
    for (int i = 0; i < 60; ++i)
        QCOMPARE(rate.sample(600, 100, 120), 0);
    for (int i = 0; i < 11; ++i)
        QCOMPARE(rate.sample(30, 100, 120), 0);
    QCOMPARE(rate.sample(30, 100, 120), 18000000);
    for (int i = 0; i < 41; ++i)
        QCOMPARE(rate.sample(30, 100, 120), 0);
    QCOMPARE(rate.sample(30, 100, 120), 24000000);
}

void ClearPhoneTests::directCompanionSelection()
{
    const auto previous = qgetenv("CP_TEST_RESUME");
    const auto restore = qScopeGuard([&] {
        if (previous.isNull())
            qunsetenv("CP_TEST_RESUME");
        else
            qputenv("CP_TEST_RESUME", previous);
    });
    QTemporaryDir dir;
    QVERIFY(QDir(dir.path()).mkdir("scrcpy"));
    DeviceStore store(dir.filePath("devices.json"));
    DirectController direct(&store);
    direct.m_root = dir.path();
    direct.m_adbPath = QDir(QCoreApplication::applicationDirPath()).filePath("SyntheticAdb.exe");
    QString uri;
    qputenv("CP_TEST_RESUME", "bridge-both");
    QCOMPARE(direct.bridgeCall("SYNTHETIC", "id", "begin", &uri), QString("busy"));
    QCOMPARE(uri, QString("content://net.clearphone.mirror.direct"));
    qputenv("CP_TEST_RESUME", "bridge-preview");
    QCOMPARE(direct.bridgeCall("SYNTHETIC", "id", "begin", &uri), QString("live"));
    QCOMPARE(uri, QString("content://net.clearphone.mirror.preview.direct"));
    direct.m_bridgeUri = uri;
    qputenv("CP_TEST_RESUME", "bridge-both");
    QCOMPARE(direct.bridgeCall("SYNTHETIC", "id", "poll"), QString("live"));
}

void ClearPhoneTests::bridgeRequestExpiry()
{
    const auto previous = qgetenv("CP_TEST_RESUME");
    const auto restore = qScopeGuard([previous] {
        if (previous.isNull())
            qunsetenv("CP_TEST_RESUME");
        else
            qputenv("CP_TEST_RESUME", previous);
    });
    QTemporaryDir directory;
    QVERIFY(QDir(directory.path()).mkdir("scrcpy"));
    DirectController direct(nullptr);
    direct.m_root = directory.path();
    direct.m_adbPath = QDir(QCoreApplication::applicationDirPath()).filePath("SyntheticAdb.exe");
    direct.m_adbServer = new QProcess(&direct);
    direct.m_adbServer->start(direct.m_adbPath, {"--wait"});
    QVERIFY(direct.m_adbServer->waitForStarted());
    direct.m_adbPort = 1;
    direct.m_bridgeId = QString(32, 'a');
    direct.m_bridgeUri = "content://net.clearphone.mirror.direct";
    direct.m_bridgePlan = {{"serial", "SYNTHETIC"}, {"expected", "test"}};
    direct.m_askBeforeConnect = true;
    const QString first(32, 'b');
    const QString next(32, 'c');
    QCOMPARE(direct.m_bridgeApproval.interval(), 30000);
    QCOMPARE(direct.m_bridgeApproval.timerType(), Qt::PreciseTimer);
    // Shorten only the test clock. The idle bridge has no live-session watchdog.
    direct.m_bridgeApproval.setInterval(500);
    direct.handleBridgeReply("request" + first, false);
    QCOMPARE(direct.bridgeRequest(), first);
    QVERIFY(direct.occupied() && !direct.m_bridgeWatchdog.isActive());
    QSignalSpy changes(&direct, &DirectController::statusChanged);
    // Deliver the timer event itself before the absolute deadline. Like a
    // real single-shot timeout this stops the timer before invoking its slot.
    const auto earlyTimeout = [&] {
        QTimerEvent event(direct.m_bridgeApproval.timerId());
        QCoreApplication::sendEvent(&direct.m_bridgeApproval, &event);
    };
    const auto firstDeadline = direct.m_bridgeExpiry;
    earlyTimeout();
    QVERIFY(!firstDeadline.hasExpired() && direct.m_bridgeExpiry == firstDeadline);
    QCOMPARE(direct.bridgeRequest(), first);
    qputenv("CP_TEST_RESUME", "bridge-error");
    direct.pollBridge();
    QTRY_VERIFY_WITH_TIMEOUT(!direct.m_bridgePoll, 1200);
    QTRY_VERIFY_WITH_TIMEOUT(direct.bridgeRequest().isEmpty(), 1200);
    QVERIFY(direct.m_bridgeExpiry.hasExpired());
    QVERIFY(!direct.occupied() && !changes.isEmpty());

    // An identical ticket cannot extend its own deadline. A replacement
    // restarts the clock and must survive both the old deadline and answer.
    direct.handleBridgeReply("request" + first, false);
    const auto expiry = direct.m_bridgeExpiry;
    earlyTimeout();
    direct.handleBridgeReply("request" + first, false);
    QVERIFY(direct.m_bridgeExpiry == expiry);
    QTest::qWait(240);
    direct.handleBridgeReply("request" + next, false);
    QVERIFY(direct.m_bridgeExpiry > expiry);
    QTRY_VERIFY_WITH_TIMEOUT(expiry.hasExpired(), 1000);
    direct.answerDirect(first, true);
    QCOMPARE(direct.bridgeRequest(), next);
    QVERIFY(!direct.running() && direct.m_bridgeApproval.isActive());
    direct.handleBridgeReply("idle", false);
    QVERIFY(!direct.m_bridgeApproval.isActive());

    // The request expires while a slow command has printed a valid line but
    // has not exited. Nothing may revive this prompt or alter its successor.
    direct.m_bridgeApproval.setInterval(1500);
    direct.handleBridgeReply("request" + next, false);
    qputenv("CP_TEST_RESUME", "bridge-slow");
    direct.pollBridge();
    QPointer<QProcess> pending = direct.m_bridgePoll;
    QTRY_VERIFY_WITH_TIMEOUT(pending && pending->bytesAvailable(), 800);
    QTRY_VERIFY_WITH_TIMEOUT(!direct.occupied() && !direct.m_bridgePoll, 1800);
    direct.handleBridgeReply("request" + first, false);
    QTRY_VERIFY_WITH_TIMEOUT(!pending, 1000);
    QCOMPARE(direct.bridgeRequest(), first);
    direct.handleBridgeReply("idle", false);
    QVERIFY(!direct.occupied() && !direct.m_bridgeApproval.isActive());

    // Process a completed poll after the deadline but before the event loop
    // can deliver the cancellation timer. Its output cannot dismiss a prompt.
    direct.m_bridgeApproval.setInterval(30000);
    direct.handleBridgeReply("request" + next, false);
    QCOMPARE(direct.m_bridgeApproval.interval(), 30000);
    QVERIFY(direct.m_bridgeExpiry.remainingTime() > 29000);
    qputenv("CP_TEST_RESUME", "bridge-slow");
    direct.pollBridge();
    auto *late = direct.m_bridgePoll;
    QVERIFY(late && late->waitForStarted());
    QTest::qSleep(3100);
    QVERIFY(late->waitForFinished(1500));
    QVERIFY(!direct.m_bridgePoll);
    QCOMPARE(direct.bridgeRequest(), next);
    direct.stop();
    QVERIFY(!direct.m_bridgeApproval.isActive() && !direct.occupied());
}

void ClearPhoneTests::bridgeConsent_data()
{
    QTest::addColumn<QString>("input");
    QTest::addColumn<bool>("allow");
    for (const QString &input : {QString("mouse"), QString("space"), QString("touch"), QString("accessible")}) {
        QTest::newRow(qPrintable(input + "-allow")) << input << true;
        QTest::newRow(qPrintable(input + "-deny")) << input << false;
    }
    QTest::newRow("accessible-cancel") << QString("cancel") << false;
}

void ClearPhoneTests::bridgeConsent()
{
    QFETCH(QString, input);
    QFETCH(bool, allow);
    const bool keyboard = input == "space";
    const bool touch = input == "touch";
    QTemporaryDir directory;
    QVERIFY(QDir(directory.path()).mkdir("scrcpy"));
    const auto local = qgetenv("LOCALAPPDATA");
    const auto previous = qgetenv("CP_TEST_RESUME");
    const auto restore = qScopeGuard([local, previous] {
        local.isNull() ? qunsetenv("LOCALAPPDATA") : qputenv("LOCALAPPDATA", local);
        previous.isNull() ? qunsetenv("CP_TEST_RESUME") : qputenv("CP_TEST_RESUME", previous);
    });
    qputenv("LOCALAPPDATA", directory.path().toUtf8());
    qputenv("CP_TEST_RESUME", "bridge-consent");
    AppController app;
    auto &direct = *app.direct();
    QVERIFY(!direct.m_askBeforeConnect);
    app.setAskBeforeConnect(true);
    const QString stub = QDir(QCoreApplication::applicationDirPath()).filePath("SyntheticAdb.exe");
    direct.m_root = directory.path();
    direct.m_available = true;
    direct.m_adbPath = direct.m_scrcpyPath = stub;
    direct.m_adbServer = new QProcess(&direct);
    direct.m_adbServer->start(stub, {"--wait"});
    QVERIFY(direct.m_adbServer->waitForStarted());
    direct.m_adbPort = 1;
    direct.m_bridgeId = QString(32, 'a');
    direct.m_bridgeUri = "content://net.clearphone.mirror.direct";
    direct.m_bridgePlan = {{"serial", "SYNTHETIC"}, {"mode", "usb"}, {"bridgeId", direct.m_bridgeId},
                           {"expected", direct.m_store->identify("usb", "DEMO123", {}, {})}};
    QFile log(directory.filePath("scrcpy/decisions.txt"));

    if (qmlTypeId("ClearPhone.Native", 1, 0, "VideoItem") < 0)
        qmlRegisterType<VideoItem>("ClearPhone.Native", 1, 0, "VideoItem");
    WindowHotkey hotkey;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty("app", &app);
    engine.rootContext()->setContextProperty("direct", &direct);
    engine.rootContext()->setContextProperty("mirror", app.mirror());
    engine.rootContext()->setContextProperty("hotkey", &hotkey);
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(CLEARPHONE_QML_DIR "/Main.qml")));
    // Disable startup discovery. Only the simulated bridge may issue commands.
    QScopedPointer<QObject> root(component.createWithInitialProperties({{"packageCheck", true}}));
    QVERIFY2(root, qPrintable(component.errorString()));
    auto *window = qobject_cast<QQuickWindow *>(root.data());
    QVERIFY(window);
    auto *dialog = root->findChild<QObject *>("directConsent");
    auto *button = root->findChild<QQuickItem *>(allow ? "allowDirect" : "declineDirect");
    QVERIFY(dialog && button);
    const QString a(32, 'b'), b(32, 'c');
    const auto request = [&](const QString &ticket) {
        direct.handleBridgeReply("request" + ticket, false);
    };
    const auto waitForPhone = [&] {
        direct.m_bridgeRequest = "waiting";
        direct.m_bridgeExpiry = QDeadlineTimer(30000);
        direct.emitStatus();
    };
    const auto commands = [&] {
        if (!log.open(QIODevice::ReadWrite))
            return QByteArray("cannot read decision log");
        const auto bytes = log.readAll();
        log.resize(0);
        log.close();
        return bytes;
    };
    const auto accessiblePress = [](QQuickItem *target) {
        auto *iface = QAccessible::queryAccessibleInterface(target);
        auto *actions = iface ? iface->actionInterface() : nullptr;
        if (!actions || !actions->actionNames().contains(QAccessibleActionInterface::pressAction())
            || iface->text(QAccessible::Name) != target->property("text").toString())
            return false;
        actions->doAction(QAccessibleActionInterface::pressAction());
        return true;
    };
    const auto action = allow ? QByteArray("allow") : QByteArray("deny");
    if (input == "accessible" || input == "cancel") {
        const bool cancel = input == "cancel";
        if (cancel)
            waitForPhone();
        else
            request(a);
        QTRY_VERIFY(dialog->property("opened").toBool() && button->isVisible());
        button->forceActiveFocus();
        QSignalSpy pressed(button, SIGNAL(pressed()));
        QSignalSpy released(button, SIGNAL(released()));
        if (cancel) {
            auto *hidden = root->findChild<QQuickItem *>("allowDirect");
            QVERIFY(hidden && !hidden->isVisible());
            QVERIFY(accessiblePress(hidden));
            QCOMPARE(direct.bridgeRequest(), QString("waiting"));
            QCOMPARE(commands(), QByteArray());
        }
        const auto before = direct.bridgeRequest();
        button->setEnabled(false);
        QVERIFY(accessiblePress(button));
        button->setEnabled(true);
        window->hide();
        QVERIFY(accessiblePress(button));
        window->showMinimized();
        QVERIFY(accessiblePress(button));
        window->showNormal();
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(accessiblePress(button));
        QCOMPARE(direct.bridgeRequest(), before);
        QCOMPARE(commands(), QByteArray());
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        button->forceActiveFocus();
        QVERIFY(accessiblePress(button));
        QCOMPARE(commands(), cancel ? QByteArray() : action + a.toLatin1() + '\n');
        QVERIFY(direct.bridgeRequest().isEmpty());
        QVERIFY(accessiblePress(button));
        QCOMPARE(commands(), QByteArray());
        if (!cancel) {
            request(b);
            QTRY_VERIFY(dialog->property("opened").toBool());
            direct.m_bridgeExpiry = QDeadlineTimer(0);
            QVERIFY(accessiblePress(button));
            QVERIFY(direct.bridgeRequest().isEmpty());
            QCOMPARE(commands(), QByteArray());
        }
        QVERIFY(pressed.isEmpty() && released.isEmpty());
        return;
    }
    static auto *touchScreen = QTest::createTouchDevice();
    QPoint point;
    const auto press = [&] {
        if (keyboard) {
            button->forceActiveFocus();
            QTest::keyPress(window, Qt::Key_Space);
        } else {
            point = button->mapToScene(button->boundingRect().center()).toPoint();
            if (touch)
                QTest::touchEvent(window, touchScreen).press(0, point, window);
            else
                QTest::mousePress(window, Qt::LeftButton, {}, point);
        }
        return button->property("pressed").toBool();
    };
    const auto release = [&] {
        if (keyboard)
            QTest::keyRelease(window, Qt::Key_Space);
        else if (touch)
            QTest::touchEvent(window, touchScreen).release(0, point, window);
        else
            QTest::mouseRelease(window, Qt::LeftButton, {}, point);
        return commands();
    };
    const auto repeat = [&] {
        if (keyboard) {
            QKeyEvent up(QEvent::KeyRelease, Qt::Key_Space, {}, " ", true);
            QCoreApplication::sendEvent(window, &up);
            QKeyEvent down(QEvent::KeyPress, Qt::Key_Space, {}, " ", true);
            QCoreApplication::sendEvent(window, &down);
        } else if (touch) {
            QTest::touchEvent(window, touchScreen).move(0, {1, 1}, window);
            QTest::touchEvent(window, touchScreen).move(0, point, window);
        } else {
            QTest::mouseMove(window, {1, 1});
            QTest::mouseMove(window, point);
        }
    };
    request(a);
    QTRY_VERIFY(dialog->property("opened").toBool() && button->isVisible());
    QVERIFY(press());
    request(b); // Two consecutive idle polls need not see an empty ticket.
    QCOMPARE(release(), QByteArray());
    QCOMPARE(direct.bridgeRequest(), b);
    QVERIFY(press());
    QCOMPARE(release(), action + b.toLatin1() + '\n');
    QVERIFY(direct.bridgeRequest().isEmpty());

    // The accessible action is an independent decision about B. Releasing
    // the old physical press must not answer a subsequent prompt, even A.
    request(a);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(press());
    request(b);
    QVERIFY(accessiblePress(button));
    QCOMPARE(commands(), action + b.toLatin1() + '\n');
    QVERIFY(direct.bridgeRequest().isEmpty());
    request(a);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(release(), QByteArray());
    QCOMPARE(direct.bridgeRequest(), a);
    if (!allow) {
        QVERIFY(press());
        direct.handleBridgeReply("idle", false);
        waitForPhone();
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(accessiblePress(button));
        QVERIFY(direct.bridgeRequest().isEmpty());
        request(b);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(release(), QByteArray());
        QCOMPARE(direct.bridgeRequest(), b);
    }

    request(a);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(press());
    request(a);
    direct.emitStatus();
    repeat();
    QCOMPARE(direct.bridgeRequest(), a);
    QCOMPARE(release(), action + a.toLatin1() + '\n');
    QVERIFY(direct.bridgeRequest().isEmpty());

    request(a);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(press());
    request(b);
    repeat();
    QCOMPARE(release(), QByteArray());
    QCOMPARE(direct.bridgeRequest(), b);

    QVERIFY(press());
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(release(), QByteArray());
    QCOMPARE(direct.bridgeRequest(), b);
    request(a);
    QVERIFY(press());
    direct.handleBridgeReply("idle", false);
    request(b);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(release(), QByteArray());
    QCOMPARE(direct.bridgeRequest(), b);
    QVERIFY(press());
    request(a);
    request(b); // Even a return to the original value cannot re-arm the press.
    QCOMPARE(release(), QByteArray());
    QCOMPARE(direct.bridgeRequest(), b);

    QVERIFY(press());
    window->hide();
    window->show();
    QCOMPARE(release(), QByteArray());
    QCOMPARE(direct.bridgeRequest(), b);

    // A release can reach the GUI queue just before the timer callback.
    QVERIFY(press());
    direct.m_bridgeExpiry = QDeadlineTimer(0);
    QCOMPARE(release(), QByteArray());
    QVERIFY(direct.bridgeRequest().isEmpty());
    direct.m_bridgeApproval.setInterval(500);
    request(a);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(press());
    QTRY_VERIFY_WITH_TIMEOUT(direct.bridgeRequest().isEmpty(), 1200);
    direct.m_bridgeApproval.setInterval(30000);
    request(b);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(release(), QByteArray());
    QCOMPARE(direct.bridgeRequest(), b);
    QVERIFY(press());
    QCOMPARE(release(), action + b.toLatin1() + '\n');
    if (!allow) {
        // The same button cancels a PC-initiated request awaiting the phone.
        waitForPhone();
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(press());
        QCOMPARE(release(), QByteArray());
        QVERIFY(direct.bridgeRequest().isEmpty());
    }
    app.setAskBeforeConnect(false);
    request(a);
    QVERIFY(direct.bridgeRequest().isEmpty());
    QVERIFY(log.open(QIODevice::ReadOnly));
    QCOMPARE(log.readAll(), QByteArray("allow") + a.toLatin1() + '\n');
}

void ClearPhoneTests::wirelessRecovery_data()
{
    QTest::addColumn<QString>("scenario");
    for (const auto *name : {"bridge-timeout", "bridge-error", "bridge-exception", "bridge-empty",
                             "bridge-malformed", "bridge-unexpected", "bridge-installed", "bridge-unknown",
                             "bridge-absent", "bridge-old", "bridge-both", "bridge-ask",
                             "bridge-lost", "bridge-recovery", "bridge-paused", "bridge-stale",
                             "bridge-slow", "bridge-slow-error", "bridge-cancel-poll"})
        QTest::newRow(name) << QString::fromLatin1(name);
    for (const auto *name : {"normal", "alias-refresh", "alias-stop", "stop-rate",
                             "stop-codec", "stop-backend", "early-stable", "early-silent",
                             "early-native", "early-stop", "early-lock", "early-budget",
                             "early-resuming", "manual-drop", "online-error"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

void ClearPhoneTests::wirelessRecovery()
{
#ifdef Q_OS_WIN
    QFETCH(QString, scenario);
    const auto previous = qgetenv("CP_TEST_RESUME");
    const auto core = qgetenv("CLEARPHONE_DIRECT_CORE");
    const auto restore = qScopeGuard([previous, core] {
        if (core.isNull())
            qunsetenv("CLEARPHONE_DIRECT_CORE");
        else
            qputenv("CLEARPHONE_DIRECT_CORE", core);
        if (previous.isNull())
            qunsetenv("CP_TEST_RESUME");
        else
            qputenv("CP_TEST_RESUME", previous);
    });
    qputenv("CP_TEST_RESUME", "offline");
    QTemporaryDir directory;
    QVERIFY(QDir(directory.path()).mkdir("scrcpy"));
    DeviceStore store(directory.filePath("devices.json"));
    const QString id = store.identify("wireless", "DEMO123", {}, {});
    QVERIFY(store.remember({{"id", id}, {"mode", "wireless"}, {"auto", true},
                            {"fps", 120}, {"res", "native"}}));
    const auto stub = QDir(QCoreApplication::applicationDirPath()).filePath("SyntheticAdb.exe");
    QWindow host;
    DirectController direct(&store);
    direct.setDualScreen(true);
    direct.m_root = directory.path();
    direct.m_available = true;
    direct.m_adbPath = direct.m_scrcpyPath = stub;
    direct.m_adbServer = new QProcess(&direct);
    direct.m_adbServer->start(stub, {"--wait"});
    QVERIFY(direct.m_adbServer->waitForStarted());
    direct.m_adbPort = 1;
    QSignalSpy frames(&direct, &DirectController::firstFrame);
    if (scenario.startsWith("bridge-")) {
        const bool streaming = scenario == "bridge-lost" || scenario == "bridge-recovery"
                               || scenario == "bridge-paused" || scenario == "bridge-stale"
                               || scenario == "bridge-slow" || scenario == "bridge-slow-error"
                               || scenario == "bridge-cancel-poll";
        const bool legacy = scenario == "bridge-absent" || scenario == "bridge-old";
        qputenv("CP_TEST_RESUME", streaming ? QByteArray("bridge-live") : scenario.toLatin1());
        const bool started = direct.connectSaved();
        if (!streaming && !legacy) {
            QCOMPARE(started, scenario == "bridge-ask");
            QCOMPARE(direct.bridgeRequest() == "waiting", started);
            QVERIFY(!direct.running() && !direct.m_scrcpy && frames.isEmpty());
            QVERIFY(!direct.m_reconnect.isActive() && direct.m_reconnectId.isEmpty());
            if (started) {
                qputenv("CP_TEST_RESUME", "bridge-empty");
                direct.pollBridge();
                QTRY_VERIFY_WITH_TIMEOUT(!direct.m_bridgePoll, 1000);
                QCOMPARE(direct.bridgeRequest(), QString("waiting"));
                direct.answerDirect("waiting", true);
                QVERIFY(!direct.m_scrcpy && frames.isEmpty());
            }
            return;
        }
        QVERIFY(started);
        QTRY_COMPARE(frames.size(), 1);
        QCOMPARE(direct.m_bridgeId.isEmpty(), legacy);
        QCOMPARE(direct.m_bridgeWatchdog.isActive(), !legacy);
        if (legacy) {
            direct.stop();
            return;
        }
        QCOMPARE(direct.m_bridgeWatchdog.interval(), 5000);
        if (scenario == "bridge-cancel-poll") {
            direct.m_bridgeTimer.stop();
            QTRY_VERIFY_WITH_TIMEOUT(!direct.m_bridgePoll, 1500);
            qputenv("CP_TEST_RESUME", "bridge-slow");
            direct.pollBridge();
            QPointer<QProcess> pending = direct.m_bridgePoll;
            QVERIFY(pending);
            direct.pollBridge();
            QCOMPARE(direct.m_bridgePoll, pending.data());
            QTRY_VERIFY_WITH_TIMEOUT(pending && pending->bytesAvailable() > 0, 1500);
            direct.stop();
            QVERIFY(!direct.m_bridgePoll && !direct.m_bridgeWatchdog.isActive());
            QTRY_VERIFY_WITH_TIMEOUT(!pending, 1200);
            QVERIFY(!direct.running() && !direct.m_bridgeWatchdog.isActive());
            return;
        }
        if (scenario == "bridge-slow") {
            qputenv("CP_TEST_RESUME", "bridge-slow");
            const auto id = direct.m_bridgeId;
            QTest::qWait(5900);
            QVERIFY(direct.running() && direct.frameReady() && direct.m_bridgeWatchdog.isActive());
            QCOMPARE(direct.m_bridgeId, id);
            QCOMPARE(frames.size(), 1);
            qputenv("CP_TEST_RESUME", "bridge-stop");
            QTRY_VERIFY_WITH_TIMEOUT(!direct.running(), 3800);
            QVERIFY(!direct.m_bridgeWatchdog.isActive());
            QVERIFY(!direct.canRetry());
            QVERIFY(direct.error().isEmpty());
            return;
        }
        if (scenario == "bridge-recovery") {
            direct.m_bridgeTimer.stop();
            QTRY_VERIFY_WITH_TIMEOUT(!direct.m_bridgePoll, 1500);
            for (const auto *invalid : {"bridge-empty", "bridge-warning", "bridge-error",
                                        "bridge-malformed", "bridge-unexpected", "bridge-exception"}) {
                qputenv("CP_TEST_RESUME", invalid);
                const auto before = direct.m_bridgeWatchdog.remainingTime();
                direct.pollBridge();
                QTRY_VERIFY_WITH_TIMEOUT(!direct.m_bridgePoll, 1500);
                QVERIFY(direct.running() && direct.m_bridgeWatchdog.isActive());
                QVERIFY2(direct.m_bridgeWatchdog.remainingTime() <= before, invalid);
            }
            const auto remaining = direct.m_bridgeWatchdog.remainingTime();
            QTest::qWait(100);
            qputenv("CP_TEST_RESUME", "bridge-live");
            direct.pollBridge();
            QTRY_VERIFY_WITH_TIMEOUT(!direct.m_bridgePoll, 1500);
            QVERIFY(direct.m_bridgeWatchdog.remainingTime() > remaining);
            direct.stop();
            QVERIFY(!direct.m_bridgeWatchdog.isActive());
            return;
        }
        QPointer<QProcess> player = direct.m_scrcpy;
        if (scenario == "bridge-paused" || scenario == "bridge-stale") {
            direct.suspendFor("offline");
            QVERIFY(direct.m_reconnect.isActive());
            if (scenario == "bridge-stale") {
                // Expire during the nested ADB device enumeration. Its late
                // failure must not put the stopped session back into standby.
                qputenv("CP_TEST_RESUME", "bridge-stale");
                direct.m_bridgeWatchdog.start(250);
                direct.m_reconnect.start(1);
            } else {
                qputenv("CP_TEST_RESUME", "offline");
            }
        } else {
            qputenv("CP_TEST_RESUME", scenario == "bridge-slow-error" ? "bridge-slow-error" : "bridge-timeout");
        }
        QElapsedTimer elapsed;
        elapsed.start();
        QTRY_VERIFY_WITH_TIMEOUT(!direct.running(), 6500);
        QVERIFY(elapsed.elapsed() < 6500);
        QTRY_VERIFY_WITH_TIMEOUT(!player || player->state() == QProcess::NotRunning, 1000);
        QVERIFY(!direct.m_scrcpy && !direct.frameReady() && !direct.canRetry());
        QVERIFY(!direct.m_reconnect.isActive() && direct.m_reconnectId.isEmpty());
        QVERIFY(direct.m_bridgeId.isEmpty() && !direct.m_bridgeTimer.isActive());
        qputenv("CP_TEST_RESUME", "bridge-live");
        QVERIFY(!direct.connectSaved());
        QCOMPARE(frames.size(), 1);
        return;
    }
    if (scenario.startsWith("alias-")) {
        qputenv("CP_TEST_RESUME", "duplicate");
        int refreshCount = 0;
        bool nested = false;
        connect(&direct, &DirectController::devicesChanged, &direct, [&] {
            if (++refreshCount != 1)
                return;
            // The first enumeration has returned. The next event loop is
            // inside the first IP alias's ro.serialno query.
            QTimer::singleShot(0, &direct, [&] {
                nested = direct.m_busy && !direct.m_refreshing && !direct.m_scrcpy;
                qputenv("CP_TEST_RESUME", "offline");
                direct.refreshDevices();
                if (scenario == "alias-stop")
                    direct.stop();
                qputenv("CP_TEST_RESUME", "duplicate");
            });
        });
        const bool connected = direct.connectSaved();
        QVERIFY(nested && refreshCount >= 2);
        if (scenario == "alias-stop") {
            QVERIFY(!connected && !direct.m_scrcpy && !direct.m_reconnect.isActive());
            QVERIFY(frames.isEmpty());
        } else {
            QVERIFY(connected);
            QTRY_COMPARE(frames.size(), 1);
            QCOMPARE(direct.m_activePlan.value("profileId").toString(), id);
            QCOMPARE(direct.m_activePlan.value("serial").toString(), QString("adb-demo._adb-tls-connect._tcp"));
        }
        return;
    }
    if (scenario.startsWith("stop-")) {
        qputenv("CP_TEST_RESUME", "online");
        direct.setDualScreen(false);
        direct.setAdaptive(scenario == "stop-rate");
        direct.setHevc(scenario == "stop-codec");
        QVERIFY(direct.connectSaved());
        QTRY_COMPARE(frames.size(), 1);
        direct.m_watchTimer.stop();
        direct.m_directWakeLock = true;
        direct.m_wakeLockSerial = direct.m_activePlan.value("serial").toString();
        bool nested = false;
        QTimer::singleShot(0, &direct, [&] {
            nested = direct.m_stopping && !direct.m_directWakeLock && !direct.m_scrcpy;
            direct.stop();
        });
        direct.restartVideo(scenario == "stop-rate" ? 18000000 : 0);
        QVERIFY(nested);
        const auto stopped = direct.m_revision;
        QTest::qWait(120);
        QCOMPARE(direct.m_revision, stopped);
        QCOMPARE(frames.size(), 1);
        QVERIFY(!direct.running() && !direct.m_scrcpy && !direct.m_reconnect.isActive());
        return;
    }
    if (scenario == "manual-drop" || scenario == "online-error") {
        qputenv("CP_TEST_RESUME", scenario == "manual-drop" ? "drop" : "exit");
        QVERIFY(direct.connectSaved(scenario == "manual-drop" ? id : QString()));
        QTRY_VERIFY(!direct.m_scrcpy);
        QVERIFY(!direct.m_reconnect.isActive() && frames.isEmpty());
        return;
    }
    if (scenario.startsWith("early-")) {
        if (scenario == "early-native") {
            qputenv("CLEARPHONE_DIRECT_CORE", "native");
            direct.setViewer(&host);
        }
        if (scenario == "early-resuming") {
            qputenv("CP_TEST_RESUME", "online");
            QVERIFY(direct.connectSaved());
            QTRY_COMPARE(frames.size(), 1);
            frames.clear();
            direct.suspendFor("offline");
        } else {
            QVERIFY(!direct.connectSaved()); // Initial discovery consumed delay 1.
        }
        QVERIFY(direct.m_reconnect.isActive());
        QCOMPARE(direct.m_attempts, 1);
        qputenv("CP_TEST_RESUME", scenario == "early-silent" ? "exit" : "drop");
        direct.m_reconnect.stop();
        // Trigger the real timeout handler synchronously, then take the
        // device offline before any queued player-finished handler runs.
        QVERIFY(QMetaObject::invokeMethod(&direct.m_reconnect, "timeout", Qt::DirectConnection));
        QVERIFY(direct.m_scrcpy && !direct.frameReady());
        QCOMPARE(direct.m_activePlan.value("native").toBool(), scenario == "early-native");
        qputenv("CP_TEST_RESUME", "offline");
        QTRY_VERIFY_WITH_TIMEOUT(direct.m_reconnect.isActive(), 4000);
        QCOMPARE(direct.m_reconnectId, id);
        QCOMPARE(direct.m_attempts, 2);
        QCOMPARE(direct.m_reconnect.interval(), 2000);
        QVERIFY(frames.isEmpty());
        if (scenario == "early-stop") {
            direct.stop();
            QVERIFY(!direct.m_reconnect.isActive() && !direct.connectSaved());
            return;
        }
        if (scenario == "early-lock") {
            qputenv("CP_TEST_RESUME", "locked");
            direct.m_reconnect.start(1);
            QTRY_VERIFY(direct.m_reconnectId.isEmpty());
            QVERIFY(!direct.m_scrcpy && !direct.m_reconnect.isActive());
            return;
        }
        if (scenario == "early-budget") {
            qputenv("CP_TEST_RESUME", "drop");
            for (int i = 2; i <= 5; ++i) {
                QCOMPARE(direct.m_reconnect.interval(), 1000 << (i - 1));
                direct.m_reconnect.stop();
                QVERIFY(QMetaObject::invokeMethod(&direct.m_reconnect, "timeout", Qt::DirectConnection));
                QVERIFY(direct.m_scrcpy);
                QTRY_VERIFY(!direct.m_scrcpy);
                QCOMPARE(direct.m_reconnect.isActive(), i < 5);
            }
            QCOMPARE(direct.m_attempts, 5);
            QVERIFY(frames.isEmpty());
            return;
        }
        qputenv("CP_TEST_RESUME", "other");
        direct.m_reconnect.start(1);
        QTRY_COMPARE(direct.m_attempts, 3);
        QVERIFY(!direct.m_scrcpy && frames.isEmpty());
        qputenv("CP_TEST_RESUME", "duplicate");
        direct.m_reconnect.start(1);
        QTRY_COMPARE_WITH_TIMEOUT(frames.size(), 1, 5000);
        QCOMPARE(direct.m_activePlan.value("profileId").toString(), id);
        QCOMPARE(direct.m_activePlan.value("serial").toString(), QString("adb-demo._adb-tls-connect._tcp"));
        QVERIFY(!direct.m_reconnect.isActive());
        QCOMPARE(direct.m_attempts, 3);
        return;
    }
    QVERIFY(!direct.connectSaved());
    QVERIFY(direct.m_reconnect.isActive());
    QVERIFY(direct.setPreference(id, false));
    QVERIFY(!direct.m_reconnect.isActive());
    QVERIFY(!direct.connectSaved());
    QVERIFY(direct.setPreference(id, true));
    qputenv("CP_TEST_RESUME", "locked");
    QVERIFY(!direct.connectSaved());
    QVERIFY(!direct.m_reconnect.isActive());
    qputenv("CP_TEST_RESUME", "other");
    QVERIFY(!direct.connectSaved());
    QVERIFY(direct.m_reconnect.isActive());
    qputenv("CP_TEST_RESUME", "duplicate");
    direct.m_reconnect.start(1);
    QTRY_VERIFY_WITH_TIMEOUT(direct.frameReady(), 4000);
    QCOMPARE(direct.m_activePlan.value("serial").toString(), QString("adb-demo._adb-tls-connect._tcp"));
    QVERIFY(direct.m_scrcpy->arguments().contains("--video-bit-rate=24000000"));
    QVERIFY(direct.m_scrcpy->arguments().contains("--video-codec=h264"));
    direct.probeLatency(120);
    QVERIFY(!direct.m_echo);
    direct.suspendFor("offline");
    QVERIFY(direct.m_reconnect.isActive());
    QVERIFY(direct.setAdaptive(true));
    direct.m_reconnect.start(1);
    QTRY_VERIFY_WITH_TIMEOUT(direct.frameReady(), 4000);
    direct.m_dockVisible = true;
    direct.m_windowTimer.stop();
    direct.m_watchTimer.stop();
    const int generation = direct.m_revision;
    for (int i = 0; i < 12 && generation == direct.m_revision; ++i) {
        direct.parseScrcpyLine("INFO: 100 fps");
        QTest::qWait(220);
    }
    QTRY_VERIFY_WITH_TIMEOUT(direct.frameReady() && generation != direct.m_revision, 4000);
    QVERIFY(direct.m_scrcpy->arguments().contains("--video-bit-rate=18000000"));
    QVERIFY(direct.m_scrcpy->arguments().contains("--max-fps=120"));
    direct.suspendFor("locked");
    QVERIFY(!direct.m_reconnect.isActive());
    QVERIFY(direct.setAdaptive(false));
    QVERIFY(direct.retry());
    QTRY_VERIFY(direct.frameReady());
    QVERIFY(direct.m_scrcpy->arguments().contains("--video-bit-rate=24000000"));
    direct.suspendFor("offline");
    QVERIFY(direct.m_reconnect.isActive());
    direct.stop();
    QVERIFY(!direct.m_reconnect.isActive());
    QVERIFY(!direct.connectSaved());
    direct.beginStandby({{"profileId", id}, {"auto", true}, {"remember", true}}, "offline");
    for (int attempt = 1; attempt <= 5; ++attempt) {
        QVERIFY(direct.m_reconnect.isActive());
        QCOMPARE(direct.m_reconnect.interval(), 1000 << (attempt - 1));
        direct.m_reconnect.stop();
        direct.scheduleReconnect(id);
    }
    QVERIFY(!direct.m_reconnect.isActive());
#endif
}

void ClearPhoneTests::nativeDirectQuality()
{
    DirectController direct(nullptr);
    QCOMPARE(direct.targetSize("native", "Physical size: 1440x3168"), 0);
    QCOMPARE(direct.targetSize("1080p", "Physical size: 1440x3168"), 1920);
    QCOMPARE(direct.nativeBitRate(120, "wireless"), 24000000);
    QCOMPARE(direct.nativeBitRate(120, "usb"), 40000000);
    QCOMPARE(direct.nativeBitRate(60, "wireless"), 16000000);
    QCOMPARE(direct.nativeBitRate(60, "usb"), 24000000);
    QCOMPARE(direct.nativeBitRate(30, "wireless"), 12000000);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto previous = qgetenv("LOCALAPPDATA");
    const auto restore = qScopeGuard([previous] {
        if (previous.isNull())
            qunsetenv("LOCALAPPDATA");
        else
            qputenv("LOCALAPPDATA", previous);
    });
    qputenv("LOCALAPPDATA", directory.path().toUtf8());
    DeviceStore store(directory.filePath("ClearPhone/devices.json"));
    const QString id(64, 'a');
    QVERIFY(store.remember({{"id", id}, {"name", "Test"}, {"mode", "wireless"},
                            {"res", "720p"}, {"fps", 30}, {"auto", true}}));
    {
        AppController app;
        QCOMPARE(app.direct()->savedProfile(id).value("res").toString(), QStringLiteral("720p"));
        app.setDirectQuality("native");
        QCOMPARE(app.direct()->savedProfile(id).value("res").toString(), QStringLiteral("native"));
        QCOMPARE(app.direct()->savedProfile(id).value("fps").toInt(), 30);
        app.setDirectFps(120);
        QCOMPARE(app.direct()->savedProfile(id).value("fps").toInt(), 120);
    }
    AppController reloaded;
    const auto saved = reloaded.direct()->savedProfile({});
    QCOMPARE(saved.value("res").toString(), QStringLiteral("native"));
    QCOMPARE(saved.value("fps").toInt(), 120);
}

void ClearPhoneTests::directFpsReadout()
{
    DirectController direct(nullptr);
    QQmlEngine engine;
    engine.rootContext()->setContextProperty("direct", &direct);
    QQmlComponent component(&engine, QUrl::fromLocalFile(
        QStringLiteral(CLEARPHONE_QML_DIR "/DirectDock.qml")));
    QScopedPointer<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    auto *window = qobject_cast<QQuickWindow *>(root.data());
    QVERIFY(window);
    window->resize(460, 500);
    window->show();
    const auto caption = [window] {
#ifdef Q_OS_WIN
        // Offscreen window IDs are synthetic, so only Qt has the caption.
        if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
            return window->title();
        wchar_t text[128]{};
        GetWindowTextW(reinterpret_cast<HWND>(window->winId()), text, 128);
        return QString::fromWCharArray(text);
#else
        return window->title();
#endif
    };
    QSignalSpy changes(&direct, &DirectController::renderFpsChanged);
    QSignalSpy status(&direct, &DirectController::statusChanged);
    direct.parseScrcpyLine("INFO: 60 fps");
    QCOMPARE(direct.renderFps(), -1);
    direct.m_running = direct.m_frameReady = direct.m_dockVisible = true;
    direct.parseScrcpyLine("INFO: 117 fps (+3 frames skipped)\r\n");
    emit direct.statusChanged();
    emit direct.dockChanged();
    status.clear();
    QTRY_VERIFY(caption().endsWith(QStringLiteral("渲染 117 FPS")));
    direct.parseScrcpyLine("INFO: 117 fps");
    direct.parseScrcpyLine("[server] INFO: 120 fps");
    direct.parseScrcpyLine("INFO: 120 fps limit");
    QCOMPARE(changes.count(), 1);
    QCOMPARE(status.count(), 0);

    window->resize(240, 400);
    QTRY_VERIFY(caption().startsWith("117 FPS"));
    direct.parseScrcpyLine("INFO: 0 fps");
    QTRY_VERIFY(caption().startsWith("0 FPS"));
    direct.m_phoneActive = true;
    emit direct.statusChanged();
    QTRY_VERIFY(!caption().contains("FPS"));
    direct.m_phoneActive = false;
    emit direct.statusChanged();
    direct.m_fpsDeadline.setRemainingTime(0);
    direct.m_paused = true;
    QVERIFY(QMetaObject::invokeMethod(&direct.m_watchTimer, "timeout"));
    QCOMPARE(direct.renderFps(), -1);
    QTRY_VERIFY(caption().startsWith(QStringLiteral("— FPS")));
    direct.parseScrcpyLine("INFO: 58 fps");
    QCOMPARE(direct.renderFps(), -1);
    direct.m_paused = false;
    direct.parseScrcpyLine("INFO: 59 fps");
    QCOMPARE(direct.renderFps(), 59);
    direct.releaseViewer();
    QCOMPARE(direct.renderFps(), -1);
}

void ClearPhoneTests::nativeProtocol()
{
    using namespace clearphone::native;
    const auto parse = [](const char *hex) { return Header::parse(QByteArray::fromHex(hex).data()); };
    auto session = parse("800000010000043800000960");
    QVERIFY(session.session && session.valid());
    QCOMPARE(session.width, 1080U);
    QCOMPARE(session.height, 2400U);
    QCOMPARE(session.length, 0U);
    QVERIFY(!parse("800000000000000000000960").valid());
    QVERIFY(!parse("0000000000000000ffffffff").valid());
    QVERIFY(!parse("000000000000000000000000").valid());
    QVERIFY(parse("400000000000000000000022").config);
    const auto key = parse("200000000000123400000321");
    QVERIFY(key.key && !key.config && key.valid());
    QCOMPARE(key.pts, 0x1234);
    QCOMPARE(key.length, 0x321U);

    const QSize portrait(1080, 2400);
    const QSize area(800, 800);
    QCOMPARE(viewport(area, portrait), QRect(220, 0, 360, 800));
    QCOMPARE(viewport(area, portrait.transposed()), QRect(0, 220, 800, 360));
    QVERIFY(pointerMessage(portrait, area, {100, 50}, 0).isEmpty());
    QCOMPARE(pointerMessage(portrait, area, {400, 400}, 0).toHex(),
             QByteArray("0200fffffffffffffffe0000021c000004b004380960ffff0000000000000000"));
    QCOMPARE(pointerMessage(portrait, area, {400, 400}, 0, -120).toHex(),
             QByteArray("030000021c000004b0043809600000f80000000000"));
    QCOMPARE(pointerMessage(portrait, area, {900, 900}, 1).mid(10, 8).toHex(),
             QByteArray("000004370000095f"));

    const auto old = qgetenv("CLEARPHONE_DIRECT_CORE");
    const auto restore = qScopeGuard([old] {
        if (old.isNull())
            qunsetenv("CLEARPHONE_DIRECT_CORE");
        else
            qputenv("CLEARPHONE_DIRECT_CORE", old);
    });
    QWindow host;
    DirectController direct(nullptr);
    direct.setViewer(&host);
    qunsetenv("CLEARPHONE_DIRECT_CORE");
    QVERIFY(direct.useNative({}));
    qputenv("CLEARPHONE_DIRECT_CORE", "stable");
    QVERIFY(!direct.useNative({}));
    qputenv("CLEARPHONE_DIRECT_CORE", "other");
    QVERIFY(!direct.useNative({}));
    qputenv("CLEARPHONE_DIRECT_CORE", "native");
    QVERIFY(direct.useNative({}));
    QVERIFY(!direct.useNative({{"stableRetry", true}}));

    // Force the stable retry to stop at component discovery, before any
    // real device access. A failed retry must not re-enter native startup.
    direct.m_available = false;
    direct.m_running = true;
    direct.m_activePlan = {{"native", true}, {"mode", "usb"}, {"serial", "SYNTHETIC"}};
    QSignalSpy ended(&direct, &DirectController::viewEnded);
    direct.restartVideo();
    QTRY_COMPARE(ended.size(), 1);
    QVERIFY(!direct.running());
    QVERIFY(!direct.m_scrcpy);
    QVERIFY(direct.notice().contains(QStringLiteral("稳定内核")));
    direct.restartVideo();
    direct.stop();
    QCoreApplication::processEvents();
    QCOMPARE(ended.size(), 1);
}

void ClearPhoneTests::nativeResumeFallback_data()
{
    QTest::addColumn<QString>("mode");
    QTest::addColumn<QByteArray>("fallbackState");
    for (const QString &mode : {QStringLiteral("usb"), QStringLiteral("wireless")}) {
        QTest::newRow(qPrintable(mode + "-retry")) << mode << QByteArray("offline");
        QTest::newRow(qPrintable(mode + "-early-exit")) << mode << QByteArray("exit");
        QTest::newRow(qPrintable(mode + "-success")) << mode << QByteArray("online");
    }
    QTest::newRow("wireless-hevc") << QStringLiteral("wireless") << QByteArray("hevc");
    QTest::newRow("wireless-timeout") << QStringLiteral("wireless") << QByteArray("timeout");
}

void ClearPhoneTests::nativeResumeFallback()
{
#ifdef Q_OS_WIN
    QFETCH(QString, mode);
    QFETCH(QByteArray, fallbackState);
    const bool hevc = fallbackState == "hevc";
    const bool mustRetry = fallbackState != "online" && !hevc;
    const auto previous = qgetenv("CP_TEST_RESUME");
    const auto core = qgetenv("CLEARPHONE_DIRECT_CORE");
    const auto restore = qScopeGuard([previous, core] {
        if (previous.isNull())
            qunsetenv("CP_TEST_RESUME");
        else
            qputenv("CP_TEST_RESUME", previous);
        if (core.isNull())
            qunsetenv("CLEARPHONE_DIRECT_CORE");
        else
            qputenv("CLEARPHONE_DIRECT_CORE", core);
    });
    qputenv("CP_TEST_RESUME", "online");
    qputenv("CLEARPHONE_DIRECT_CORE", "native");
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkdir("scrcpy"));
    const auto stub = QDir(QCoreApplication::applicationDirPath()).filePath("SyntheticAdb.exe");
    DeviceStore store(directory.filePath("devices.json"));
    QWindow host;
    DirectController direct(&store);
    direct.setViewer(&host);
    direct.setDualScreen(true);
    direct.setSoftwareDecoding(true);
    direct.setHevc(hevc);
    direct.m_root = directory.path();
    direct.m_available = true;
    direct.m_adbPath = direct.m_scrcpyPath = stub;
    direct.m_serverPath = directory.filePath("unused-server");
    direct.m_adbServer = new QProcess(&direct);
    direct.m_adbServer->start(stub, {"--wait"});
    QVERIFY(direct.m_adbServer->waitForStarted());
    direct.m_adbPort = 1; // No socket is opened. SyntheticAdb rejects all pushes.

    const QString profile = store.identify(mode, "DEMO123", {}, {});
    const QVariantMap original{{"mode", mode}, {"serial", "OLD"}, {"profileId", profile},
                               {"res", "native"}, {"fps", 120}, {"audio", "phone"},
                               {"dualScreen", true}, {"remember", true}, {"auto", false}};
    direct.beginStandby(original, "offline");
    QSignalSpy ended(&direct, &DirectController::viewEnded);
    QSignalSpy ready(&direct, &DirectController::firstFrame);
    QVERIFY(direct.retry());
    QVERIFY(direct.m_activePlan.value("native").toBool());
    QCOMPARE(direct.m_scrcpy->arguments().contains("--video-codec=h265"), hevc);
    QVERIFY(direct.m_activePlan.value("resuming").toBool());
    QVERIFY(direct.running() && !direct.paused() && !direct.canRetry());

    // Native startup fails with exit code 3. Change what the next ADB
    // enumeration sees before the queued stable retry runs.
    if (mustRetry) {
        bool notified = false;
        QObject observer;
        connect(&direct, &DirectController::statusChanged, &observer, [&] {
            if (direct.running() && direct.paused() && direct.canRetry() && !direct.frameReady())
                notified = true;
        });
        qputenv("CP_TEST_RESUME", fallbackState);
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), 1, fallbackState == "timeout" ? 16000 : 5000);
        QVERIFY(!direct.m_scrcpy);
        QVERIFY(direct.running() && direct.paused() && direct.canRetry());
        QVERIFY(!direct.frameReady() && notified);
        QVERIFY(direct.error().isEmpty());
        QVERIFY(direct.notice().contains(QStringLiteral("恢复直控")));
        QCOMPARE(direct.m_standbyPlan, original);
        QVERIFY(ready.isEmpty());
        qputenv("CP_TEST_RESUME", "other");
        QVERIFY(!direct.retry());
        QVERIFY(direct.paused() && direct.canRetry());
        QCOMPARE(direct.m_standbyPlan, original);
        qputenv("CP_TEST_RESUME", "online");
        QVERIFY(direct.retry());
    }
    QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 5000);
    QCOMPARE(ended.size(), int(mustRetry));
    QVERIFY(direct.running() && direct.frameReady() && !direct.paused() && !direct.canRetry());
    QVERIFY(direct.m_scrcpy && direct.m_scrcpy->program() == stub);
    QVERIFY(direct.m_scrcpy->arguments().contains("--hwdec=disabled"));
    QVERIFY(direct.m_scrcpy->arguments().contains("--video-codec=h264"));
    QCOMPARE(direct.m_activePlan.value("h264Retry").toBool(), hevc);
    QCOMPARE(direct.hevc(), hevc);
    QCOMPARE(direct.m_activePlan.value("rate").toInt(), mode == "usb" ? 40000000 : 24000000);
    QVERIFY(direct.m_activePlan.value("stableRetry").toBool());
    QVERIFY(direct.m_activePlan.value("resuming").toBool());
    QVERIFY(!direct.m_activePlan.value("native").toBool());
    QCOMPARE(direct.m_activePlan.value("serial").toString(),
             mode == "usb" ? QString("SYNTHETIC") : QString("192.0.2.1:4567"));
    for (const auto &key : {"profileId", "mode", "res", "fps", "audio", "dualScreen", "remember", "auto"})
        QCOMPARE(direct.m_activePlan.value(key), original.value(key));
    QVERIFY(store.list().isEmpty());
#else
    QSKIP("Windows only");
#endif
}

void ClearPhoneTests::directWindowLayout()
{
#ifdef Q_OS_WIN
    if (QGuiApplication::platformName() != "windows")
        QSKIP("Requires native Windows child windows");
    QWindow host;
    host.resize(400, 700);
    const auto parent = reinterpret_cast<HWND>(host.winId());
    const HWND child = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 0, 0, 1, 1,
                                      parent, nullptr, nullptr, nullptr);
    QVERIFY(child);
    int moves = 0;
    const auto cleanup = qScopeGuard([child] { DestroyWindow(child); });
    QVERIFY(SetWindowSubclass(child, [](HWND hwnd, UINT msg, WPARAM w, LPARAM l,
                                       UINT_PTR, DWORD_PTR data) -> LRESULT {
        if (msg == WM_WINDOWPOSCHANGING)
            ++*reinterpret_cast<int *>(data);
        return DefSubclassProc(hwnd, msg, w, l);
    }, 1, reinterpret_cast<DWORD_PTR>(&moves)));
    DirectController direct(nullptr);
    direct.setViewer(&host);
    direct.m_videoHandle = quintptr(child);
    direct.m_videoSize = QSize(1080, 2400);
    direct.layoutViewer();
    QVERIFY(moves > 0);
    moves = 0;
    for (int i = 0; i < 100; ++i)
        direct.layoutViewer();
    QCOMPARE(moves, 0);
    direct.m_phoneActive = true;
    direct.layoutViewer();
    QVERIFY(!(GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE));
    direct.m_phoneActive = false;
    direct.layoutViewer();
    QVERIFY(GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE);
    RECT bounds{};
    QVERIFY(GetClientRect(child, &bounds));
    RECT client{};
    QVERIFY(GetClientRect(parent, &client));
    QCOMPARE(bounds.right, client.right);
    QCOMPARE(bounds.bottom, client.bottom - qRound(direct.dockHeight() * host.devicePixelRatio()));
    direct.m_videoHandle = 0;
#else
    QSKIP("Windows only");
#endif
}

void ClearPhoneTests::savedDirectAudio()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto previous = qgetenv("LOCALAPPDATA");
    const auto restore = qScopeGuard([previous] {
        if (previous.isNull())
            qunsetenv("LOCALAPPDATA");
        else
            qputenv("LOCALAPPDATA", previous);
    });
    qputenv("LOCALAPPDATA", directory.path().toUtf8());
    DeviceStore store(directory.filePath("ClearPhone/devices.json"));
    const QString id(64, 'a');
    QVERIFY(store.remember({{"id", id}, {"name", "Test"}, {"mode", "wireless"},
                            {"fps", 120}, {"auto", true}, {"audio", "phone"}}));
    {
        AppController app;
        app.setDirectAudio("pc");
        const auto profile = app.profiles().first().toMap();
        QCOMPARE(profile.value("audio").toString(), QStringLiteral("pc"));
        QVERIFY(profile.value("detail").toString().contains(QStringLiteral("电脑")));
        QCOMPARE(profile.value("fps").toInt(), 120);
        QVERIFY(profile.value("auto").toBool());
    }
    // Reproduce a v0.13.7 settings.ini that disagrees with devices.json.
    AppController reloaded;
    QCOMPARE(reloaded.directAudio(), QStringLiteral("pc"));
    auto *direct = reloaded.direct();
    QCOMPARE(direct->savedProfile(id).value("audio").toString(), QStringLiteral("pc"));
    QCOMPARE(direct->savedProfile({}).value("audio").toString(), QStringLiteral("pc"));
    QCOMPARE(DirectAudio::arguments(direct->savedProfile(id).value("audio").toString()),
             QStringList({"--audio-source=output", "--require-audio"}));
    direct->beginStandby(direct->savedProfile(id), "offline");
    reloaded.setDirectAudio("phone");
    QCOMPARE(direct->m_standbyPlan.value("audio").toString(), QStringLiteral("phone"));
    QCOMPARE(direct->savedProfile({}).value("audio").toString(), QStringLiteral("phone"));
    QCOMPARE(DirectAudio::arguments(direct->savedProfile(id).value("audio").toString()),
             QStringList({"--no-audio"}));
    QVERIFY(reloaded.profiles().first().toMap().value("detail").toString().contains(QStringLiteral("手机")));
}

void ClearPhoneTests::directAudioFailure()
{
    DeviceStore store;
    DirectController direct(&store);
    QSignalSpy opened(&direct, &DirectController::firstFrame);
    QSignalSpy failure(&direct, &DirectController::audioFailed);
    const QString id(64, 'b');
    const QVariantMap plan{{"profileId", id}, {"mode", "usb"}, {"remember", true}, {"audio", "pc"}};
    direct.m_running = true;
    direct.m_activePlan = plan;
    direct.parseScrcpyLine("INFO: Texture: 1080x2400");
    direct.parseScrcpyLine("[server] WARN: Failed to start audio capture, retrying...");
    QVERIFY(!direct.frameReady());
    QVERIFY(opened.isEmpty());
    QVERIFY(failure.isEmpty());
    QVERIFY(store.find(id).isEmpty());
    direct.parseScrcpyLine("WARN: Demuxer 'audio': stream explicitly disabled by the device");
    QCOMPARE(failure.size(), 1);
    QVERIFY(!direct.running());
    QVERIFY(direct.error().contains(QStringLiteral("电脑声音转发失败")));
    QVERIFY(store.find(id).isEmpty());
    direct.stop();
    direct.m_activePlan = plan;
    direct.m_running = true;
    direct.parseScrcpyLine("INFO: Texture: 1080x2400");
    direct.processFinished(1);
    QCOMPARE(failure.size(), 2);
    QVERIFY(!direct.running());
    direct.stop();
    QVERIFY(DirectAudio::isFailure("ERROR: Could not open audio device: No available audio device"));
    QVERIFY(DirectAudio::isFailure("[server] ERROR: Audio capture error"));
    QVERIFY(!DirectAudio::isFailure("INFO: Using audio encoder: 'c2.android.opus.encoder'"));
    direct.m_activePlan = {{"audio", "phone"}};
    direct.m_running = true;
    direct.parseScrcpyLine("INFO: Texture: 1080x2400");
    QCOMPARE(opened.size(), 1);
    QVERIFY(direct.frameReady());
}

void ClearPhoneTests::directAudioPlayback()
{
#ifdef Q_OS_WIN
    const auto device = QMediaDevices::defaultAudioOutput();
    if (device.isNull())
        QSKIP("No Windows audio output device");
    QAudioSink sink(device, device.preferredFormat());
    QIODevice *output = sink.start();
    QVERIFY(output);
    const QByteArray silence(sink.bufferSize(), '\0');
    QVERIFY(output->write(silence) > 0);
    const auto pid = QCoreApplication::applicationPid();
    QTRY_VERIFY(DirectAudio::hasPlayback(pid));
    QVERIFY(!DirectAudio::hasPlayback(0));
    QVERIFY(!DirectAudio::hasPlayback(0xffffffff));
    DirectController direct(nullptr);
    direct.m_running = true;
    direct.m_activePlan = {{"audio", "pc"}};
    direct.m_audioReady = true;
    direct.parseScrcpyLine("INFO: Texture: 1080x2400");
    QVERIFY(direct.frameReady());
    direct.parseScrcpyLine("ERROR: Audio stream error: device failed");
    QVERIFY(!direct.running());
    QVERIFY(!direct.frameReady());
#else
    QSKIP("Windows audio session test");
#endif
}

void ClearPhoneTests::liveAudioSwitch()
{
#ifdef Q_OS_WIN
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto file = dir.filePath("port");
    const auto event = "ClearPhoneAudio-" + QByteArray::number(QCoreApplication::applicationPid());
    HANDLE stop = CreateEventA(nullptr, TRUE, FALSE, event.constData());
    QVERIFY(stop);
    qputenv("CP_REPLAY_STOP", event);
    qputenv("CP_TEST_AUDIO_PORT", file.toLocal8Bit());
    const auto cleanup = qScopeGuard([&] {
        SetEvent(stop);
        CloseHandle(stop);
        qunsetenv("CP_REPLAY_STOP");
        qunsetenv("CP_TEST_AUDIO_PORT");
    });
    DirectController direct(nullptr);
    direct.m_running = true;
    direct.m_activePlan = {{"serial", "SYNTHETIC"}, {"audio", "phone"}};
    direct.m_bridgePlan = direct.m_activePlan;
    direct.m_adbPath = QDir(QCoreApplication::applicationDirPath()).filePath("SyntheticAdb.exe");
    auto *video = direct.m_scrcpy = new QProcess(&direct);
    const auto revision = direct.m_revision;
    QSignalSpy failure(&direct, &DirectController::audioFailed);
    QSignalSpy opened(&direct, &DirectController::firstFrame);
    QVERIFY(!direct.setAudioPreference("pc"));
    direct.parseScrcpyLine("INFO: Texture: 1080x2400");
    QVERIFY(!direct.setAudioPreference("invalid"));
    const auto player = direct.m_scrcpyPath;
    direct.m_scrcpyPath = dir.filePath("missing.exe");
    QVERIFY(direct.setAudioPreference("pc"));
    QTRY_COMPARE(failure.size(), 1);
    QVERIFY(direct.frameReady());
    QCOMPARE(direct.audioPreference(), "phone");
    direct.m_scrcpyPath = player;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty("direct", &direct);
    QQmlComponent component(&engine, QUrl::fromLocalFile(
        QStringLiteral(CLEARPHONE_QML_DIR "/DirectDock.qml")));
    QScopedPointer<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    auto *window = qobject_cast<QQuickWindow *>(root.data());
    QVERIFY(window);
    window->resize(360, 500);
    window->show();
    auto *toggle = findQuickItemByObjectName(window->contentItem(), "directAudioToggle");
    QVERIFY(toggle);
    QTRY_VERIFY(toggle->width() > 0 && toggle->property("enabled").toBool());
    auto clickAudio = [&] {
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          toggle->mapToScene(toggle->boundingRect().center()).toPoint());
    };
    if (QMediaDevices::defaultAudioOutput().isNull())
        QSKIP("No Windows audio output device");

    clickAudio();
    QVERIFY(direct.checkingAudio());
    QVERIFY(!toggle->property("enabled").toBool());
    QVERIFY(!direct.setAudioPreference("pc"));
    QCOMPARE(direct.audioPreference(), "phone");
    QTRY_VERIFY(QFile::exists(file));
    QFile portFile(file);
    QVERIFY(portFile.open(QIODevice::ReadOnly));
    const auto port = portFile.readAll().toUShort();
    portFile.close();
    QVERIFY(port > 0);
    QTcpSocket stream;
    QTRY_VERIFY_WITH_TIMEOUT(([&] {
        if (stream.state() == QAbstractSocket::ConnectedState)
            return true;
        stream.connectToHost(QHostAddress::LocalHost, port);
        return stream.waitForConnected(200);
    })(), 3000);
    stream.write(QByteArray("SYNTHETIC").leftJustified(64, '\0') + "opus");
    const auto head = QByteArray::fromHex("4f707573486561640102000080bb0000000000");
    QDataStream packets(&stream);
    packets << quint64(1ULL << 62) << quint32(head.size());
    stream.write(head);
    for (int i = 0; i < 150 && direct.checkingAudio(); ++i) {
        packets << quint64(i * 20000) << quint32(3);
        stream.write("\xf8\xff\xfe", 3);
        QTest::qWait(20);
        direct.checkPlayback();
    }
    QCOMPARE(direct.audioPreference(), "pc");
    QCOMPARE(direct.m_bridgePlan.value("audio").toString(), "pc");
    QCOMPARE(direct.m_activePlan.value("audio").toString(), "pc");
    QVERIFY(toggle->property("enabled").toBool());
    clickAudio();
    QVERIFY(!direct.m_audioProcess);
    QCOMPARE(direct.m_activePlan.value("audio").toString(), "phone");
    QCOMPARE(direct.m_bridgePlan.value("audio").toString(), "phone");
    QCOMPARE(direct.m_revision, revision);
    QCOMPARE(direct.m_scrcpy, video);
    QCOMPARE(opened.size(), 1);
    QCOMPARE(failure.size(), 1);
    QVERIFY(direct.frameReady());
    QVERIFY(direct.setAudioPreference("pc"));
    direct.stop();
    QVERIFY(!direct.m_audioProcess);
    QVERIFY(!direct.checkingAudio());
    QCOMPARE(direct.audioPreference(), "phone");
#else
    QSKIP("Windows playback test");
#endif
}

void ClearPhoneTests::closeDuringAdbStartup()
{
#ifdef Q_OS_WIN
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkdir("scrcpy"));
    DirectController direct(nullptr);
    // A local process that never opens the requested ADB server port.
    direct.m_root = directory.path();
    direct.m_available = true;
    direct.m_adbPath = qEnvironmentVariable("SystemRoot") + "/System32/where.exe";
    bool closed = false;
    QTimer::singleShot(0, &direct, [&] {
        closed = true;
        direct.close();
    });
    QVERIFY(!direct.ensureAdb());
    QVERIFY(closed);
    QVERIFY(!direct.m_adbServer);
    QCOMPARE(direct.m_adbPort, 0);
#endif
}

void ClearPhoneTests::lanEmulatorFlow()
{
#ifdef Q_OS_WIN
    const QString serial = qEnvironmentVariable("CLEARPHONE_EMULATOR_SERIAL");
    const QString codeFile = qEnvironmentVariable("CLEARPHONE_LAN_CODE_FILE");
    if (serial.isEmpty() || codeFile.isEmpty()) {
        QSKIP("Set CLEARPHONE_EMULATOR_SERIAL and CLEARPHONE_LAN_CODE_FILE "
              "to run the LAN emulator test");
    }

    const QString root = QDir(QCoreApplication::applicationDirPath())
                             .absoluteFilePath(QStringLiteral("../../.."));
    const QString adb = QDir(root).filePath(QStringLiteral("scrcpy/adb.exe"));
    QVERIFY2(QFileInfo::exists(adb), qPrintable(adb));
    const auto adbShell = [&](const QStringList &arguments) {
        QProcess process;
        process.start(adb, QStringList{QStringLiteral("-s"), serial, QStringLiteral("shell")}
                               + arguments);
        if (!process.waitForFinished(20000))
            return QString();
        return QString::fromUtf8(process.readAllStandardOutput());
    };
    const auto foregroundPackage = [&]() {
        const QString dump = adbShell({QStringLiteral("dumpsys"), QStringLiteral("activity"),
                                       QStringLiteral("activities")});
        const QRegularExpressionMatch top = QRegularExpression(
            QStringLiteral("topResumedActivity=.*?\\s([a-zA-Z0-9_.]+)/")).match(dump);
        if (top.hasMatch())
            return top.captured(1);
        const QRegularExpressionMatch focus =
            QRegularExpression(QStringLiteral("mCurrentFocus=.*?\\s([a-zA-Z0-9_.]+)/"))
                .match(dump);
        return focus.hasMatch() ? focus.captured(1) : QString();
    };
    const auto focusedWindow = [&]() {
        const QString dump =
            adbShell({QStringLiteral("dumpsys"), QStringLiteral("window")});
        const QRegularExpressionMatch match =
            QRegularExpression(QStringLiteral("mCurrentFocus=Window\\{[^}]*\\s(\\S+/\\S+)\\}"))
                .match(dump);
        return match.hasMatch() ? match.captured(1) : QString();
    };
    const auto uiNodeBounds = [&](const QString &xmlLabel) {
        for (int attempt = 0; attempt < 4; ++attempt) {
            adbShell({QStringLiteral("uiautomator"), QStringLiteral("dump"),
                      QStringLiteral("/sdcard/clearphone-ui.xml")});
            const QString xml =
                adbShell({QStringLiteral("cat"), QStringLiteral("/sdcard/clearphone-ui.xml")});
            int labelIndex =
                xml.indexOf(QStringLiteral("text=\"") + xmlLabel + QLatin1Char('"'));
            if (labelIndex < 0) {
                const QString localized = xmlLabel == "System" ? QStringLiteral("系统") : QStringLiteral("显示");
                labelIndex = xml.indexOf(QStringLiteral("text=\"") + localized + QLatin1Char('"'));
            }
            if (xml.isEmpty())
                break;
            if (labelIndex >= 0) {
                const int nodeStart = xml.lastIndexOf(QStringLiteral("<node"), labelIndex);
                const int nodeEnd = xml.indexOf(QLatin1Char('>'), labelIndex);
                if (nodeStart >= 0 && nodeEnd > nodeStart) {
                    const QRegularExpressionMatch bounds =
                        QRegularExpression(QStringLiteral(
                            "bounds=\"\\[(\\d+),(\\d+)\\]\\[(\\d+),(\\d+)\\]\""))
                            .match(xml.mid(nodeStart, nodeEnd - nodeStart));
                    if (bounds.hasMatch())
                        return QRect(bounds.captured(1).toInt(), bounds.captured(2).toInt(),
                                     bounds.captured(3).toInt() - bounds.captured(1).toInt(),
                                     bounds.captured(4).toInt() - bounds.captured(2).toInt());
                }
            }
            QTest::qWait(700);
        }
        return QRect();
    };
    const auto setAccessibility = [&](bool enabled) {
        const auto run = [&](const QString &command) {
            QProcess process;
            process.start(adb, QStringList{QStringLiteral("-s"), serial,
                                           QStringLiteral("shell"), command});
            process.waitForFinished(6000);
        };
        run(enabled ? QStringLiteral("settings put secure enabled_accessibility_services "
                                     "net.clearphone.mirror.link121/net.clearphone.mirror.TouchService")
                    : QStringLiteral("settings put secure enabled_accessibility_services ''"));
        run(enabled ? QStringLiteral("settings put secure accessibility_enabled 1")
                    : QStringLiteral("settings put secure accessibility_enabled 0"));
    };

    const CryptoIdentity identity = generateCryptoIdentity();
    QVERIFY(identity.isValid());
    QSslConfiguration serverConfiguration = QSslConfiguration::defaultConfiguration();
    serverConfiguration.setLocalCertificate(identity.certificate);
    serverConfiguration.setPrivateKey(identity.privateKey);
    serverConfiguration.setPeerVerifyMode(QSslSocket::VerifyNone);
    serverConfiguration.setProtocol(QSsl::TlsV1_2OrLater);
    QSslServer server;
    server.setSslConfiguration(serverConfiguration);
    server.setHandshakeTimeout(4000);
    QVERIFY(server.listen(QHostAddress::Any, 0));
    QVERIFY(server.serverPort() >= 1024);

    QByteArray tokenBytes(20, Qt::Uninitialized);
    for (int i = 0; i < tokenBytes.size(); ++i)
        tokenBytes[i] = static_cast<char>(QRandomGenerator::system()->bounded(256));
    const QString token = QString::fromLatin1(tokenBytes.toHex());
    const QString code = QStringLiteral("CP03R|10.0.2.2|%1|%2|%3")
                             .arg(server.serverPort())
                             .arg(identity.pin, token);
    QFile file(codeFile);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(code.toUtf8());
    file.close();

    QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 240000);
    QScopedPointer<QSslSocket> control(
        qobject_cast<QSslSocket *>(server.nextPendingConnection()));
    QVERIFY(control);
    QTRY_VERIFY_WITH_TIMEOUT(control->isEncrypted(), 6000);
    QByteArray controlBuffer;
    QJsonObject message;
    QVERIFY(readJsonMessage(control.data(), controlBuffer, message));
    QCOMPARE(message.value(QStringLiteral("role")).toString(), QStringLiteral("control"));
    QCOMPARE(message.value(QStringLiteral("token")).toString(), token);
    control->write(jsonLine({{QStringLiteral("event"), QStringLiteral("accepted")}}));
    control->flush();
    QVERIFY(readJsonUntil(control.data(), controlBuffer, message, [](const QJsonObject &value) {
        return value.value(QStringLiteral("event")).toString() == QStringLiteral("connected");
    }, 6000));
    control->write(jsonLine({{QStringLiteral("type"), QStringLiteral("config")},
                             {QStringLiteral("quality"), QStringLiteral("1080p")},
                             {QStringLiteral("fps"), 60}}));
    control->write(jsonLine({{QStringLiteral("type"), QStringLiteral("video")}}));
    control->flush();

    QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 8000);
    QScopedPointer<QSslSocket> videoSocket(
        qobject_cast<QSslSocket *>(server.nextPendingConnection()));
    QVERIFY(videoSocket);
    QTRY_VERIFY_WITH_TIMEOUT(videoSocket->isEncrypted(), 6000);
    QByteArray videoControlBuffer;
    QVERIFY(readJsonMessage(videoSocket.data(), videoControlBuffer, message));
    QCOMPARE(message.value(QStringLiteral("role")).toString(), QStringLiteral("video"));
    QCOMPARE(message.value(QStringLiteral("token")).toString(), token);
    videoSocket->write(jsonLine({{QStringLiteral("event"), QStringLiteral("accepted")}}));
    videoSocket->flush();

    QByteArray videoBuffer;
    quint32 epoch = 0;
    QStringList androidNotices;
    QElapsedTimer videoTimer;
    videoTimer.start();
    while (videoTimer.elapsed() < 30000) {
        controlBuffer.append(control->readAll());
        for (;;) {
            const qsizetype newline = controlBuffer.indexOf('\n');
            if (newline < 0)
                break;
            const QByteArray line = controlBuffer.left(newline).trimmed();
            controlBuffer.remove(0, newline + 1);
            const QJsonObject notice = QJsonDocument::fromJson(line).object();
            if (!notice.isEmpty())
                androidNotices.append(QString::fromUtf8(line));
        }
        if (videoBuffer.size() >= 4) {
            const quint32 length = readU32(videoBuffer, 0);
            if (length > 0 && videoBuffer.size() >= static_cast<qsizetype>(4 + length)) {
                const QByteArray body = videoBuffer.mid(4, static_cast<qsizetype>(length));
                videoBuffer.remove(0, static_cast<qsizetype>(4 + length));
                const quint8 kind = static_cast<quint8>(body.at(0));
                if ((kind == 1 || kind == 2) && body.size() >= 13) {
                    epoch = readU32(body, 1);
                    if (epoch != 0)
                        break;
                }
                continue;
            }
        }
        videoSocket->waitForReadyRead(50);
        videoBuffer.append(videoSocket->readAll());
    }
    if (epoch == 0)
        qWarning().noquote() << "Android control:" << androidNotices.join('\n');
    QVERIFY2(epoch > 0, "No Android video frame arrived");

    const auto waitForCapability = [&](bool ready, int timeoutMs) {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < timeoutMs) {
            control->write(jsonLine({{QStringLiteral("type"), QStringLiteral("ping")}}));
            control->flush();
            QJsonObject reply;
            if (!readJsonUntil(control.data(), controlBuffer, reply,
                               [](const QJsonObject &value) {
                                   const QString event =
                                       value.value(QStringLiteral("event")).toString();
                                   return event == QStringLiteral("keepalive")
                                       || event == QStringLiteral("status");
                               },
                               1500)) {
                continue;
            }
            const int reportedEpoch = reply.value(QStringLiteral("epoch")).toInt();
            if (reportedEpoch > 0)
                epoch = static_cast<quint32>(reportedEpoch);
            if (reply.value(QStringLiteral("touch")).toBool() == ready
                && reply.value(QStringLiteral("nav")).toBool() == ready) {
                return true;
            }
        }
        return false;
    };
    setAccessibility(true);
    QVERIFY2(waitForCapability(true, 20000),
             "Android did not report touch ready after video frames started");
    setAccessibility(false);
    QVERIFY2(waitForCapability(false, 12000),
             "Android kept reporting touch after accessibility was disabled");
    setAccessibility(true);
    QVERIFY2(waitForCapability(true, 15000),
             "Android did not restore touch after accessibility was enabled");

    // Keep this check on one stable window: API 37 emulators can drop injected
    // input while Settings is still completing an activity transition.
    adbShell({QStringLiteral("am"), QStringLiteral("start"), QStringLiteral("-a"),
              QStringLiteral("android.settings.SETTINGS"), QStringLiteral("-f"),
              QStringLiteral("0x10008000")});
    QTRY_COMPARE_WITH_TIMEOUT(foregroundPackage(), QStringLiteral("com.android.settings"), 6000);
    QVERIFY2(waitForCapability(true, 6000),
             "Android dropped touch after switching to Settings");
    QTRY_VERIFY_WITH_TIMEOUT(
        focusedWindow().startsWith(QStringLiteral("com.android.settings/")), 8000);
    QTest::qWait(6000);
    QVERIFY2(waitForCapability(true, 6000),
             "Android did not keep touch ready on the Settings page");
    const QRect beforeDrag = uiNodeBounds(QStringLiteral("Display &amp; touch"));
    // Some Android 12 builds expose no accessibility root while a projection
    // is active. In that case compare the same Settings row pixels after an
    // upward translation, keeping the original >150 px movement requirement.
    const auto screenshot = [&] {
        QProcess p;
        p.start(adb, {"-s", serial, "exec-out", "screencap", "-p"});
        if (!p.waitForFinished(6000))
            return QImage();
        return QImage::fromData(p.readAllStandardOutput(), "PNG").convertToFormat(QImage::Format_RGB32);
    };
    const QImage before = beforeDrag.isValid() ? QImage() : screenshot();
    QVERIFY2(beforeDrag.isValid() || !before.isNull(), "Settings not measurable before drag");
    const QRect beforeBottom = uiNodeBounds(QStringLiteral("System"));
    const auto touch = [&](QJsonObject event) {
        event.insert(QStringLiteral("type"), QStringLiteral("touch"));
        event.insert(QStringLiteral("epoch"), static_cast<qint64>(epoch));
        control->write(jsonLine(event));
        control->flush();
    };
    touch({{QStringLiteral("kind"), QStringLiteral("drag-start")},
           {QStringLiteral("fromX"), 0.5},
           {QStringLiteral("fromY"), 0.75},
           {QStringLiteral("x"), 0.5},
           {QStringLiteral("y"), 0.70}});
    for (int step = 1; step <= 12; ++step) {
        QTest::qWait(40);
        touch({{QStringLiteral("kind"), QStringLiteral("move")},
               {QStringLiteral("x"), 0.5},
               {QStringLiteral("y"), 0.70 - 0.033 * step}});
    }
    QTest::qWait(60);
    touch({{QStringLiteral("kind"), QStringLiteral("up")},
           {QStringLiteral("x"), 0.5},
           {QStringLiteral("y"), 0.304}});
    QTest::qWait(1200);
    const QRect afterDrag = uiNodeBounds(QStringLiteral("Display &amp; touch"));
    const QRect afterBottom = uiNodeBounds(QStringLiteral("System"));
    const bool rowMoved = afterDrag.isValid() && afterDrag.top() < beforeDrag.top() - 150;
    const bool bottomEntered = afterBottom.isValid()
        && (!beforeBottom.isValid() || afterBottom.top() < beforeBottom.top() - 150);
    bool imageMoved = false;
    if (!before.isNull() && foregroundPackage() == "com.android.settings") {
        const QImage after = screenshot();
        if (after.size() == before.size()) {
            for (int delta = 151; delta < before.height() * 2 / 3; ++delta) {
                int dark = 0, matching = 0, stationary = 0;
                for (int y = before.height()/8; y + delta < before.height()*9/10; y += 2) {
                    for (int x = 0; x < before.width()/2; x += 2) {
                        const int level = qGray(before.pixel(x, y + delta));
                        if (level >= 140)
                            continue;
                        ++dark;
                        matching += qAbs(qGray(after.pixel(x, y)) - level) < 25;
                        stationary += qAbs(qGray(after.pixel(x, y + delta)) - level) < 25;
                    }
                }
                if (dark > 150 && matching > dark * 0.85 && matching - stationary > dark * 0.3) {
                    qInfo() << "Settings content scrolled by" << delta << "pixels";
                    imageMoved = true;
                    break;
                }
            }
        }
    }
    QVERIFY2(rowMoved || bottomEntered || imageMoved,
             qPrintable(QStringLiteral("Settings list did not scroll: row %1 -> %2; "
                                       "bottom visible %3 -> %4")
                            .arg(beforeDrag.top())
                            .arg(afterDrag.top())
                            .arg(beforeBottom.isValid())
                            .arg(afterBottom.isValid())));

    const QStringList home = adbShell({QStringLiteral("cmd"), QStringLiteral("package"),
                                       QStringLiteral("resolve-activity"), QStringLiteral("--brief"),
                                       QStringLiteral("-a"), QStringLiteral("android.intent.action.MAIN"),
                                       QStringLiteral("-c"),
                                       QStringLiteral("android.intent.category.HOME")})
                                 .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    QString launcher;
    for (const QString &line : home) {
        const QString candidate = line.trimmed();
        if (candidate.contains(QLatin1Char('/'))) {
            launcher = candidate.section(QLatin1Char('/'), 0, 0);
            break;
        }
    }
    QVERIFY2(!launcher.isEmpty(), "Could not resolve the launcher package");
    adbShell({QStringLiteral("am"), QStringLiteral("start"), QStringLiteral("-a"),
              QStringLiteral("android.settings.SETTINGS")});
    QTRY_COMPARE_WITH_TIMEOUT(foregroundPackage(), QStringLiteral("com.android.settings"), 6000);
    control->write(jsonLine({{QStringLiteral("type"), QStringLiteral("nav")},
                             {QStringLiteral("action"), QStringLiteral("home")},
                             {QStringLiteral("epoch"), static_cast<int>(epoch)}}));
    control->flush();
    QTRY_VERIFY_WITH_TIMEOUT(foregroundPackage() == launcher, 8000);
#else
    QSKIP("The LAN emulator flow is only available on Windows");
#endif
}

void ClearPhoneTests::directRecentsOnDevice()
{
    const QString serial = qEnvironmentVariable("CLEARPHONE_RECENTS_TEST_SERIAL");
    if (serial.isEmpty())
        QSKIP("Requires an explicitly selected, unlocked test device");
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    DeviceStore store(directory.filePath(QStringLiteral("devices.json")));
    DirectController direct(&store);
    direct.setDualScreen(false);
    const auto discovered = [&] {
        direct.refreshDevices();
        for (const auto &entry : direct.devices()) {
            const auto device = entry.toMap();
            if (device.value("serial").toString() == serial && device.value("state") == "device")
                return true;
        }
        return false;
    };
    QTRY_VERIFY_WITH_TIMEOUT(discovered(), 12000);
    QQmlEngine engine;
    engine.rootContext()->setContextProperty("direct", &direct);
    QQmlComponent component(&engine, QUrl::fromLocalFile(
        QStringLiteral(CLEARPHONE_QML_DIR "/DirectDock.qml")));
    QScopedPointer<QObject> rootObject(component.create());
    QVERIFY2(rootObject, qPrintable(component.errorString()));
    auto *viewer = qobject_cast<QQuickWindow *>(rootObject.data());
    QVERIFY(viewer);
    auto *navigation = viewer->findChild<QQuickItem *>("navigation");
    QVERIFY(navigation);
    const auto nav = [&](int index) {
        QTest::mouseClick(viewer, Qt::LeftButton, Qt::NoModifier,
            navigation->mapToScene(QPointF(navigation->width() * (2*index+1)/8,
                                            navigation->height()/2)).toPoint());
    };
    const QString mode = serial.startsWith("emulator-") ? "usb" : "wireless";
    QVERIFY2(direct.start({{"serial", serial}, {"mode", mode}, {"res", "native"},
                           {"fps", 120}, {"audio", "phone"}, {"remember", false}, {"auto", false}}),
             qPrintable(direct.error()));
    QTRY_VERIFY2_WITH_TIMEOUT(direct.frameReady() && direct.dockVisible(),
                              qPrintable(direct.error()), 20000);
    QTest::qWait(2500);
    QVERIFY(!direct.phoneActive());
    bool scrolled = true;
#ifdef Q_OS_WIN
    if (qEnvironmentVariableIsSet("CLEARPHONE_SETTINGS_SCROLL")) {
        const auto shell = [&](const QString &command) {
            QProcess adb;
            adb.start(QDir(QCoreApplication::applicationDirPath()).filePath("../../../scrcpy/adb.exe"),
                      {"-s", serial, "shell", command});
            if (!adb.waitForFinished(6000))
                return QString();
            return QString::fromUtf8(adb.readAllStandardOutput());
        };
        const auto focus = [&] { return shell("dumpsys window | grep mCurrentFocus"); };
        shell("am start -W -a android.settings.SETTINGS");
        QTRY_VERIFY(focus().contains("com.android.settings"));
        QTest::qWait(1300);
        const HWND host = reinterpret_cast<HWND>(viewer->winId());
        const HWND player = GetWindow(host, GW_CHILD);
        RECT bounds{};
        QVERIFY(player && GetWindowRect(player, &bounds));
        SetWindowPos(host, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        const auto picture = [&] {
            // Capturing the Qt HWND alone may return a stale child swap chain.
            // Sample the composited viewer without saving any screenshots.
            const QPoint topLeft = viewer->mapToGlobal(QPoint()) - viewer->screen()->geometry().topLeft();
            const QImage image = viewer->screen()->grabWindow(0, topLeft.x(), topLeft.y(),
                viewer->width(), viewer->height()).toImage();
            return image.copy(image.width()/10, image.height()/4, image.width()*8/10,
                              image.height()/2).scaled(64, 96, Qt::IgnoreAspectRatio,
                                                       Qt::SmoothTransformation).convertToFormat(QImage::Format_Grayscale8);
        };
        QTest::qWait(400);
        const QImage before = picture();
        QVERIFY(!before.isNull());
        const int x = (bounds.right - bounds.left)/2, y = (bounds.bottom - bounds.top)/2;
        POINT saved{};
        GetCursorPos(&saved);
        SetCursorPos(bounds.left+x, bounds.top+y);
        QTest::qWait(120);
        PostMessageW(player, WM_MOUSEMOVE, 0, MAKELPARAM(x, y));
        const auto scroll = [&](int direction) {
            for (int i = 0; i < 5; ++i) {
                PostMessageW(player, WM_MOUSEWHEEL, MAKEWPARAM(0, direction * WHEEL_DELTA),
                             MAKELPARAM(bounds.left+x, bounds.top+y));
                QTest::qWait(100);
            }
            QTest::qWait(900);
            return picture();
        };
        const QImage up = scroll(1);
        const QImage after = scroll(-1);
        SetCursorPos(saved.x, saved.y);
        QCOMPARE(up.size(), before.size());
        QCOMPARE(after.size(), before.size());
        int changed = 0;
        for (int i = 0; i < before.sizeInBytes(); ++i)
            changed += qAbs(int(before.constBits()[i]) - int(up.constBits()[i])) > 12
                || qAbs(int(up.constBits()[i]) - int(after.constBits()[i])) > 12;
        qInfo() << "Settings scroll changed samples" << changed;
        QVERIFY(focus().contains("com.android.settings"));
        scrolled = changed > 120;
        QVERIFY(shell("dumpsys SurfaceFlinger | grep isPoweredOn").contains("isPoweredOn=0"));
        nav(2);
        const auto leftSettings = [&] {
            const QString current = focus();
            return current.contains("Window{") && !current.contains("com.android.settings");
        };
        QTRY_VERIFY(leftSettings());
    }
#endif
    for (int i = 0; i < 2; ++i) {
        nav(0);
        QTest::qWait(10000);
        if (direct.phoneActive() || !direct.running() || !direct.dockVisible())
            break;
    }
    const bool retained = direct.running() && direct.dockVisible() && !direct.phoneActive();
    if (retained)
        direct.toggleDirect();
    direct.stop();
    QVERIFY(retained);
    QVERIFY2(scrolled, "Settings did not visibly scroll in either direction");
}

void ClearPhoneTests::directEmulatorPolicy()
{
#ifdef Q_OS_WIN
    const QString serial = qEnvironmentVariable("CLEARPHONE_EMULATOR_SERIAL");
    if (serial.isEmpty())
        QSKIP("Set CLEARPHONE_EMULATOR_SERIAL to run the direct-control policy test");

    const QString root = QDir(QCoreApplication::applicationDirPath())
                             .absoluteFilePath(QStringLiteral("../../.."));
    const QString adb = QDir(root).filePath(QStringLiteral("scrcpy/adb.exe"));
    QVERIFY2(QFileInfo::exists(adb), qPrintable(adb));

    const auto adbShell = [&](const QStringList &arguments) {
        QProcess process;
        process.start(adb, QStringList{QStringLiteral("-s"), serial, QStringLiteral("shell")}
                               + arguments);
        if (!process.waitForFinished(6000))
            return QString();
        return QString::fromUtf8(process.readAllStandardOutput());
    };
    const auto displayPowered = [&]() -> int {
        const QString dump =
            adbShell({QStringLiteral("dumpsys"), QStringLiteral("SurfaceFlinger")});
        const int on = dump.indexOf(QStringLiteral("isPoweredOn=1"));
        const int off = dump.indexOf(QStringLiteral("isPoweredOn=0"));
        if (on >= 0 && (off < 0 || on < off))
            return 1;
        return off >= 0 ? 0 : -1;
    };
    const auto wakeAndUnlock = [&] {
        adbShell({QStringLiteral("cmd"), QStringLiteral("display"),
                  QStringLiteral("power-reset"), QStringLiteral("0")});
        adbShell({QStringLiteral("input"), QStringLiteral("keyevent"),
                  QStringLiteral("KEYCODE_WAKEUP")});
        QTest::qWait(350);
        adbShell({QStringLiteral("wm"), QStringLiteral("dismiss-keyguard")});
        QTest::qWait(700);
    };
    const auto wakefulness = [&] {
        const QString dump = adbShell({QStringLiteral("dumpsys"), QStringLiteral("power")});
        return QRegularExpression(QStringLiteral("mWakefulness=(\\w+)")).match(dump).captured(1);
    };
    const auto keyguardShowing = [&] {
        const QString dump = adbShell({QStringLiteral("dumpsys"), QStringLiteral("window"),
                                       QStringLiteral("policy")});
        const int start = dump.indexOf(QStringLiteral("KeyguardServiceDelegate"));
        if (start < 0)
            return true;
        const QString block = dump.mid(start, 1200);
        return block.contains(QStringLiteral("showing=true"))
            || block.contains(QStringLiteral("inputRestricted=true"));
    };
    struct ScrcpyProcess {
        quint32 pid = 0;
        QString commandLine;
    };
    const auto scrcpyProcess = [&]() -> ScrcpyProcess {
        QProcess process;
        process.start(
            QStringLiteral("powershell"),
            {QStringLiteral("-NoProfile"), QStringLiteral("-Command"),
             QStringLiteral("(Get-CimInstance Win32_Process -Filter "
                            "\"Name = 'scrcpy.exe'\" | ForEach-Object { "
                            "\"$($_.ProcessId)#CP#$($_.CommandLine)\" }) -join \"`n\"")});
        if (!process.waitForFinished(8000))
            return {};
        const QString lines = QString::fromUtf8(process.readAllStandardOutput());
        for (const QString &line : lines.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            const int separator = line.indexOf(QStringLiteral("#CP#"));
            if (separator < 0)
                continue;
            bool ok = false;
            const quint32 pid = line.left(separator).toUInt(&ok);
            const QString commandLine = line.mid(separator + 4);
            if (ok && commandLine.contains(QStringLiteral("-s ") + serial))
                return {pid, commandLine};
        }
        return {};
    };
    const auto scrcpyCommandLine = [&] {
        return scrcpyProcess().commandLine;
    };
    const auto clientRect = [](HWND window) {
        RECT bounds{};
        POINT origin{0, 0};
        if (!window || !GetClientRect(window, &bounds) || !ClientToScreen(window, &origin))
            return QRect();
        return QRect(origin.x, origin.y, bounds.right - bounds.left,
                     bounds.bottom - bounds.top);
    };
    // This test inspects the embedded scrcpy child window and its command line.
    const auto previousCore = qgetenv("CLEARPHONE_DIRECT_CORE");
    const auto restoreCore = qScopeGuard([&] {
        if (previousCore.isNull())
            qunsetenv("CLEARPHONE_DIRECT_CORE");
        else
            qputenv("CLEARPHONE_DIRECT_CORE", previousCore);
    });
    qputenv("CLEARPHONE_DIRECT_CORE", "stable");
    // Predict the mirrored video rectangle from the emulator display size and
    // the 720p option below, fitted into the scrcpy client area like
    // --render-fit=letterbox.
    int displayWidth = 1080;
    int displayHeight = 2400;
    {
        const QString dump = adbShell({QStringLiteral("wm"), QStringLiteral("size")});
        static const QRegularExpression sizePattern(
            QStringLiteral("^\\s*(?:Physical|Override) size:\\s*(\\d{2,5})\\s*x\\s*(\\d{2,5})\\s*$"),
            QRegularExpression::MultilineOption);
        QRegularExpressionMatch last;
        auto iterator = sizePattern.globalMatch(dump);
        while (iterator.hasNext())
            last = iterator.next();
        if (last.hasMatch()) {
            displayWidth = last.captured(1).toInt();
            displayHeight = last.captured(2).toInt();
        }
    }
    // wm size reports the natural orientation, including on landscape emulators.
    const auto displays = adbShell({"dumpsys", "window", "displays"});
    const auto current = QRegularExpression(QStringLiteral(R"(\bcur=(\d{2,5})x(\d{2,5})\b)")).match(displays);
    if (current.hasMatch()) {
        displayWidth = current.captured(1).toInt();
        displayHeight = current.captured(2).toInt();
    }
    const int maxSize = std::min(
        1280, int(std::floor(720.0 * std::max(displayWidth, displayHeight)
                             / std::min(displayWidth, displayHeight))));
    const double videoScale = double(maxSize) / std::max(displayWidth, displayHeight);
    const QSize videoSize(std::max(1, int(std::lround(displayWidth * videoScale))),
                          std::max(1, int(std::lround(displayHeight * videoScale))));
    const auto videoRect = [&](HWND window) {
        const QRect client = clientRect(window);
        if (!client.isValid() || client.isEmpty())
            return QRect();
        const double fit = std::min(double(client.width()) / videoSize.width(),
                                    double(client.height()) / videoSize.height());
        const int width = std::clamp(int(std::lround(videoSize.width() * fit)), 1,
                                     client.width());
        const int height = std::clamp(int(std::lround(videoSize.height() * fit)), 1,
                                      client.height());
        return QRect(client.x() + (client.width() - width) / 2,
                     client.y() + (client.height() - height) / 2, width, height);
    };
    wakeAndUnlock();
    QCOMPARE(wakefulness(), QStringLiteral("Awake"));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    DeviceStore store(directory.filePath(QStringLiteral("devices.json")));
    DirectController direct(&store);
    QVERIFY(direct.available());

    QWindow setup;
    setup.resize(560, 480);
    setup.show();
    WindowHotkey hotkey;
    QVERIFY(hotkey.attach(&setup, &direct));
    const HWND setupHandle = reinterpret_cast<HWND>(setup.winId());
    QVERIFY(IsWindowVisible(setupHandle));
    QQmlEngine engine;
    engine.rootContext()->setContextProperty("direct", &direct);
    QQmlComponent component(&engine, QUrl::fromLocalFile(
        QStringLiteral(CLEARPHONE_QML_DIR "/DirectDock.qml")));
    QScopedPointer<QObject> rootObject(component.create());
    QVERIFY2(rootObject, qPrintable(component.errorString()));
    auto *viewer = qobject_cast<QQuickWindow *>(rootObject.data());
    QVERIFY(viewer);
    auto *navigation = viewer->findChild<QQuickItem *>("navigation");
    QVERIFY(navigation);

    const QVariantMap options{
        {QStringLiteral("serial"), serial},
        {QStringLiteral("mode"), QStringLiteral("usb")},
        {QStringLiteral("res"), QStringLiteral("720p")},
        {QStringLiteral("fps"), 30},
        {QStringLiteral("audio"), QStringLiteral("phone")},
        {QStringLiteral("remember"), false},
        {QStringLiteral("auto"), false},
    };

    direct.setDualScreen(false);
    QVERIFY2(direct.start(options), qPrintable(direct.error()));
    QTRY_VERIFY_WITH_TIMEOUT(direct.frameReady(), 25000);
    QTRY_VERIFY_WITH_TIMEOUT(direct.dockVisible(), 5000);
    QCOMPARE(direct.activeViewer(), viewer);
    QVERIFY(!IsWindowVisible(setupHandle));
    hotkey.showWindow();
    QVERIFY(!IsWindowVisible(setupHandle));
    QTRY_COMPARE_WITH_TIMEOUT(displayPowered(), 0, 8000);
    QCOMPARE(wakefulness(), QStringLiteral("Awake"));
    QVERIFY2(!keyguardShowing(),
             "single-screen mode must turn only the display off without sleeping or locking");
    QVERIFY(direct.dockWidth() > 0);
    QCOMPARE(direct.dockHeight(), 34);
    QVERIFY(!direct.phoneActive());
    QVERIFY(!scrcpyCommandLine().contains(QStringLiteral("--turn-screen-off")));

    const ScrcpyProcess processInfo = scrcpyProcess();
    QVERIFY2(processInfo.pid != 0, "scrcpy process for the emulator was not found");
    const HWND host = reinterpret_cast<HWND>(viewer->winId());
    HWND scrcpyWindow = GetWindow(host, GW_CHILD);
    DWORD pid = 0;
    while (scrcpyWindow) {
        GetWindowThreadProcessId(scrcpyWindow, &pid);
        if (pid == processInfo.pid)
            break;
        scrcpyWindow = GetWindow(scrcpyWindow, GW_HWNDNEXT);
    }
    QVERIFY(scrcpyWindow);
    const auto dockAttachedToVideo = [&] {
        const QRect video = videoRect(scrcpyWindow);
        const QPoint origin = clientRect(host).topLeft();
        const qreal scale = viewer->devicePixelRatio();
        const QRect dock(origin + (navigation->position() * scale).toPoint(),
                         (navigation->size() * scale).toSize());
        return video.isValid() && dock.isValid() && navigation->isVisible()
            && qAbs(dock.left() - video.left()) <= 2
            && qAbs(dock.width() - video.width()) <= 2
            && qAbs(dock.top() - (video.top() + video.height())) <= 1;
    };
    QTRY_VERIFY(dockAttachedToVideo());
    RECT frame{};
    QVERIFY(GetWindowRect(host, &frame));
    // No event processing or timer tick between a move and the assertion.
    for (int i = 0; i < 32; ++i) {
        QVERIFY(SetWindowPos(host, nullptr, frame.left + (i % 2 ? 90 : -90),
                             frame.top + i, 0, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE));
        QVERIFY(dockAttachedToVideo());
    }
    QVERIFY(SetWindowPos(host, nullptr, frame.left, frame.top, 0, 0,
                         SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE));
    const QSize original = viewer->size();
    viewer->resize(440, 480);
    QTRY_VERIFY(qAbs(viewer->width() * videoSize.height()
                    - (viewer->height() - direct.dockHeight()) * videoSize.width())
                <= qMax(videoSize.width(), videoSize.height()) * 2);
    QTRY_VERIFY(dockAttachedToVideo());
    viewer->resize(original);
    QTRY_VERIFY(dockAttachedToVideo());

    hotkey.minimizeWindow();
    QTRY_VERIFY(!direct.dockVisible());
    QVERIFY(!IsWindowVisible(setupHandle));
    hotkey.showWindow();
    QTRY_VERIFY(direct.dockVisible());
    QTRY_VERIFY2(dockAttachedToVideo(), qPrintable(QString("window %1x%2, video %3x%4, dock %5x%6 at y=%7, DPR %8")
        .arg(clientRect(host).width()).arg(clientRect(host).height())
        .arg(videoRect(scrcpyWindow).width()).arg(videoRect(scrcpyWindow).height())
        .arg(navigation->width()).arg(navigation->height()).arg(navigation->y()).arg(viewer->devicePixelRatio())));

    const bool checkInput = qEnvironmentVariableIsSet("CLEARPHONE_INPUT_PROBE")
        && serial.startsWith("emulator-");
    const auto focusedApp = [&] {
        return adbShell({"sh", "-c", "'dumpsys window | grep mCurrentFocus'"});
    };
    const auto exerciseInput = [&](HWND player) {
        QVERIFY(player);
        adbShell({"am", "start", "-S", "-W", "-n", "org.clearphone.testinput/.Probe"});
        QTRY_VERIFY(focusedApp().contains("org.clearphone.testinput"));
        QTest::qWait(700);
        const auto probePid = adbShell({"pidof", "org.clearphone.testinput"}).trimmed();
        QVERIFY(probePid.toInt() > 0);
        const auto events = [&] {
            return adbShell({"logcat", "--pid=" + probePid, "-d", "-v", "raw", "-s", "CPInput:I"});
        };
        const QString before = events();
        const QRect box = clientRect(player);
        const int x = box.width() / 3, y = box.height() / 3;
        struct CursorRestore {
            POINT saved{};
            CursorRestore() { GetCursorPos(&saved); }
            ~CursorRestore() { SetCursorPos(saved.x, saved.y); }
        } restore;
        // SDL checks the native pointer on WM_MOUSELEAVE. Only send button
        // messages to the test player, never to the global input queue.
        const auto send = [&](UINT msg, WPARAM buttons, int px, int py) {
            if (msg == WM_MOUSEMOVE)
                SetCursorPos(box.x() + px, box.y() + py);
            PostMessageW(player, msg, buttons, MAKELPARAM(px, py));
            QTest::qWait(55);
        };
        direct.bringDirect();
        QVERIFY(SetWindowPos(host, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE));
        const int textX = box.width() / 2, textY = box.height() / 10;
        SetCursorPos(box.x() + textX, box.y() + textY);
        QTest::qWait(120);
        QCOMPARE(WindowFromPoint(POINT{box.x() + textX, box.y() + textY}), player);
        INPUT mouse[2]{};
        mouse[0].type = mouse[1].type = INPUT_MOUSE;
        mouse[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        mouse[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
        QCOMPARE(SendInput(2, mouse, sizeof(INPUT)), UINT(2));
        QTRY_COMPARE(GetForegroundWindow(), host);
        QTest::qWait(350);
        const auto clicked = events();
        QVERIFY2(clicked.contains("EDITOR true") && clicked.contains("ACTION_UP"), qPrintable(clicked));
        QTRY_VERIFY_WITH_TIMEOUT(direct.keyboardReady(), 5000);
        QTRY_COMPARE(GetFocus(), host);
        auto *receiver = viewer->findChild<QQuickItem *>("directKeyboard");
        QVERIFY(receiver);
        QTRY_VERIFY(receiver->hasActiveFocus());
        const auto type = [&](const QString &value) {
            for (QChar c : value) {
                QCOMPARE(GetForegroundWindow(), host);
                QCOMPARE(GetFocus(), host);
                INPUT pair[2]{};
                pair[0].type = INPUT_KEYBOARD;
                pair[0].ki.wScan = c.unicode();
                pair[0].ki.dwFlags = KEYEVENTF_UNICODE;
                pair[1] = pair[0];
                pair[1].ki.dwFlags |= KEYEVENTF_KEYUP;
                QCOMPARE(SendInput(2, pair, sizeof(INPUT)), UINT(2));
                QTest::qWait(55);
            }
        };
        const auto press = [&](WORD vk) {
            QCOMPARE(GetForegroundWindow(), host);
            QCOMPARE(GetFocus(), host);
            INPUT pair[2]{};
            pair[0].type = INPUT_KEYBOARD;
            pair[0].ki.wVk = vk;
            pair[0].ki.wScan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
            pair[1] = pair[0];
            pair[1].ki.dwFlags = KEYEVENTF_KEYUP;
            QCOMPARE(SendInput(2, pair, sizeof(INPUT)), UINT(2));
            QTest::qWait(60);
        };
        const auto typed = [&] { return events().mid(before.size()); };
        press('A');
        QTest::qWait(350);
        if (receiver->property("inputMethodComposing").toBool())
            press(VK_RETURN); // Confirm the literal "a" in Windows Pinyin.
        QTest::qWait(350);
        QVERIFY2(typed().contains("TEXT [a]"), qPrintable(typed()));
        type(QStringLiteral("Z9中文"));
        QTest::qWait(500);
        QVERIFY2(typed().contains("TEXT [aZ9中文]"), qPrintable(typed()));
        press(VK_BACK);
        press(VK_LEFT);
        press(VK_SPACE);
        press(VK_END);
        press(VK_RETURN);
        QTest::qWait(350);
        QVERIFY2(typed().contains("TEXT [aZ9 中\\n]"), qPrintable(typed()));
        QInputMethodEvent preedit("pinyin", {});
        QCoreApplication::sendEvent(receiver, &preedit);
        QTest::qWait(100);
        QVERIFY(!typed().contains("pinyin"));
        QCOMPARE(GetForegroundWindow(), host);
        QCOMPARE(GetFocus(), host);
        QInputMethodEvent commit;
        commit.setCommitString(QStringLiteral("拼音！"));
        QCoreApplication::sendEvent(receiver, &commit);
        QTest::qWait(350);
        QVERIFY2(typed().contains("TEXT [aZ9 中\\n拼音！]"), qPrintable(typed()));
        if (qEnvironmentVariableIsSet("CLEARPHONE_PINYIN_PROBE")) {
            for (const auto c : QByteArray("NIHAO"))
                press(c);
            QTRY_VERIFY(receiver->property("inputMethodComposing").toBool());
            QVERIFY(!typed().contains("拼音！n"));
            press(VK_SPACE);
            QTest::qWait(550);
            QVERIFY2(typed().contains("拼音！你好]"), qPrintable(typed()));
        }
        direct.toggleDirect();
        QTRY_VERIFY(!direct.dockVisible());
        direct.sendText("hidden");
        direct.sendKey(Qt::Key_Backspace, 0);
        QTest::qWait(200);
        const auto hidden = typed();
        QVERIFY(!hidden.contains("hidden"));
        QCOMPARE(hidden.count("KEY 67 0"), 1);
        direct.toggleDirect();
        QTRY_VERIFY(direct.dockVisible());
        send(WM_MOUSEMOVE, 0, x, y);
        send(WM_LBUTTONDOWN, MK_LBUTTON, x, y);
        send(WM_LBUTTONUP, 0, x, y);
        send(WM_MOUSEMOVE, 0, 2*x, 2*y);
        send(WM_LBUTTONDOWN, MK_LBUTTON, 2*x, 2*y);
        QTest::qWait(850);
        send(WM_LBUTTONUP, 0, 2*x, 2*y);
        QTest::qWait(300);
        send(WM_LBUTTONDOWN, MK_LBUTTON, 2*x, 2*y);
        for (int i = 1; i <= 6; ++i)
            send(WM_MOUSEMOVE, MK_LBUTTON, 2*x, 2*y - i*y/6);
        send(WM_LBUTTONUP, 0, 2*x, y);
        send(WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), box.left()+2*x, box.top()+y);
        QTest::qWait(500);
        const QString after = events();
        QVERIFY2(after.startsWith(before), "Input probe log rotated during a gesture");
        const QString log = after.mid(before.size());
        const auto eventAt = [&](const QString &action, int u, int v) {
            const QRegularExpression pattern(action + " ([0-9]+) ([0-9]+)");
            auto matches = pattern.globalMatch(log);
            while (matches.hasNext()) {
                const auto match = matches.next();
                if (qAbs(match.captured(1).toInt() - u) < 16
                    && qAbs(match.captured(2).toInt() - v) < 16)
                    return true;
            }
            return false;
        };
        QVERIFY2(log.contains("CLICK") && eventAt("ACTION_DOWN", displayWidth/3, displayHeight/3),
                 qPrintable(log));
        QVERIFY2(log.contains("LONG") && eventAt("ACTION_DOWN", 2*displayWidth/3, 2*displayHeight/3),
                 qPrintable(log));
        QVERIFY2(log.count("ACTION_MOVE") >= 2 && eventAt("ACTION_UP", 2*displayWidth/3, displayHeight/3),
                 qPrintable(log));
        QVERIFY2(eventAt("ACTION_SCROLL", 2*displayWidth/3, displayHeight/3), qPrintable(log));
    };
    const auto navClick = [&](int index) {
        QTest::mouseClick(viewer, Qt::LeftButton, Qt::NoModifier,
            navigation->mapToScene(QPointF(navigation->width() * (2*index + 1) / 8,
                                            navigation->height() / 2)).toPoint());
    };
    if (checkInput) {
        SetWindowPos(host, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        exerciseInput(scrcpyWindow);
        if (QTest::currentTestFailed()) return;
        viewer->resize(440, 480);
        QTRY_VERIFY(dockAttachedToVideo());
        exerciseInput(scrcpyWindow);
        viewer->resize(original);
        QTRY_VERIFY(dockAttachedToVideo());
        QCOMPARE(displayPowered(), 0);
        adbShell({"am", "start", "-W", "-a", "android.settings.SETTINGS"});
        QTRY_VERIFY(focusedApp().contains("com.android.settings"));
        navClick(2);
        QTRY_VERIFY(focusedApp().contains("org.clearphone.testinput"));
        navClick(1);
        QTRY_VERIFY(focusedApp().contains("launcher", Qt::CaseInsensitive));
        navClick(3);
        QVERIFY(IsWindowVisible(scrcpyWindow));
    }

    // Let the display guard observe the scrcpy-induced screen-off before
    // switching to the phone through the same controller path used by the dock
    // and hide-viewer shortcut. ADB key injection cannot reproduce the physical
    // POWER key path under scrcpy's display-power override.
    QTest::qWait(1500);
    QSignalSpy firstFrames(&direct, &DirectController::firstFrame);
    QSignalSpy viewEnded(&direct, &DirectController::viewEnded);
    if (qEnvironmentVariableIsSet("CLEARPHONE_VIEWER_CAPTURE"))
        viewer->screen()->grabWindow(viewer->winId()).save(qEnvironmentVariable("CLEARPHONE_VIEWER_CAPTURE"));
    navClick(0);
    // Model devices whose task switcher restores power to the panel.
    adbShell({QStringLiteral("cmd"), QStringLiteral("display"),
              QStringLiteral("power-reset"), QStringLiteral("0")});
    QTest::qWait(3200);
    QVERIFY(!direct.phoneActive());
    QVERIFY(IsWindowVisible(scrcpyWindow));
    QVERIFY(direct.dockVisible());
    QCOMPARE(displayPowered(), 0);
    QCOMPARE(wakefulness(), QStringLiteral("Awake"));
    QVERIFY(!keyguardShowing());
    QCOMPARE(viewEnded.count(), 0);
    // Alt+W hides only the desktop view, including across display polls.
    direct.toggleDirect();
    QTRY_VERIFY(!direct.dockVisible());
    QVERIFY(!IsWindowVisible(scrcpyWindow));
    QVERIFY(!IsWindowVisible(setupHandle));
    for (int i = 0; i < 5; ++i) {
        QCOMPARE(displayPowered(), 0);
        QVERIFY(!direct.phoneActive());
        QVERIFY(direct.running() && direct.frameReady());
        QTest::qWait(500);
    }
    direct.toggleDirect();
    QTRY_VERIFY(direct.dockVisible() && dockAttachedToVideo());
    QCOMPARE(displayPowered(), 0);
    hotkey.hideWindow();
    QTRY_VERIFY(!direct.dockVisible());
    QCOMPARE(displayPowered(), 0);
    QVERIFY(!direct.phoneActive());

    // A physical power-button press can still take over while hidden.
    adbShell({"input", "keyevent", "KEYCODE_POWER"});
    QTRY_VERIFY_WITH_TIMEOUT(direct.phoneActive(), 8000);
    QTRY_VERIFY_WITH_TIMEOUT(!direct.dockVisible(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(IsWindowVisible(scrcpyWindow) != 0, false, 3000);
    QTRY_COMPARE_WITH_TIMEOUT(displayPowered(), 1, 4000);
    QCOMPARE(wakefulness(), QStringLiteral("Awake"));
    QVERIFY2(!keyguardShowing(), "switching to the phone must not lock it");
    QVERIFY(direct.running());
    QVERIFY(!direct.paused());
    QVERIFY(direct.frameReady());
    QCOMPARE(firstFrames.count(), 0);
    QCOMPARE(viewEnded.count(), 0);

    // Restoring a deliberately hidden window does not take control away.
    direct.toggleDirect();
    auto *resume = viewer->findChild<QQuickItem *>("resumeComputer");
    QVERIFY(resume);
    const auto clickResume = [&] {
        QTest::mouseClick(viewer, Qt::LeftButton, Qt::NoModifier,
            resume->mapToScene(resume->boundingRect().center()).toPoint());
    };
    QTRY_VERIFY(direct.dockVisible() && resume->isVisible());
    QVERIFY(direct.phoneActive());
    QVERIFY(!navigation->isVisible());
    QVERIFY(!IsWindowVisible(scrcpyWindow));
    QCOMPARE(displayPowered(), 1);
    clickResume();
    QTRY_VERIFY_WITH_TIMEOUT(!direct.phoneActive(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(direct.dockVisible(), 4000);
    QTRY_COMPARE_WITH_TIMEOUT(displayPowered(), 0, 8000);
    QCOMPARE(wakefulness(), QStringLiteral("Awake"));
    QVERIFY2(!keyguardShowing(),
             "returning to the computer must not lock the phone");
    QTRY_COMPARE_WITH_TIMEOUT(IsWindowVisible(scrcpyWindow) != 0, true, 3000);
    QTRY_VERIFY_WITH_TIMEOUT(dockAttachedToVideo(), 3000);
    QVERIFY(direct.running());

    if (checkInput)
        exerciseInput(scrcpyWindow);
    const QRect beforeHandoff = viewer->geometry();
    adbShell({"input", "keyevent", "KEYCODE_POWER"});
    QTRY_VERIFY_WITH_TIMEOUT(direct.phoneActive(), 8000);
    QTRY_COMPARE(displayPowered(), 1);
    QTest::qWait(1200);
    QVERIFY(IsWindowVisible(host) && !IsIconic(host));
    QVERIFY(!IsWindowVisible(setupHandle) && !IsWindowVisible(scrcpyWindow));
    QVERIFY(resume->isVisible() && !navigation->isVisible());
    QCOMPARE(viewer->geometry(), beforeHandoff);
    QCOMPARE(displayPowered(), 1);
    if (qEnvironmentVariableIsSet("CLEARPHONE_HANDOFF_CAPTURE"))
        viewer->grabWindow().save(qEnvironmentVariable("CLEARPHONE_HANDOFF_CAPTURE"));
    hotkey.hideWindow();
    QTRY_VERIFY(!direct.dockVisible());
    hotkey.showWindow();
    QTRY_VERIFY(direct.dockVisible() && resume->isVisible());
    QVERIFY(!IsWindowVisible(scrcpyWindow));
    QCOMPARE(displayPowered(), 1);
    clickResume();
    QTRY_COMPARE(displayPowered(), 0);
    QTRY_VERIFY(!direct.phoneActive() && !resume->isVisible());
    QTRY_VERIFY(dockAttachedToVideo());
    QVERIFY(IsWindowVisible(scrcpyWindow));
    QCOMPARE(viewer->geometry(), beforeHandoff);
    viewer->close();
    QTRY_VERIFY_WITH_TIMEOUT(!direct.running(), 3000);
    QVERIFY(!viewer->isVisible());
    QVERIFY(!direct.activeViewer());
    QTRY_VERIFY(IsWindowVisible(setupHandle) && !IsIconic(setupHandle));
    QCOMPARE(setup.size(), QSize(560, 480));
    QTRY_COMPARE_WITH_TIMEOUT(displayPowered(), 1, 5000);

    wakeAndUnlock();
    direct.setDualScreen(true);
    QVERIFY2(direct.start(options), qPrintable(direct.error()));
    QTRY_VERIFY_WITH_TIMEOUT(direct.frameReady(), 25000);
    QVERIFY(!direct.phoneActive());
    QCOMPARE(displayPowered(), 1);
    QVERIFY2(!scrcpyCommandLine().contains(QStringLiteral("--turn-screen-off")),
             "dual-screen mode must keep the phone screen on");

    QTRY_VERIFY(direct.dockVisible());
    hotkey.hideWindow();
    QTRY_VERIFY(!direct.dockVisible());
    QVERIFY(!IsWindowVisible(setupHandle));
    QCOMPARE(displayPowered(), 1);
    hotkey.toggleWindow();
    QTRY_VERIFY(direct.dockVisible());
    if (checkInput)
        exerciseInput(GetWindow(host, GW_CHILD));
    adbShell({QStringLiteral("input"), QStringLiteral("keyevent"), QStringLiteral("KEYCODE_SLEEP")});
    QTRY_VERIFY_WITH_TIMEOUT(direct.paused(), 8000);
    QTRY_VERIFY(IsWindowVisible(setupHandle));
    QVERIFY(direct.canRetry());
    QVERIFY(direct.running());
    wakeAndUnlock();
    QTest::qWait(3200);
    QVERIFY(direct.paused());
    QVERIFY(direct.canRetry());

    QVERIFY(direct.retry());
    QTRY_VERIFY_WITH_TIMEOUT(direct.frameReady(), 25000);
    QVERIFY(!direct.paused());
    QVERIFY(direct.running());
    QTRY_VERIFY(direct.dockVisible());
    QVERIFY(!IsWindowVisible(setupHandle));
    QVERIFY(direct.stop());
    QTRY_VERIFY(IsWindowVisible(setupHandle) && !viewer->isVisible());
    QTRY_VERIFY_WITH_TIMEOUT(!direct.running(), 3000);
#else
    QSKIP("Direct-control emulator policy test is Windows-only");
#endif
}

QTEST_MAIN(ClearPhoneTests)
#include "tst_clearphone.moc"
