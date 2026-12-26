#pragma once

#include "ViewerAspect.h"

#include <QAbstractNativeEventFilter>
#include <QObject>
#include <QPointer>
#include <QString>
#include <optional>

namespace clearphone { class DirectController; }

class QAction;
class QMenu;
class QSystemTrayIcon;
class QWindow;

class WindowHotkey : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT
    Q_PROPERTY(QString selectedOption READ selectedOption NOTIFY optionChanged)
    Q_PROPERTY(QString keyName READ keyName NOTIFY statusChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(QString warning READ warning NOTIFY statusChanged)
    Q_PROPERTY(bool available READ available NOTIFY statusChanged)
    Q_PROPERTY(bool trayAvailable READ trayAvailable NOTIFY statusChanged)
    Q_PROPERTY(bool alwaysAdmin READ alwaysAdmin NOTIFY adminPreferenceChanged)
    Q_PROPERTY(bool elevated READ elevated CONSTANT)

public:
    explicit WindowHotkey(QObject *parent = nullptr);
    ~WindowHotkey() override;

    bool attach(QWindow *window, clearphone::DirectController *direct);

    QString selectedOption() const { return m_option; }
    QString keyName() const { return m_keyName; }
    QString statusText() const { return m_statusText; }
    QString warning() const { return m_warning; }
    bool available() const { return !m_keyName.isEmpty(); }
    bool trayAvailable() const { return m_tray != nullptr; }
    static std::optional<bool> elevation();
    bool elevated() const { return elevation().value_or(false); }
    bool alwaysAdmin() const { return m_alwaysAdmin; }
    Q_INVOKABLE bool setAlwaysAdmin(bool requested);

    Q_INVOKABLE bool setOption(const QString &option);
    Q_INVOKABLE void setViewerFrame(QSize frame, int rows) { m_aspect.setFrame(m_window, frame, rows); }
    Q_INVOKABLE void zoomViewer() { m_aspect.toggleZoom(); }
    Q_INVOKABLE void toggleWindow();
    Q_INVOKABLE void hideWindow();
    Q_INVOKABLE void showWindow();
    Q_INVOKABLE void minimizeWindow();
    Q_INVOKABLE void quitApplication();

signals:
    void adminPreferenceChanged();
    void optionChanged();
    void statusChanged();
    void viewerToggleRequested();

protected:
    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override;

private:
    void registerHotkey();
    void unregisterHotkey();
    void updateStatus();
    void createTray();
    QIcon trayIcon() const;

    QPointer<clearphone::DirectController> m_direct;
    ViewerAspect m_aspect;
    QPointer<QWindow> m_window;
    QSystemTrayIcon *m_tray = nullptr;
    QString m_option = QStringLiteral("AUTO");
    QString m_keyName;
    QString m_statusText = QStringLiteral("正在检测隐藏快捷键");
    QString m_warning;
    bool m_filterInstalled = false;
    bool m_alwaysAdmin = false;
    bool m_registeredAlt = false;
    bool m_registeredShift = false;
};
