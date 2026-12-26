#include "WindowHotkey.h"
#include "DirectController.h"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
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

QString startupFile()
{
    return QFileInfo(settingsFile()).dir().filePath(QStringLiteral("startup.ini"));
}
} // namespace

std::optional<bool> WindowHotkey::elevation()
{
#ifdef Q_OS_WIN
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return {};
    TOKEN_ELEVATION info{};
    DWORD size = 0;
    const bool ok = GetTokenInformation(token, TokenElevation, &info, sizeof(info), &size);
    CloseHandle(token);
    if (!ok)
        return {};
    return info.TokenIsElevated != 0;
#else
    return false;
#endif
}

bool WindowHotkey::setAlwaysAdmin(bool requested)
{
    QSettings startup(startupFile(), QSettings::IniFormat);
    startup.setValue(QStringLiteral("requestAdmin"), requested);
    startup.sync();
    const bool saved = startup.status() == QSettings::NoError;
    if (saved)
        m_alwaysAdmin = requested;
    emit adminPreferenceChanged();
    if (!saved)
        QMessageBox::warning(nullptr, QStringLiteral("ClearPhone"), QStringLiteral("无法保存启动权限，请检查用户数据目录。"));
    return saved;
}

WindowHotkey::WindowHotkey(QObject *parent)
    : QObject(parent)
{
    m_alwaysAdmin = QSettings(startupFile(), QSettings::IniFormat).value(QStringLiteral("requestAdmin"), false).toBool();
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

bool WindowHotkey::attach(QWindow *window, clearphone::DirectController *direct)
{
    m_window = window;
    if (!m_window)
        return false;
    m_direct = direct;
    if (m_direct)
        m_direct->setSetupWindow(window);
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
    auto *admin = menu->addAction(QStringLiteral("始终以管理员身份运行（重启生效）"));
    admin->setCheckable(true);
    admin->setChecked(m_alwaysAdmin);
    connect(admin, &QAction::triggered, this, &WindowHotkey::setAlwaysAdmin);
    connect(this, &WindowHotkey::adminPreferenceChanged, admin, [this, admin] {
        admin->setChecked(m_alwaysAdmin);
    });
    menu->addSeparator();
    auto *stop = menu->addAction(QStringLiteral("结束直控并返回"));
    connect(menu, &QMenu::aboutToShow, this, [this, stop] {
        stop->setVisible(m_direct && m_direct->activeViewer());
    });
    connect(stop, &QAction::triggered, this, [this] {
        if (m_direct && m_direct->activeViewer())
            m_direct->stop();
    });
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
    QIcon icon;
    const QStringList paths = {
        QStringLiteral(":/clearphone/clearphone-16.png"),
        QStringLiteral(":/clearphone/clearphone-32.png"),
        QStringLiteral(":/clearphone/clearphone.png")
    };
    for (const QString &path : paths) {
        const QPixmap loaded(path);
        if (!loaded.isNull())
            icon.addPixmap(loaded);
    }
    if (!icon.isNull())
        return icon;

    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient base(0, 0, 64, 64);
    base.setColorAt(0.0, QColor(QStringLiteral("#FFFFFF")));
    base.setColorAt(1.0, QColor(QStringLiteral("#E4E8F0")));
    painter.setBrush(base);
    painter.setPen(QPen(QColor(18, 21, 28, 26), 1.0));
    painter.drawRoundedRect(QRectF(2, 2, 60, 60), 14.5, 14.5);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(QStringLiteral("#171B24")));
    painter.drawRoundedRect(QRectF(21, 16.5, 32, 24), 4.5, 4.5);
    painter.setBrush(QColor(18, 21, 28, 56));
    painter.drawRoundedRect(QRectF(32, 42.5, 11, 1.5), 0.75, 0.75);
    painter.setBrush(QColor(QStringLiteral("#F7F9FC")));
    painter.setPen(QPen(QColor(18, 21, 28, 48), 1.0));
    painter.drawRoundedRect(QRectF(12, 19, 19, 30.5), 4.5, 4.5);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(QStringLiteral("#9E7528")));
    painter.drawEllipse(QPointF(43.5, 28.5), 2.8, 2.8);
    return QIcon(pixmap);
}

void WindowHotkey::toggleWindow()
{
    if (m_direct && m_direct->activeViewer()) {
        m_direct->toggleDirect();
        return;
    }
    if (!m_window)
        return;
    if (m_window->isVisible() && !windowMinimized(m_window))
        m_window->hide();
    else
        showWindow();
}

void WindowHotkey::hideWindow()
{
    if (m_direct && m_direct->activeViewer()) {
        if (m_direct->dockVisible())
            m_direct->toggleDirect();
        else if (windowMinimized(m_direct->activeViewer()))
            m_direct->activeViewer()->hide();
        return;
    }
    if (m_window)
        m_window->hide();
}

void WindowHotkey::showWindow()
{
    if (m_direct && m_direct->activeViewer()) {
        m_direct->bringDirect();
        return;
    }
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
    QWindow *window = m_direct && m_direct->activeViewer() ? m_direct->activeViewer() : m_window.data();
    if (window && window->isVisible())
        window->showMinimized();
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
