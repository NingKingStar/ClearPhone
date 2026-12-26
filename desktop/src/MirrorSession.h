#pragma once

#include "CryptoIdentity.h"
#include "Protocol.h"

#include <QImage>
#include <QMap>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSslConfiguration>
#include <QTcpSocket>
#include <QThread>
#include <QTimer>
#include <QVariantMap>

struct SwrContext;
class QAudioSink;
class QIODevice;
class QSslServer;
class QSslSocket;
class QUdpSocket;

namespace clearphone {

class DeviceStore;
class VideoDecoder;

class MirrorSession : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList phones READ phones NOTIFY phonesChanged)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString pairCode READ pairCode NOTIFY pairCodeChanged)
    Q_PROPERTY(qint64 expiresAt READ expiresAt NOTIFY pairCodeChanged)
    Q_PROPERTY(bool discoveryAvailable READ discoveryAvailable NOTIFY discoveryChanged)
    Q_PROPERTY(QVariantMap nearbyRequest READ nearbyRequest NOTIFY nearbyRequestChanged)
    Q_PROPERTY(bool connected READ connected NOTIFY controlStatusChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY controlStatusChanged)
    Q_PROPERTY(bool locked READ locked NOTIFY controlStatusChanged)
    Q_PROPERTY(bool grantRequired READ grantRequired NOTIFY controlStatusChanged)
    Q_PROPERTY(bool touchAllowed READ touchAllowed NOTIFY controlStatusChanged)
    Q_PROPERTY(bool navAllowed READ navAllowed NOTIFY controlStatusChanged)
    Q_PROPERTY(bool tapAllowed READ tapAllowed NOTIFY controlStatusChanged)
    Q_PROPERTY(bool liveDragAllowed READ liveDragAllowed NOTIFY controlStatusChanged)
    Q_PROPERTY(QString controlHint READ controlHint NOTIFY controlStatusChanged)
    Q_PROPERTY(bool audioAllowed READ audioAllowed NOTIFY controlStatusChanged)
    Q_PROPERTY(bool audioActive READ audioActive NOTIFY audioChanged)
    Q_PROPERTY(int touchSlop READ touchSlop NOTIFY controlStatusChanged)
    Q_PROPERTY(int longPressMs READ longPressMs NOTIFY controlStatusChanged)
    Q_PROPERTY(bool videoLive READ videoLive NOTIFY videoChanged)
    Q_PROPERTY(bool frameAvailable READ frameAvailable NOTIFY frameChanged)
    Q_PROPERTY(QImage frame READ frame NOTIFY frameChanged)
    Q_PROPERTY(int epoch READ epoch NOTIFY videoChanged)
    Q_PROPERTY(int sourceWidth READ sourceWidth NOTIFY videoChanged)
    Q_PROPERTY(int sourceHeight READ sourceHeight NOTIFY videoChanged)
    Q_PROPERTY(int videoWidth READ videoWidth NOTIFY videoChanged)
    Q_PROPERTY(int videoHeight READ videoHeight NOTIFY videoChanged)
    Q_PROPERTY(int wireFps READ wireFps NOTIFY statsChanged)
    Q_PROPERTY(int displayFps READ displayFps NOTIFY statsChanged)
    Q_PROPERTY(QString hintTitle READ hintTitle NOTIFY hintChanged)
    Q_PROPERTY(QString hintText READ hintText NOTIFY hintChanged)
    Q_PROPERTY(QString qualitySetting READ qualitySetting WRITE setQualitySetting NOTIFY configChanged)
    Q_PROPERTY(int fpsLimit READ fpsLimit WRITE setFpsLimit NOTIFY configChanged)
    Q_PROPERTY(bool smartAuto READ smartAuto NOTIFY configChanged)

