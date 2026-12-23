#include "WindowHotkey.h"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QMenu>
#include <QPainter>
#include <QSettings>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QWindow>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

constexpr int kHotkeyAlt = 0x4350;
constexpr int kHotkeyAltShift = 0x4351;

bool windowMinimized(QWindow *window)
{
    return window && window->windowStates().testFlag(Qt::WindowMinimized);
}

QString settingsFile()
{
#ifdef Q_OS_WIN
    const QString local = qEnvironmentVariable("LOCALAPPDATA");
    if (!local.isEmpty())
        return QDir(local).filePath(QStringLiteral("ClearPhone/settings.ini"));
#endif
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(directory);
    return QDir(directory).filePath(QStringLiteral("settings.ini"));
}

} // namespace

WindowHotkey::WindowHotkey(QObject *parent)
    : QObject(parent)
{
    QSettings settings(settingsFile(), QSettings::IniFormat);
    const QString saved = settings.value(QStringLiteral("window/hotkey"), QStringLiteral("AUTO")).toString();
    if (saved == QStringLiteral("ALT") || saved == QStringLiteral("ALT_SHIFT")
        || saved == QStringLiteral("AUTO"))
        m_option = saved;
}

WindowHotkey::~WindowHotkey()
{
    unregisterHotkey();
    if (m_filterInstalled && qApp)
        qApp->removeNativeEventFilter(this);
    if (m_tray) {
        m_tray->hide();
        delete m_tray;
        m_tray = nullptr;
    }
}

bool WindowHotkey::attach(QWindow *window)
{
    m_window = window;
    if (!m_window)
        return false;
    m_window->setIcon(trayIcon());
#ifdef Q_OS_WIN
    if (!m_filterInstalled && qApp) {
        qApp->installNativeEventFilter(this);
        m_filterInstalled = true;
    }
#endif
    createTray();
    registerHotkey();
    return true;
}

bool WindowHotkey::setOption(const QString &option)
{
    if (option != QStringLiteral("AUTO") && option != QStringLiteral("ALT")
        && option != QStringLiteral("ALT_SHIFT"))
        return false;
    if (m_option != option) {
        m_option = option;
        emit optionChanged();
    }
    QSettings settings(settingsFile(), QSettings::IniFormat);
    settings.setValue(QStringLiteral("window/hotkey"), m_option);
    registerHotkey();
    return true;
}

void WindowHotkey::unregisterHotkey()
{
#ifdef Q_OS_WIN
    if (!m_window)
        return;
    const HWND handle = reinterpret_cast<HWND>(m_window->winId());
    if (m_registeredAlt)
        UnregisterHotKey(handle, kHotkeyAlt);
    if (m_registeredShift)
        UnregisterHotKey(handle, kHotkeyAltShift);
#endif
    m_registeredAlt = false;
    m_registeredShift = false;
}

void WindowHotkey::registerHotkey()
{
    unregisterHotkey();
    m_keyName.clear();
    m_warning.clear();
#ifdef Q_OS_WIN
    if (m_window) {
        const HWND handle = reinterpret_cast<HWND>(m_window->winId());
        const UINT flags = MOD_ALT | MOD_NOREPEAT;
        const auto tryAlt = [&] {
            if (m_option != QStringLiteral("AUTO") && m_option != QStringLiteral("ALT"))
                return;
            m_registeredAlt = RegisterHotKey(handle, kHotkeyAlt, flags, 'W');
        };
        const auto tryShift = [&] {
            if (m_option != QStringLiteral("AUTO") && m_option != QStringLiteral("ALT_SHIFT"))
                return;
            m_registeredShift = RegisterHotKey(handle, kHotkeyAltShift, flags | MOD_SHIFT, 'W');
        };
        if (m_option == QStringLiteral("AUTO")) {
            tryAlt();
            if (m_registeredAlt)
                m_keyName = QStringLiteral("Alt+W");
            else
                tryShift();
            if (!m_registeredAlt && m_registeredShift)
                m_keyName = QStringLiteral("Alt+Shift+W");
            if (!m_registeredAlt && m_registeredShift)
                m_warning = QStringLiteral("Alt+W 已占用");
            else if (!m_keyName.isEmpty())
                m_warning.clear();
        } else if (m_option == QStringLiteral("ALT")) {
            tryAlt();
            if (m_registeredAlt)
                m_keyName = QStringLiteral("Alt+W");
        } else {
            tryShift();
            if (m_registeredShift)
                m_keyName = QStringLiteral("Alt+Shift+W");
        }
    }
#endif
    if (m_keyName.isEmpty()) {
        m_statusText = QStringLiteral("快捷键不可用，连接后仍可手动隐藏投屏页");
        m_warning = QStringLiteral("快捷键不可用");
    } else {
        m_statusText = m_keyName + QStringLiteral(" 隐藏 / 恢复投屏页（仅连接后生效）");
    }
    emit statusChanged();
}

