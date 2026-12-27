#pragma once

#include "ViewerAspect.h"
#include "DirectRate.h"
#include <QElapsedTimer>

#include <QDeadlineTimer>
#include <QObject>
#include <QProcess>
#include <QPointer>
#include <QWindow>
#include <QRect>
#include <QSize>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <optional>

class ClearPhoneTests;

namespace clearphone {

class DeviceStore;
class DirectKeyboard;

class DirectController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString bridgeRequest READ bridgeRequest NOTIFY statusChanged)
    Q_PROPERTY(bool available READ available NOTIFY statusChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY statusChanged)
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY statusChanged)
    Q_PROPERTY(QString audioPreference READ audioPreference NOTIFY audioPreferenceChanged)
    Q_PROPERTY(bool checkingAudio READ checkingAudio NOTIFY statusChanged)
    Q_PROPERTY(bool frameReady READ frameReady NOTIFY statusChanged)
    Q_PROPERTY(int renderFps READ renderFps NOTIFY renderFpsChanged)
    Q_PROPERTY(bool canRetry READ canRetry NOTIFY statusChanged)
    Q_PROPERTY(bool dockVisible READ dockVisible NOTIFY dockChanged)
    Q_PROPERTY(int dockY READ dockY NOTIFY dockChanged)
    Q_PROPERTY(int dockWidth READ dockWidth NOTIFY dockChanged)
    Q_PROPERTY(int dockHeight READ dockHeight NOTIFY dockChanged)
    Q_PROPERTY(bool phoneActive READ phoneActive NOTIFY statusChanged)
    Q_PROPERTY(bool keyboardReady READ keyboardReady NOTIFY statusChanged)
    Q_PROPERTY(bool keyboardFailed READ keyboardFailed NOTIFY statusChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY statusChanged)
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY profilesChanged)
    Q_PROPERTY(bool autoBlocked READ autoBlocked NOTIFY statusChanged)

public:
    explicit DirectController(DeviceStore *store, QObject *parent = nullptr);
    ~DirectController() override;

    bool available() const { return m_available; }
    bool ready() const { return m_ready; }
    QString bridgeRequest() const { return m_bridgeRequest; }
    void setAskBeforeConnect(bool ask) { m_askBeforeConnect = ask; }
    void setLanBusy(bool busy) { m_lanBusy = busy; }
    Q_INVOKABLE void answerDirect(QString request, bool allow);
    bool occupied() const { return !m_bridgeRequest.isEmpty() || m_busy || m_running || m_paused || m_scrcpy; }
    bool running() const { return m_running; }
    bool paused() const { return m_paused; }
    bool frameReady() const { return m_frameReady; }
    int renderFps() const { return m_renderFps; }
    bool canRetry() const { return m_canRetry; }
    bool dockVisible() const { return m_dockVisible; }
    int dockY() const { return m_dockY; }
    int dockWidth() const { return m_dockWidth; }
    int dockHeight() const { return m_dockHeight; }
    bool phoneActive() const { return m_phoneActive; }
    QString notice() const { return m_notice; }
    QString error() const { return m_error; }
    QVariantList devices() const { return m_devices; }
    QVariantList profiles() const;
    QString audioPreference() const { return m_audioPreference; }
    bool checkingAudio() const { return m_audioProcess && !m_audioReady; }
    Q_INVOKABLE bool setAudioPreference(const QString &audio);
    bool autoBlocked() const { return m_autoBlocked; }

    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE bool start(const QVariantMap &options);
    Q_INVOKABLE bool stop();
    Q_INVOKABLE bool retry();
    Q_INVOKABLE bool connectSaved(const QString &id = {});
    Q_INVOKABLE bool wirelessPair(const QString &endpoint, const QString &code);
    Q_INVOKABLE bool wirelessConnect(const QString &endpoint);
    Q_INVOKABLE bool forget(const QString &id);
    Q_INVOKABLE bool setPreference(const QString &id, bool automatic);
    void setSetupWindow(QWindow *window) { m_setupWindow = window; }
    QWindow *activeViewer() const { return m_videoHandle ? m_viewer.data() : nullptr; }
    Q_INVOKABLE void setViewer(QWindow *viewer);
    bool keyboardReady() const;
    bool keyboardFailed() const;
    Q_INVOKABLE void sendText(const QString &text);
    Q_INVOKABLE void sendKey(int key, int modifiers);
    Q_INVOKABLE void cancelTyping();
    Q_INVOKABLE void bringDirect();
    Q_INVOKABLE void takeOverComputer();
    Q_INVOKABLE void toggleDirect();
    Q_INVOKABLE void sendNav(const QString &action);
    Q_INVOKABLE void copyText(const QString &text);
    void setDualScreen(bool dualScreen) { m_dualScreen = dualScreen; }
    void setVideoPreferences(const QString &resolution, int fps);
    bool adaptive() const { return m_adaptive; }
    bool hevc() const { return m_hevc; }
    bool setAdaptive(bool enabled);
    bool setHevc(bool enabled);
    void cancelReconnect();
    bool softwareDecoding() const { return m_softwareDecoding; }
    void setSoftwareDecoding(bool enabled) { m_softwareDecoding = enabled; }
    void close();