public:
    explicit MirrorSession(DeviceStore *trustedStore, QObject *parent = nullptr);
    ~MirrorSession() override;

    QString state() const { return m_state; }
    QString pairCode() const { return m_pairCode; }
    qint64 expiresAt() const { return m_expiresAt; }
    bool discoveryAvailable() const { return m_discoveryAvailable; }
    QVariantMap nearbyRequest() const;
    bool connected() const { return m_connected; }
    bool paused() const { return m_locked || m_grantRequired || m_recovering; }
    bool locked() const { return m_locked; }
    bool grantRequired() const { return m_grantRequired; }
    bool touchAllowed() const { return m_touchAllowed && !paused(); }
    bool navAllowed() const { return m_navAllowed && !paused(); }
    bool tapAllowed() const { return m_tapAllowed; }
    bool liveDragAllowed() const { return m_liveDragAllowed; }
    QString controlHint() const { return m_controlHint; }
    bool audioAllowed() const { return m_audioAllowed; }
    bool audioActive() const { return m_audioSink != nullptr; }
    int touchSlop() const { return m_touchSlop; }
    int longPressMs() const { return m_longPressMs; }
    bool videoLive() const { return m_videoLive; }
    bool frameAvailable() const { return !m_frame.isNull(); }
    QImage frame() const { return m_frame; }
    int epoch() const { return static_cast<int>(m_epoch); }
    int sourceWidth() const { return m_sourceWidth; }
    int sourceHeight() const { return m_sourceHeight; }
    int videoWidth() const { return m_videoWidth; }
    int videoHeight() const { return m_videoHeight; }
    int wireFps() const { return m_wireFps; }
    int displayFps() const { return m_displayFps; }
    QString hintTitle() const;
    QString hintText() const;
    QString qualitySetting() const { return m_qualitySetting; }
    int fpsLimit() const { return m_fpsLimit; }
    bool smartAuto() const { return m_qualitySetting == QStringLiteral("auto"); }

    QVariantList phones() const;
    void maintainPresence(const QVariantList &interfaces, bool available);
    bool busy() const;
    Q_INVOKABLE bool invitePhone(const QString &address);
    void setComputerKeyFile(const QString &path) { m_computerKeyFile = path; }
    void setAskBeforeConnect(bool ask) { m_askBeforeConnect = ask; }
    void setApprovalAllowed(bool allowed) { m_approvalAllowed = allowed; }

public slots:
    bool startReverse(const QString &address, const QString &netmask,
                      const QString &interfaceName, bool discover,
                      QString *error = nullptr);
    bool connectPhoneCode(const QString &code, QString *error = nullptr);
    void disconnectSession();
    bool answerNearby(const QString &id, bool allow, bool remember);
    void setAudioEnabled(bool enabled);
    void setQualitySetting(const QString &setting);
    void setFpsLimit(int limit);
    void sendSync();
    void sendNav(const QString &action);
    void sendTouch(const QJsonObject &event);
    Q_INVOKABLE void refreshControlStatus();
    void setInteracting(bool interacting);

signals:
    void phonesChanged();
    void stateChanged();
    void pairCodeChanged();
    void discoveryChanged();
    void nearbyRequestChanged();
    void controlStatusChanged();
    void audioChanged();
    void videoChanged();
    void frameChanged();
    void statsChanged();
    void hintChanged();
    void configChanged();
    void notice(const QString &message);
    void sessionEnded(const QString &reason);
    void trustedDeviceRemembered(const QVariantMap &record);
    void decodePacket(const QByteArray &payload, qint64 pts, quint32 epoch, bool keyframe);
    void resetDecoder();

private slots:
    void acceptServerConnection();
    void onDiscoveryDatagram();
    void onVideoReady(QTcpSocket *socket, const QByteArray &data);
    void onLine(QTcpSocket *socket, const QJsonObject &message);
    void onFrameDecoded(const QImage &image, quint32 epoch, qint64 pts);
    void onDecoderError(const QString &message, quint32 epoch);
    void tick();