void WindowHotkey::updateStatus()
{
    emit statusChanged();
}

void WindowHotkey::createTray()
{
    if (m_tray || !QSystemTrayIcon::isSystemTrayAvailable())
        return;
    m_tray = new QSystemTrayIcon(trayIcon(), this);
    m_tray->setToolTip(QStringLiteral("ClearPhone 轻投屏"));
    auto *menu = new QMenu;
    auto *show = menu->addAction(QStringLiteral("显示轻投屏"));
    auto *hide = menu->addAction(QStringLiteral("隐藏到托盘"));
    auto *minimize = menu->addAction(QStringLiteral("最小化"));
    menu->addSeparator();
    auto *quit = menu->addAction(QStringLiteral("退出"));
    connect(show, &QAction::triggered, this, &WindowHotkey::showWindow);
    connect(hide, &QAction::triggered, this, &WindowHotkey::hideWindow);
    connect(minimize, &QAction::triggered, this, &WindowHotkey::minimizeWindow);
    connect(quit, &QAction::triggered, this, &WindowHotkey::quitApplication);
    m_tray->setContextMenu(menu);
    connect(m_tray, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
            toggleWindow();
    });
    m_tray->show();
    emit statusChanged();
}

QIcon WindowHotkey::trayIcon() const
{
    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(QStringLiteral("#17232d")));
    painter.drawRoundedRect(QRectF(4, 4, 56, 56), 14, 14);
    painter.setBrush(Qt::white);
    painter.drawRoundedRect(QRectF(14, 14, 31, 25), 5, 5);
    painter.drawRect(QRectF(20, 42, 19, 4));
    painter.drawRect(QRectF(28, 37, 3, 7));
    painter.setBrush(QColor(QStringLiteral("#f5f4f0")));
    painter.drawRoundedRect(QRectF(39, 25, 14, 27), 4, 4);
    painter.setBrush(QColor(QStringLiteral("#75c592")));
    painter.drawRoundedRect(QRectF(43, 30, 6, 15), 2, 2);
    return QIcon(pixmap);
}

void WindowHotkey::toggleWindow()
{
    if (!m_window)
        return;
    if (m_window->isVisible() && !windowMinimized(m_window))
        m_window->hide();
    else
        showWindow();
}

void WindowHotkey::hideWindow()
{
    if (m_window)
        m_window->hide();
}

void WindowHotkey::showWindow()
{
    if (!m_window)
        return;
    if (windowMinimized(m_window))
        m_window->showNormal();
    else
        m_window->show();
    m_window->raise();
    m_window->requestActivate();
}

void WindowHotkey::minimizeWindow()
{
    if (m_window && m_window->isVisible())
        m_window->showMinimized();
}

void WindowHotkey::quitApplication()
{
    if (m_tray)
        m_tray->hide();
    QCoreApplication::quit();
}

bool WindowHotkey::nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result)
{
    Q_UNUSED(eventType);
    Q_UNUSED(result);
#ifdef Q_OS_WIN
    const MSG *native = static_cast<const MSG *>(message);
    if (native && native->message == WM_HOTKEY
        && (native->wParam == kHotkeyAlt || native->wParam == kHotkeyAltShift)) {
        QMetaObject::invokeMethod(this, &WindowHotkey::viewerToggleRequested, Qt::QueuedConnection);
        return true;
    }
#endif
    return false;
}