signals:
    void renderFpsChanged();
    void statusChanged();
    void devicesChanged();
    void profilesChanged();
    void dockChanged();
    void firstFrame();
    void viewEnded();
    void message(const QString &text);
    void audioPreferenceChanged();
    void audioFailed(const QString &text);

private:
    friend class ::ClearPhoneTests;
    QVariantMap savedProfile(const QString &id) const;
    struct CommandResult {
        int code = 1;
        QString out;
        QString err;
        bool timedOut = false;
    };

    QString locateRoot() const;
    bool ensureAdb(QString *error = nullptr);
    CommandResult runCommand(const QString &program, const QStringList &arguments,
                             const QProcessEnvironment &environment,
                             const QString &workingDirectory, int timeoutMs,
                             const QByteArray &input = {}) const;
    QProcessEnvironment safeEnvironment() const;
    QProcessEnvironment adbEnvironment() const;
    QVariantList parseDeviceRows(const QString &text) const;
    QVariantMap deviceIdentity(const QString &serial) const;
    QString profileId(const QVariantMap &identity, const QString &mode) const;
    QString adbProp(const QString &serial, const QString &property, int timeoutMs = 1500) const;
    bool phoneUnlocked(const QString &serial) const;
    int targetSize(const QString &resolution, const QString &wmSize) const;
    bool selectedEndpoint(const QString &raw, QString *ip, quint16 *port,
                          QString *error) const;
    bool startInternal(const QVariantMap &options, bool resuming = false);
    bool useNative(const QVariantMap &options) const;
    void restartVideo(int newRate = 0);
    void applyRate(int rate, int revision);
    void stopProbe();
    QString bridgeCall(const QString &serial, const QString &id, const QString &action,
                       QString *selectedUri = nullptr);
    void pollBridge();
    void cancelBridgePoll();
    void handleBridgeReply(const QString &reply, bool watching);
    void checkBridgeApprovalExpiry();
    void clearBridgeRequest();
    void clearBridge();
    QTimer m_bridgeTimer, m_bridgeWatchdog, m_bridgeApproval;
    QProcess *m_bridgePoll = nullptr;
    QString m_bridgeId, m_bridgeRequest, m_bridgeUri;
    QVariantMap m_bridgePlan;
    bool m_askBeforeConnect = false;
    bool m_lanBusy = false;
    bool m_polling = false;
    QDeadlineTimer m_bridgeExpiry;
    void probeLatency(int rendered);
    int fixedRate(const QString &resolution, int fps, const QString &mode) const;
    void scheduleReconnect(const QString &id);
    bool retryStartup(const QVariantMap &plan);
    QVariantMap matchingDevice(const QString &mode, const QString &id) const;
    QString decoderArgument() const;
    static int nativeBitRate(int fps, const QString &mode);
    void parseScrcpyLine(const QByteArray &line);
    void checkPlayback();
    void startAudio();
    void stopAudio();
    void commitAudio(const QString &audio);
    void failAudio();
    void processFinished(int exitCode);
    void suspendFor(const QString &reason);
    void beginStandby(const QVariantMap &plan, const QString &reason);
    bool retryWaiting();
    int stopProcess(bool keepWaiting);
    void updateDockWindow();
    void layoutViewer();
    void releaseViewer();
    quintptr viewerHandle() const;
    QPointer<QWindow> m_setupWindow;
    ViewerAspect m_aspect;
    QPointer<QWindow> m_viewer;
    quintptr m_videoHandle = 0;
    DirectKeyboard *m_keyboard = nullptr;
    bool canType() const;
    bool singleScreenSession() const;
    bool shouldPrepareRefresh(bool on) const;
    int phoneDisplayState(const QString &serial) const;
    static int displayStateFromDumps(const QString &text);
    static int displaySummaryState(const QString &text);
    int readDisplayProbe(const QString &text);
    static int wakefulnessFromDumps(const QString &text, QString *sleepReason = nullptr);
    int phoneWakefulness(const QString &serial, QString *sleepReason = nullptr) const;
    void checkPhoneDisplay();
    bool setPhoneDisplayPower(const QString &serial, bool on);
    bool acquireDirectWakeLock(const QString &serial);
    void releaseDirectWakeLock();
    void handOverToPhone(bool wakePhone);
    void setNotice(const QString &notice);
    void setError(const QString &error);
    void emitStatus();
    void setRenderFps(int fps);
    quintptr findScrcpyWindow(quint64 processId, QRect *rect = nullptr,
                              bool includeHidden = false) const;

    DeviceStore *m_store = nullptr;
    QString m_preferredResolution;
    int m_preferredFps = 0;
    QByteArray m_identitySalt;
    QString m_root;
    QString m_adbPath;
    QString m_scrcpyPath;
    QString m_serverPath;
    bool m_available = false;
    bool m_ready = false;
    bool m_running = false;
    bool m_paused = false;
    bool m_frameReady = false;
    int m_renderFps = -1;
    QDeadlineTimer m_fpsDeadline;
    bool m_canRetry = false;
    bool m_dockVisible = false;
    bool m_busy = false;
    bool m_refreshing = false;
    bool m_stopping = false;
    bool m_autoBlocked = false;
    bool m_dualScreen = false;
    bool m_adaptive = false;
    bool m_hevc = false;
    DirectRate m_rate;
    QPointer<QProcess> m_echo;
    QElapsedTimer m_ping;
    QTimer m_reconnect;
    QString m_reconnectId;
    int m_attempts = 0;
    bool m_softwareDecoding = false;
    bool m_phoneActive = false;
    bool m_switching = false;
    bool m_displayGuardArmed = false;
    QDeadlineTimer m_recentsWakeDeadline;
    bool m_recentsPanelOn = false;
    int m_recentsRetryTicks = 0;
    int m_recentsOffTicks = 0;
    int m_displayGuardTicks = 0;
    int m_sleepIntentTicks = 0;
    bool m_forceScreenOff = false;
    bool m_directWakeLock = false;
    QString m_wakeLockSerial;
    quint64 m_displayRevision = 0;
    enum class PanelProbe { Compare, Summary, Full };
    PanelProbe m_panelProbe = PanelProbe::Compare;
    QProcess *m_displayProbe = nullptr;
    QByteArray m_displayProbeOutput;
    int m_dockY = 0;
    int m_dockWidth = 204;
    int m_dockHeight = 34;
    QString m_notice;
    QString m_error;
    QVariantList m_devices;
    QProcess *m_adbServer = nullptr;
    QProcess *m_scrcpy = nullptr;
    QByteArray m_stdoutBuffer;
    QByteArray m_stderrBuffer;
    QTimer m_windowTimer;
    QTimer m_watchTimer;
    int m_revision = 0;
    int m_adbPort = 0;
    quint64 m_scrcpyPid = 0;
    QString m_scrcpyTitle;
    QSize m_videoSize;
    QVariantMap m_activePlan;
    QVariantMap m_standbyPlan;
    QByteArray m_generation;
    QString m_quarterTurnTitle;
    QProcess *m_audioProcess = nullptr;
    bool m_audioReady = false;
    QString m_audioPreference = QStringLiteral("phone");
    bool m_checkingGuard = false;
    bool m_transportLost = false;
    QString m_lastPairIp;
    quint16 m_lastPairPort = 0;
    QList<qint64> m_wirelessAttempts;
};

} // namespace clearphone

