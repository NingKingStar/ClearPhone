#include "PcHost.h"
#include "CryptoIdentity.h"
#include "PcInput.h"
#include "PcFileSender.h"
#include "PcPolicy.h"
#include "PcMedia.h"
#include "PcTimestamps.h"
#include "Protocol.h"
#include "QrImageProvider.h"
#include "WindowHotkey.h"
#include <QtWidgets>
#include <QtNetwork>
#include <QAudioSink>
#include <QMediaDevices>
#include <system_error>
#include <windows.h>
#include <wtsapi32.h>
using namespace clearphone;
namespace {
QString dataDir() {
    auto path = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/pc-control/";
    QDir().mkpath(path);
    return path;
}
QString b64(QByteArray b) {
    return QString::fromLatin1(b.toBase64());
}
} // namespace

struct PcHost::State {
    PcHost *ui;
    const std::optional<bool> elevation = WindowHotkey::elevation();
    const bool administrator = elevation.value_or(false);
    const bool allowTrust = elevation.has_value();
    bool askBeforeConnect = false;
    QLabel privilege;
    QComboBox net, micDevice, trusted;
    QPushButton toggle{"开启被控"}, view{"仅观看"}, control{"允许操控"}, reject{"拒绝"}, forget{"撤销"},
        file{"发文件"}, privacy{"隐私屏"};
    QCheckBox remember{"记住本次权限"}, clipboard{"同步文字剪贴板"}, pad{"虚拟手柄"};
    QPushButton extend{"扩展显示设置"};
    QLabel status{"默认关闭  ·  仅在可信局域网开启"}, qr, prompt;
    QLabel inputWarning{"前台窗口权限较高，可能无法接收键鼠输入"};
    QSettings grants{dataDir() + pc::grantFile(administrator), QSettings::IniFormat};
    QSslServer server;
    QUdpSocket udp;
    QSslSocket *peer = nullptr;
    QNetworkAddressEntry lan;
    CryptoIdentity tls;
    QString code, challenge, identity, device;
    QElapsedTimer lease;
    QElapsedTimer pointerNotice;
    QTimer timer;
    enum Stage { Idle, Hello, Approval, Active } stage = Idle;
    QJsonObject request;
    bool writable = false;
    bool syncText = false;
    QString pendingName;
    QByteArray incoming;
    QPushButton save{"保存收到的文件"};
    QTimer cursorTimer;
    QPoint cursor{-1, -1};
    QList<pc::Display> screens;
    pc::StreamTarget target;
    int high = 0, low = 0;
    int generation = 0;
    std::atomic<int> queued = 0;
    // Reconfiguration replaces the capture thread, but the phone keeps playing this session.
    pc::LoopbackTime audioTimeline;
    std::jthread video, audio;
    std::unique_ptr<pc::Input> input;
    std::unique_ptr<QAudioSink> mic;
    QIODevice *micSink = nullptr;
    std::unique_ptr<QWidget> curtain;
    QByteArray rx, download;
    QString filename;
    pc::FileSender upload;
    QLabel fileStatus;
    bool emergency = false;
    explicit State(PcHost *parent) : ui(parent) {
        ui->setWindowTitle(administrator ? "电脑直控   ·   管理员   ·   ClearPhone" : "电脑直控   ·   ClearPhone");
        ui->setMinimumWidth(442);
        ui->setWindowFlag(Qt::WindowStaysOnTopHint);
        ui->setStyleSheet(
            "QDialog{background:#F3F5F8} QWidget{font: 10pt 'Microsoft YaHei UI';color:#21252D}"
            "QPushButton,QComboBox{background:white;border:1px solid #DCE1E8;border-radius:9px;padding:7px}"
            "QPushButton:hover{background:#E4E8EE} QPushButton:disabled{color:#959DAA}");
        toggle.setStyleSheet("background:#171B23;color:white;font-weight:bold");
        auto layout = new QVBoxLayout(ui);
        layout->setContentsMargins(20, 18, 20, 18);
        layout->setSpacing(10);
        auto row = [&](std::initializer_list<QWidget *> items) {
            auto line = new QHBoxLayout;
            for (auto item : items)
                line->addWidget(item);
            layout->addLayout(line);
        };
        status.setWordWrap(true);
        status.setTextFormat(Qt::PlainText);
        prompt.setTextFormat(Qt::PlainText);
        prompt.setWordWrap(true);
        qr.setAlignment(Qt::AlignCenter);
        privilege.setStyleSheet("color:#805313;font-weight:bold");
        privilege.setWordWrap(true);
        privilege.setText(administrator ? "管理员模式 · 授权后可操作高权限窗口。请只记住自己的设备。"
                                       : "无法核实当前权限 · 每次连接须在电脑确认。");
        layout->addWidget(&privilege);
        privilege.setVisible(administrator || !allowTrust);
        row({&net, &toggle});
        layout->addWidget(&status);
        inputWarning.setStyleSheet("color:#805313");
        inputWarning.hide();
        layout->addWidget(&inputWarning);
        layout->addWidget(&qr);
        layout->addWidget(&prompt);
        row({&remember, &view, &control, &reject});
        row({&clipboard, &pad, &file, &privacy});
        fileStatus.setTextFormat(Qt::PlainText);
        fileStatus.setWordWrap(true);
        layout->addWidget(&fileStatus);
        micDevice.setMaximumWidth(310);
        row({&micDevice, &extend});
        layout->addWidget(&save);
        save.hide();
        row({&trusted, &forget});
        trusted.setVisible(allowTrust);
        forget.setVisible(allowTrust);
        micDevice.addItem("麦克风回传关闭");
        for (auto d : QMediaDevices::audioOutputs())
            micDevice.addItem("回传至 " + d.description(), QVariant::fromValue(d));
        privacy.setCheckable(true);
        extend.setToolTip("在 Windows 显示设置中扩展已安装的虚拟显示器，再从手机切换");
        reload();
        auto click = [this](QAbstractButton &button, auto fn) {
            QObject::connect(&button, &QAbstractButton::clicked, ui, fn);
        };
        click(toggle, [this] {
            if (server.isListening())
                off();
            else
                start();
        });
        click(control, [this] { approve(true); });
        click(view, [this] { approve(false); });
        click(reject, [this] { end("已拒绝"); });
        click(forget, [this] {
            auto id = trusted.currentData().toString();
            if (id.isEmpty())
                return;
            if (!pc::updateGrant(grants, id, {}, {})) {
                off("未能保存撤销结果 · 已关闭被控，请检查用户数据目录");
                return;
            }
            reload();
            if (id == identity)
                off("已撤销授权");
        });
        click(extend, [this] { QDesktopServices::openUrl(QUrl("ms-settings:display")); });
        click(privacy, [this] { setCurtain(privacy.isChecked()); });
        click(file, [this] { sendFile(); });
        click(save, [this] {
            int id = generation;
            if (!writable || incoming.isEmpty())
                return;
            auto path = QFileDialog::getSaveFileName(ui, "保存来自手机的文件", pendingName);
            if (id != generation || !writable || path.isEmpty())
                return;
            QSaveFile out(path);
            if (!out.open(QIODevice::WriteOnly) || out.write(incoming) != incoming.size() || !out.commit()) {
                save.setText("保存失败，重试");
                return;
            }
            incoming.clear();
            save.hide();
        });
        QObject::connect(&cursorTimer, &QTimer::timeout, ui, [this] {
            if (stage != Active)
                return;
            CURSORINFO info{sizeof(info)};
            QPoint pos{-1, -1};
            const auto r = screens[target.screen].rect;
            if (GetCursorInfo(&info) && info.flags == CURSOR_SHOWING) {
                QPoint p(info.ptScreenPos.x, info.ptScreenPos.y);
                if (r.contains(p))
                    pos = p - r.topLeft();
            }
            if (pos != cursor) {
                cursor = pos;
                json({{"op", "cursor"},
                      {"x", double(pos.x()) / r.width()},
                      {"y", double(pos.y()) / r.height()}});
            }
        });
        QObject::connect(&timer, &QTimer::timeout, ui, [this] { tick(); });
        QObject::connect(&server, &QTcpServer::pendingConnectionAvailable, ui, [this] { accept(); });
        QObject::connect(&udp, &QUdpSocket::readyRead, ui, [this] {
            while (udp.hasPendingDatagrams()) {
                auto d = udp.receiveDatagram(128);
                if (server.isListening() && !peer && d.data() == "CPPC1?" && local(d.senderAddress()))
                    udp.writeDatagram(code.toLatin1(), d.senderAddress(), d.senderPort());
            }
        });
        QObject::connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, ui, [this] {
            if (writable && syncText)
                json({{"op", "clip"}, {"text", QGuiApplication::clipboard()->text().left(4096)}});
        });
        refresh();
    }
    ~State() {
        off();
    }
    void reload() {
        trusted.clear();
        if (!allowTrust)
            return;
        for (auto id : grants.childGroups())
            trusted.addItem(grants.value(id + "/name").toString() + " · " + id.left(8) +
                                (pc::savedGrant(grants, id).value_or(false) ? " 操控" : " 观看"),
                            id);
        forget.setEnabled(trusted.count() > 0);
    }
    void refresh() {
        bool wait = stage == Approval, on = stage == Active, enabled = server.isListening();
        net.setEnabled(!enabled);
        qr.setVisible(enabled && !peer);
        remember.setVisible(wait && allowTrust);
        for (QWidget *w : QList<QWidget *>{&view, &reject, &prompt})
            w->setVisible(wait);
        control.setVisible(wait && request["control"].toBool());
        refreshFile();
        privacy.setEnabled(on && emergency);
        for (QWidget *w : QList<QWidget *>{&pad, &clipboard, &micDevice, &extend})
            w->setEnabled(!enabled);
        toggle.setText(enabled ? "紧急断开并关闭" : "开启被控");
        QTimer::singleShot(0, ui, [this] { ui->adjustSize(); });
    }
    void refreshFile() {
        using Phase = pc::FileSender::Phase;
        file.setEnabled(writable && !upload.pending());
        QString text;
        switch (upload.phase()) {
        case Phase::Idle: break;
        case Phase::Invalid: text = "请选择可读取的 1 B 至 16 MiB 文件"; break;
        case Phase::Sending: text = "正在向手机发送文件…"; break;
        case Phase::Legacy: text = "文件已排队 · 此手机版本无法确认接收或保存"; break;
        case Phase::Queued: text = "文件已排队 · 等待手机确认接收"; break;
        case Phase::Received: text = "手机已接收 · 等待在手机上保存"; break;
        case Phase::Saved: text = "手机已保存文件"; break;
        case Phase::Busy: text = "手机正忙 · 请先在手机上完成文件操作，再点「发文件」重发"; break;
        case Phase::Cancelled: text = "手机已取消保存 · 可点「发文件」重发"; break;
        case Phase::Failed: text = "手机保存失败 · 请检查手机后点「发文件」重发"; break;
        case Phase::TimedOut: text = "上一份文件确认超时 · 请核对保存结果后再重发"; break;
        case Phase::Interrupted: text = "上一份文件传输中断 · 未确认是否保存，请核对后再重发"; break;
        }
        if (fileStatus.text() == text && fileStatus.isHidden() == text.isEmpty())
            return;
        fileStatus.setText(text);
        fileStatus.setVisible(!text.isEmpty());
        if (ui->isVisible())
            ui->adjustSize();
    }
    bool local(QHostAddress ip) {
        auto addr = ip.toIPv4Address();
        return isPrivateIpv4(addr) &&
               sameSubnet(addr, lan.ip().toIPv4Address(), lan.netmask().toIPv4Address());
    }
    bool present() {
        for (auto &n : QNetworkInterface::allInterfaces())
            if (n.flags().testFlag(QNetworkInterface::IsRunning))
                for (auto a : n.addressEntries())
                    if (a.ip() == lan.ip() && a.netmask() == lan.netmask())
                        return true;
        return false;
    }
    void start() {
        lan = net.currentData().value<QNetworkAddressEntry>();
        if (!present() || !pc::unlocked())
            return off("请检查网卡和锁屏状态");
        tls = generateCryptoIdentity();
        if (!tls.isValid())
            return off("证书创建失败");
        auto cfg = QSslConfiguration::defaultConfiguration();
        cfg.setLocalCertificate(tls.certificate);
        cfg.setPrivateKey(tls.privateKey);
        cfg.setPeerVerifyMode(QSslSocket::VerifyNone);
        cfg.setProtocol(QSsl::TlsV1_2OrLater);
        server.setSslConfiguration(cfg);
        server.setHandshakeTimeout(5000);
        if (!server.listen(lan.ip()))
            return off("无法开启加密监听");
        bool discover = udp.bind(QHostAddress::AnyIPv4, 47732, QUdpSocket::DontShareAddress);
        code = QString("CPPC1|%1|%2|%3").arg(lan.ip().toString()).arg(server.serverPort()).arg(tls.pin);
        auto image = QrImageProvider().requestImage(code, nullptr, {280, 280});
        qr.setPixmap(QPixmap::fromImage(image));
        status.setText(discover ? "手机进入「电脑直控」选择附近电脑或扫码" : "附近发现不可用，请扫码");
        emergency = RegisterHotKey(HWND(ui->winId()), 37, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_F12);
        if (!emergency)
            return off("Ctrl + Alt + F12 被占用，无法注册紧急断开");
        timer.start(200);
        refresh();
    }
    void off(QString reason = "被控已关闭") {
        timer.stop();
        udp.close();
        server.close();
        if (emergency)
            UnregisterHotKey(HWND(ui->winId()), 37);
        emergency = false;
        end(reason);
    }
    void end(QString reason) {
        stage = Idle;
        pointerNotice.invalidate();
        inputWarning.hide();
        writable = false;
        identity.clear();
        ++generation;
        if (peer) {
            auto s = std::exchange(peer, nullptr);
            s->disconnect(ui);
            s->abort();
            s->deleteLater();
        }
        input.reset();
        target = {};
        mic.reset();
        micSink = nullptr;
        setCurtain(false);
        audio = std::jthread();
        audioTimeline = {};
        video = std::jthread();
        cursorTimer.stop();
        syncText = false;
        save.hide();
        incoming.clear();
        rx.clear();
        download.clear();
        filename.clear();
        upload.resetSession();
        status.setText(reason);
        refresh();
    }
    void tick() {
        if (!pc::unlocked() || !present())
            return off("已锁屏或网络变化，被控已关闭");
        if (peer && lease.elapsed() > (stage == Approval ? 30000 : 5000))
            return end("连接超时，已释放输入");
        if (stage != Active)
            return;
        if (ui->isMinimized())
            ui->showNormal();
        if (writable) {
            const bool higher = pc::foregroundHasHigherIntegrity();
            if (higher != !inputWarning.isHidden()) {
                inputWarning.setVisible(higher);
                ui->adjustSize();
                json({{"op", "inputPrivilege"}, {"higher", higher}});
            }
        }
        if (request["adaptive"].toBool()) {
            auto bytes = peer->bytesToWrite() + peer->encryptedBytesToWrite();
            int max = request["rate"].toInt();
            high = bytes > target.rate * 15000 ? qMin(4, high + 1) : 0;
            low = pc::recoveryScore(low, target.rate, bytes);
            int next = pc::nextRate(target.rate, max, request["adaptive"].toBool(), high, low);
            if (next != target.rate && !stream({target.screen, next}))
                return;
        }
        if (upload.pending()) {
            const auto before = upload.phase();
            const bool available = peer->bytesToWrite() + peer->encryptedBytesToWrite() < 512 * 1024;
            if (!upload.tick(*peer, available))
                return end("文件发送失败或停滞，已断开");
            if (before != upload.phase())
                refreshFile();
        }
    }
    void json(QJsonObject j) {
        if (peer)
            peer->write(pc::hostPacket('J', jsonLine(j)));
    }
    void accept() {
        while (server.hasPendingConnections()) {
            auto s = qobject_cast<QSslSocket *>(server.nextPendingConnection());
            if (!s)
                continue;
            if (peer || !server.isListening() || !local(s->peerAddress()) ||
                s->localCertificate() != tls.certificate) {
                s->abort();
                s->deleteLater();
                continue;
            }
            peer = s;
            upload.resetSession();
            stage = Hello;
            lease.start();
            s->setSocketOption(QAbstractSocket::LowDelayOption, 1);
            s->setReadBufferSize(262144);
            challenge = QUuid::createUuid().toString(QUuid::Id128);
            auto proof = signComputerOffer(dataDir() + pc::identityFile(administrator), tls.pin.toLatin1(), challenge);
            if (proof.signature.isEmpty())
                return end("电脑身份验证不可用");
            json({{"nonce", challenge},
                  {"deferCheck", true},
                  {"pcKey", b64(proof.publicKey)},
                  {"pcSig", b64(proof.signature)},
                  {"mac", net.currentText().section(' ', 0, 0)}});
            QObject::connect(s, &QSslSocket::disconnected, ui, [this, s] {
                if (peer == s)
                    end("已断开 · 等待连接");
            });
            QObject::connect(s, &QSslSocket::readyRead, ui, [this, s] {
                if (peer == s)
                    read();
            });
            refresh();
            read();
        }
    }
    void read() {
        rx += peer->readAll();
        while (peer && rx.size() >= 4) {
            auto n = readU32(rx);
            if (!n || n > 65537)
                return end("无效数据");
            if (rx.size() < n + 4)
                return;
            char type = rx.at(4);
            auto body = rx.mid(5, n - 1);
            rx.remove(0, n + 4);
            if (type == 'J') {
                auto j = parseJsonObject(body);
                if (stage == Hello)
                    hello(j);
                else if (stage == Active)
                    handle(j);
                else
                    return end("未授权");
            } else if (stage == Active && writable) {
                if (type == 'M' && micSink && body.size() <= 4096 && body.size() % 2 == 0) {
                    micSink->write(pc::microphonePcm(body, mic->format()));
                }
                if (type == 'F' && !filename.isEmpty())
                    receive(body);
            } else
                return end("无权限");
        }
    }
    void hello(QJsonObject j) {
        identity = pc::verifyPhone(j, tls.pin.toLatin1(), challenge.toLatin1());
        if (identity.isEmpty())
            return end("手机签名无效");
        device = cleanDeviceName(j["name"].toString()).left(32);
        request = j;
        stage = Approval;
        lease.restart();
        std::optional<bool> grant;
        if (allowTrust)
            grant = pc::savedGrant(grants, identity);
        if (pc::mayResume(grant, j["known"].toBool(), j["control"].toBool(), askBeforeConnect))
            return approve(j["control"].toBool(), true);
        const bool canRemember = allowTrust && grants.status() == QSettings::NoError;
        remember.setChecked(canRemember);
        remember.setEnabled(canRemember);
        if (j["deferCheck"].toBool())
            json({{"op", "approval"}});
        prompt.setText(device + "  ·  " + peer->peerAddress().toString() + "\n请核对手机确认码   " +
                       nearbyCheck(tls.pin.toLatin1(), challenge + identity) + "\n" +
                       (j["control"].toBool() ? "请求操控电脑和文件传输" : "请求观看桌面") +
                       (j["audio"].toBool() ? "及声音" : ""));
        status.setText("新请求 · 30 秒内核对，不一致请拒绝");
        ui->showNormal();
        ui->raise();
        refresh();
    }

    void approve(bool allow, bool resumed = false) {
        if (stage != Approval || !pc::unlocked() || lease.elapsed() > 30000)
            return end("请求失效");
        screens = pc::displays();
        if (screens.isEmpty())
            return end("无可用显示器");
        writable = allow && request["control"].toBool();
        // A remembered controller may deliberately request only a view this time.
        // A reconnect must never rewrite its stored permission.
        const bool persist = allowTrust && !resumed && remember.isEnabled() && remember.isChecked();
        if (allowTrust && !resumed && (persist || grants.contains(identity + "/control"))) {
            if (!pc::updateGrant(grants, identity, device, persist ? std::optional(writable) : std::nullopt))
                return off("保存授权失败");
            reload();
        }
        input = std::make_unique<pc::Input>();
        if (writable && micDevice.currentIndex() > 0) {
            QAudioFormat f;
            f.setSampleRate(48000);
            const auto output = micDevice.currentData().value<QAudioDevice>();
            for (auto type : {QAudioFormat::Int16, QAudioFormat::Float}) {
                f.setSampleFormat(type);
                f.setChannelCount(1);
                if (!output.isFormatSupported(f))
                    f.setChannelCount(2);
                if (!output.isFormatSupported(f))
                    continue;
                mic = std::make_unique<QAudioSink>(output, f);
                mic->setBufferSize(f.bytesForDuration(80000));
                micSink = mic->start();
                if (micSink)
                    break;
                mic.reset();
            }
        }
        QJsonArray names;
        for (auto d : screens)
            names.append(d.name + QString(" · %1 × %2").arg(d.rect.width()).arg(d.rect.height()));
        json({{"op", "ok"},
              {"screens", names},
              {"control", writable},
              {"trusted", resumed || persist},
              {"administrator", administrator},
              {"mic", micSink != nullptr},
              {"clip", writable && clipboard.isChecked()},
              {"pad", writable && pad.isChecked() && input->gamepad()}});
        stage = Active;
        lease.restart();
        cursorTimer.start(20);
        const int rate = qBound(4, request["rate"].toInt(16), 100);
        request["rate"] = rate;
        if (!stream({0, rate}))
            return;
        ui->showNormal();
        ui->raise();
        const QString micNotice = writable && micDevice.currentIndex() > 0 && !micSink
                                      ? "\n麦克风回传不可用，请检查 48 kHz 播放端点"
                                      : "";
        status.setText((writable ? "正在被控  ·  " : "仅观看  ·  ") + device + micNotice +
                       "\nCtrl + Alt + F12 紧急断开");
        refresh();
    }
    bool stream(pc::StreamTarget next) {
        cursor = {-1, -1};
        ++generation;
        // Held keys and buttons have no new down event after a bitrate adjustment.
        if (!target.onlyRateChanges(next))
            input->release();
        target = next;
        high = low = 0;
        audio = std::jthread();
        video = std::jthread();
        pc::Profile p{qBound(360, request["height"].toInt(1080), 2160),
                      qBound(15, request["fps"].toInt(60), 144), target.rate};
        auto send = [this, id = generation](char type, QByteArray data) {
            if (queued > 30 && type != 'E') {
                type = 'E';
                data = "传输队列已满";
            }
            ++queued;
            QMetaObject::invokeMethod(
                ui,
                [this, id, type, data = std::move(data)] {
                    --queued;
                    if (id != generation || !peer)
                        return;
                    if (type == 'E')
                        return end(QString::fromUtf8(data));
                    if (peer->bytesToWrite() + peer->encryptedBytesToWrite() > 8 * 1024 * 1024)
                        return end("连接拥塞，已断开");
                    peer->write(pc::hostPacket(type, data));
                },
                Qt::QueuedConnection);
            return type != 'E';
        };
        try {
            video = std::jthread(pc::video, screens[target.screen], p, send);
            if (request["audio"].toBool())
                audio = std::jthread(pc::audio, writable && request["mute"].toBool(), send,
                                     std::ref(audioTimeline));
        } catch (const std::system_error &) {
            end("无法启动串流线程");
            return false;
        }
        return true;
    }
    void handle(QJsonObject j) {
        auto op = j["op"].toString();
        if (op == "ping") {
            lease.restart();
            json({{"op", "pong"}, {"time", j["time"]}});
            return;
        }
        if (op == "bye")
            return end("手机已断开，等待连接");
        if (op == "screen") {
            const int i = j["k"].toInt(-1);
            const auto decision = target.screenRequest(i, screens.size(), curtain || privacy.isChecked(),
                [this](int index) { return pc::displays().contains(screens.at(index)); });
            switch (decision) {
            case pc::ScreenDecision::Unchanged:
                return;
            case pc::ScreenDecision::Private:
                return json({{"op", "screenBlocked"}, {"reason", "privacy"}});
            case pc::ScreenDecision::Unavailable:
                return json({{"op", "screenBlocked"}, {"reason", "unavailable"}});
            case pc::ScreenDecision::Switch:
                stream({i, target.rate});
                return;
            }
        }
        if (!writable)
            return;
        if (!pc::unlocked())
            return off("电脑已锁定");
        if (op == "fileStatus") {
            const auto before = upload.phase();
            upload.feedback(j);
            if (before != upload.phase())
                refreshFile();
        } else if (op == "sync" && clipboard.isChecked())
            syncText = j["enabled"].toBool();
        else if (op == "clip" && syncText) {
            auto text = j["text"].toString().left(4096);
            if (QGuiApplication::clipboard()->text() != text)
                QGuiApplication::clipboard()->setText(text);
        } else if (op == "file" && filename.isEmpty()) {
            auto size = j["size"].toInt();
            // Keep the current bytes stable even while the native save dialog pumps events.
            if (!incoming.isEmpty()) {
                json({{"op", "fileBusy"}});
                return;
            }
            if (size > 0 && size <= pc::FileSender::limit) {
                filename = "ClearPhone-" + QUuid::createUuid().toString(QUuid::Id128).left(12) + ".bin";
                download.clear();
                expected = size;
            }
        } else if (!input->apply(j, screens[target.screen].rect) &&
                   (!pointerNotice.isValid() || pointerNotice.elapsed() >= 4000)) {
            pointerNotice.start();
            json({{"op", "pointerBlocked"}});
        }
    }
    int expected = 0;
    void receive(QByteArray chunk) {
        if (download.size() + chunk.size() > expected)
            return end("文件大小不符");
        download += chunk;
        if (download.size() != expected)
            return;
        pendingName = std::exchange(filename, {});
        incoming = std::exchange(download, {});
        save.setText(QString("另存手机文件 · %1 KiB").arg((incoming.size() + 1023) / 1024));
        save.show();
        json({{"op", "received"}});
    }
    void sendFile() {
        if (!writable || !peer || upload.pending())
            return;
        // A profile change may restart the encoder while the native dialog is
        // open. Only the same still-authorized phone can receive this choice.
        QPointer<QSslSocket> receiver = peer;
        auto path = QFileDialog::getOpenFileName(ui, "发送文件（最大 16 MiB）");
        if (path.isEmpty() || !receiver || receiver != peer || !writable || upload.pending())
            return;
        if (!upload.begin(path, request, *peer))
            return end("文件发送失败，已断开");
        refreshFile();
    }
    void setCurtain(bool show) {
        if (!show) {
            curtain.reset();
            privacy.setChecked(false);
            return;
        }
        if (curtain) {
            privacy.setChecked(true);
            return;
        }
        auto failed = [this] {
            curtain.reset();
            privacy.setChecked(false);
            status.setText((writable ? "正在被控" : "仅观看") +
                           QStringLiteral(" · 隐私屏未开启，请检查显示设置 · Ctrl + Alt + F12 紧急断开"));
        };
        if (stage != Active || !emergency || !pc::displays().contains(screens.at(target.screen)))
            return failed();
        curtain = std::make_unique<QWidget>(nullptr,
                                            Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                                                Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
        auto label = new QLabel("ClearPhone  ·  正在共享屏幕     Ctrl + Alt + F12 断开", curtain.get());
        label->setStyleSheet("color:#eee;background:black;padding:12px");
        label->adjustSize();
        label->move(24, 24);
        curtain->setStyleSheet("background:black");
        curtain->setAttribute(Qt::WA_ShowWithoutActivating);
        auto hwnd = HWND(curtain->winId());
        if (!SetWindowDisplayAffinity(hwnd, 0x11))
            return failed();
        auto r = screens[target.screen].rect;
        curtain->show();
        RECT bounds{};
        if (!SetWindowPos(hwnd, HWND_TOPMOST, r.x(), r.y(), r.width(), r.height(), SWP_NOACTIVATE) ||
            !GetWindowRect(hwnd, &bounds) || bounds.left != r.x() || bounds.top != r.y() ||
            bounds.right != r.x() + r.width() || bounds.bottom != r.y() + r.height())
            return failed();
        privacy.setChecked(true);
    }
};
PcHost::PcHost() : state(std::make_unique<State>(this)) {
    WTSRegisterSessionNotification(HWND(winId()), NOTIFY_FOR_THIS_SESSION);
}
PcHost::~PcHost() {
    WTSUnRegisterSessionNotification(HWND(winId()));
}
void PcHost::done(int result) {
    state->off();
    QDialog::done(result);
}
bool PcHost::nativeEvent(const QByteArray &type, void *message, qintptr *result) {
    MSG *m = static_cast<MSG *>(message);
    if (((m->message == WM_HOTKEY && m->wParam == 37) ||
         (m->message == WM_WTSSESSION_CHANGE &&
          (m->wParam == WTS_SESSION_LOCK || m->wParam == WTS_CONSOLE_DISCONNECT))) &&
        state) {
        state->off();
        return true;
    }
    return QDialog::nativeEvent(type, message, result);
}
void PcHost::setAskBeforeConnect(bool ask) {
    state->askBeforeConnect = ask;
}
void PcHost::openPanel(QString preferred) {
    auto &s = *state;
    if (!s.server.isListening()) {
        s.net.clear();
        for (auto n : QNetworkInterface::allInterfaces()) {
            if (!n.flags().testFlag(QNetworkInterface::IsRunning))
                continue;
            for (auto a : n.addressEntries()) {
                if (a.prefixLength() < 8 || a.prefixLength() > 30 || !isPrivateIpv4(a.ip().toString()))
                    continue;
                s.net.addItem(n.hardwareAddress() + " · " + a.ip().toString(), QVariant::fromValue(a));
                if (preferred == a.ip().toString())
                    s.net.setCurrentIndex(s.net.count() - 1);
            }
        }
    }
    showNormal();
    raise();
    activateWindow();
}