private:
    struct PhoneEndpoint {
        QString ip;
        quint16 port = 0;
        QByteArray pin;
        QByteArray token;
    };

    enum class Role { Unknown, Discover, Control, Video };

    bool listenReverse(bool discover, bool passive, QString *error);
    QVariantMap route(const QHostAddress &peer, const QString &local = {}) const;
    void resetInternal(bool keepConfig = true);
    void setState(const QString &state);
    void setHint(const QString &title, const QString &text);
    void closeServer();
    void closeDiscovery();
    void closeControl();
    void closeVideo();
    void closeAudio();
    void setupServerConfiguration();
    void handleSocketBytes(QTcpSocket *socket, const QByteArray &data);
    bool handleAuthLine(QSslSocket *socket, const QJsonObject &message);
    void acceptControl(QSslSocket *socket, const QByteArray &token, const QJsonObject &message);
    void acceptVideo(QSslSocket *socket);
    void startPhoneControl(const PhoneEndpoint &endpoint);
    void startPhoneVideo();
    void connectClientSocket(QSslSocket *socket, const PhoneEndpoint &endpoint,
                             const QString &role, bool video);
    void verifyClientPin(QSslSocket *socket, const PhoneEndpoint &endpoint,
                         const QString &role, bool video);
    void applyControlStatus(const QJsonObject &message);
    void applyPauseState(bool wasPaused);
    void requestVideo();
    void requestVideoRetry();
    void sendControl(const QJsonObject &message);
    void sendConfigNow();
    void processPacket(const Packet &packet);
    void startAudioSink();
    void stopVideoForPause();
    void finishSession(const QString &reason);
    void acceptDiscovery(QSslSocket *socket, const QJsonObject &message);
    QVariantMap discoveryOffer() const;
    bool localPeer(const QHostAddress &address) const;
    QByteArray randomHex(int bytes) const;

    DeviceStore *m_trusted = nullptr;
    CryptoIdentity m_identity;
    QSslConfiguration m_sslConfig;
    QSslServer *m_server = nullptr;
    QUdpSocket *m_discovery = nullptr;
    QPointer<QSslSocket> m_control;
    QPointer<QSslSocket> m_video;
    QPointer<QSslSocket> m_requestSocket;
    QPointer<QSslSocket> m_grantSocket;
    bool m_passive = false;
    QVariantList m_routes;
    struct Presence { QString name, nonce; qint64 seen; };
    QMap<QString, Presence> m_phones;
    QString m_invitedPeer, m_invitation, m_invitedNonce;
    quint32 m_decodeGeneration = 0;

    QHash<QTcpSocket *, Role> m_roles;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    QHash<QTcpSocket *, QByteArray> m_tokens;
    QSet<QTcpSocket *> m_peers;

    QByteArray m_pin;
    QByteArray m_expectedToken;
    QByteArray m_grantToken;
    QString m_grantPeer;
    QString m_sessionMode;
    QString m_interfaceAddress;
    QString m_interfaceNetmask;
    QString m_interfaceName;
    PhoneEndpoint m_phoneEndpoint;
    QByteArray m_resumeKey;
    QByteArray m_controlToken;
    QString m_originalPeer;
    qint64 m_resumeUntil = 0;
    bool m_recovering = false;
    bool m_connected = false;
    bool m_controlConfirmed = false;
    bool m_waitingVideo = false;
    bool m_videoBinary = false;
    bool m_discoveryAvailable = false;
    bool m_expired = false;
    QString m_computerKeyFile;
    bool m_askBeforeConnect = false;
    bool m_approvalAllowed = true;
    bool m_disconnectRequested = false;
    bool m_audioRequested = false;
    bool m_audioAllowed = false;
    bool m_audioPermissionWarned = false;
    bool m_touchAllowed = false;
    bool m_navAllowed = false;
    bool m_tapAllowed = false;
    bool m_liveDragAllowed = false;
    QString m_controlHint;
    bool m_locked = false;
    bool m_grantRequired = false;
    bool m_videoLive = false;
    bool m_dropForSync = false;
    bool m_interacting = false;
    int m_touchSlop = 8;
    int m_longPressMs = 450;
    quint32 m_ipv4Address = 0;
    quint32 m_ipv4Mask = 0;
    int m_serverPort = 0;
    int m_revision = 0;
    int m_videoRetry = 0;
    int m_sourceWidth = 0;
    int m_sourceHeight = 0;
    int m_videoWidth = 0;
    int m_videoHeight = 0;
    int m_wireFps = 0;
    int m_displayFps = 0;
    int m_qualityLevel = 2;
    int m_pressure = 0;
    int m_stableFrames = 0;
    int m_decoderPending = 0;
    int m_wireFrames = 0;
    int m_displayFrames = 0;
    int m_fpsLimit = 60;
    quint32 m_epoch = 0;
    qint64 m_lastPacket = 0;
    qint64 m_lastControl = 0;
    qint64 m_lastFrameAt = 0;
    qint64 m_fpsStamp = 0;
    qint64 m_changedAt = 0;
    qint64 m_noFrameSince = 0;
    QTimer m_tickTimer;
    QTimer m_expiryTimer;
    QTimer m_resumeTimer;
    QTimer m_networkTimer;
    QTimer m_retryTimer;
    QTimer m_pingTimer;
    QTimer m_acceptTimer;
    QByteArray m_controlBuffer;
    QByteArray m_phoneVideoBuffer;
    PacketParser m_packetParser;
    bool m_skipPartialMedia = false;
    QString m_state = QStringLiteral("disconnected");
    QString m_pairCode;
    QString m_hintTitle = QStringLiteral("连接手机");
    QString m_hintText = QStringLiteral("选择附近连接或粘贴配对码，投屏画面会显示在这里。");
    QString m_qualitySetting = QStringLiteral("auto");
    qint64 m_expiresAt = 0;
    QVariantMap m_requestInfo;
    QImage m_frame;
    QThread m_decoderThread;
    VideoDecoder *m_decoder = nullptr;
    SwrContext *m_resampler = nullptr;
    QAudioSink *m_audioSink = nullptr;
    QIODevice *m_audioDevice = nullptr;
    int m_connectTimeoutMs = 6500;
};

} // namespace clearphone

