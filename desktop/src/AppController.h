#pragma once

#include "DeviceStore.h"
#include "DirectController.h"
#include "MirrorSession.h"

#include <QObject>
#include <QVariantList>

namespace clearphone {

class AppController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList interfaces READ interfaces NOTIFY interfacesChanged)
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY profilesChanged)
    Q_PROPERTY(QString selectedInterface READ selectedInterface WRITE setSelectedInterface
                   NOTIFY selectedInterfaceChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)
    Q_PROPERTY(bool noticeIsError READ noticeIsError NOTIFY noticeChanged)
    Q_PROPERTY(bool askBeforeConnect READ askBeforeConnect WRITE setAskBeforeConnect NOTIFY connectionPolicyChanged)
    Q_PROPERTY(bool dualScreen READ dualScreen WRITE setDualScreen NOTIFY dualScreenChanged)
    Q_PROPERTY(QString directQuality READ directQuality WRITE setDirectQuality
                   NOTIFY directSettingsChanged)
    Q_PROPERTY(int directFps READ directFps WRITE setDirectFps
                   NOTIFY directSettingsChanged)
    Q_PROPERTY(bool directAdaptive READ directAdaptive WRITE setDirectAdaptive NOTIFY directSettingsChanged)
    Q_PROPERTY(bool directHevc READ directHevc WRITE setDirectHevc NOTIFY directSettingsChanged)
    Q_PROPERTY(bool directSoftwareDecoding READ directSoftwareDecoding WRITE setDirectSoftwareDecoding
                   NOTIFY directSettingsChanged)
    Q_PROPERTY(QString directAudio READ directAudio WRITE setDirectAudio
                   NOTIFY directSettingsChanged)
    Q_PROPERTY(QString version READ version CONSTANT)

public:
    explicit AppController(QObject *parent = nullptr);
    ~AppController() override;

    QVariantList interfaces() const { return m_interfaces; }
    QVariantList profiles() const;
    QString selectedInterface() const { return m_selectedInterface; }
    void setSelectedInterface(const QString &address);
    QString notice() const { return m_notice; }
    bool noticeIsError() const { return m_noticeIsError; }
    bool askBeforeConnect() const { return m_askBeforeConnect; }
    void setAskBeforeConnect(bool enabled);
    bool dualScreen() const { return m_dualScreen; }
    void setDualScreen(bool dualScreen);
    QString directQuality() const { return m_directQuality; }
    void setDirectQuality(const QString &quality);
    int directFps() const { return m_directFps; }
    void setDirectFps(int fps);
    bool directAdaptive() const { return m_direct.adaptive(); }
    void setDirectAdaptive(bool enabled);
    bool directHevc() const { return m_direct.hevc(); }
    void setDirectHevc(bool enabled);
    bool directSoftwareDecoding() const { return m_direct.softwareDecoding(); }
    void setDirectSoftwareDecoding(bool enabled);
    QString directAudio() const { return m_direct.audioPreference(); }
    void setDirectAudio(const QString &audio);
    QString version() const;

    DirectController *direct() { return &m_direct; }
    MirrorSession *mirror() { return &m_mirror; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void refreshInterfaces();
    Q_INVOKABLE bool startReverse(const QString &address, bool discover);
    Q_INVOKABLE bool connectPhone(const QString &code);
    Q_INVOKABLE bool startDirect(const QVariantMap &options);
    Q_INVOKABLE bool answerNearby(const QString &id, bool allow, bool remember);
    Q_INVOKABLE bool forgetProfile(const QString &id);
    Q_INVOKABLE bool setProfileAutomatic(const QString &id, bool automatic);
    Q_INVOKABLE bool connectProfile(const QString &id);
    Q_INVOKABLE bool tryAutoConnect();
    Q_INVOKABLE void clearNotice();
    Q_INVOKABLE void shutdown();

signals:
    void interfacesChanged();
    void profilesChanged();
    void selectedInterfaceChanged();
    void noticeChanged();
    void connectionPolicyChanged();
    void dualScreenChanged();
    void directSettingsChanged();

private:
    void setNotice(const QString &message, bool isError = false);
    QVariantMap currentInterface(const QString &address) const;

    DeviceStore m_directStore;
    DeviceStore m_lanStore;
    DirectController m_direct;
    MirrorSession m_mirror;
    QVariantList m_interfaces;
    QString m_selectedInterface;
    QString m_notice;
    bool m_noticeIsError = false;
    bool m_askBeforeConnect = false;
    bool m_dualScreen = false;
    QString m_directQuality = QStringLiteral("1080p");
    int m_directFps = 60;
    bool m_shuttingDown = false;
};

} // namespace clearphone
