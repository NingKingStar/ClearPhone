#include "AppController.h"
#include "QrImageProvider.h"
#include "PcHost.h"
#include "VideoItem.h"
#include "WindowHotkey.h"

#include <QApplication>
#include <QDir>
#include <QMessageBox>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QtQml>
#include <memory>
#ifdef Q_OS_WIN
#include <QWinEventNotifier>
#include <windows.h>
#include <shellapi.h>
#endif

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("ClearPhone"));
    QCoreApplication::setApplicationName(QStringLiteral("ClearPhone"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.18.1"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    qmlRegisterType<VideoItem>("ClearPhone.Native", 1, 0, "VideoItem");

    WindowHotkey hotkey;
#ifdef Q_OS_WIN
    // The close button hides to tray. Reopening must not start another
    // controller with its own display guard for the same phone.
    struct ActivationEvent {
        HANDLE handle = nullptr;
        ~ActivationEvent() { if (handle) CloseHandle(handle); }
    } activation;
    std::unique_ptr<QWinEventNotifier> notifier;
    if (!qEnvironmentVariableIsSet("CLEARPHONE_SMOKE_TEST")) {
        constexpr auto eventName = L"Local\\ClearPhone.ShowMain";
        if (const HANDLE running = OpenEventW(EVENT_MODIFY_STATE, FALSE, eventName)) {
            SetEvent(running);
            CloseHandle(running);
            return 0;
        }
        // Resolve startup privilege before creating the tray, ADB controllers,
        // network services or the single-instance event. No user arguments are
        // forwarded to the elevated process.
        if (hotkey.alwaysAdmin() && WindowHotkey::elevation() == false &&
            !application.arguments().contains(QStringLiteral("--elevated-start"))) {
            const auto exe = QDir::toNativeSeparators(application.applicationFilePath()).toStdWString();
            const auto dir = QDir::toNativeSeparators(application.applicationDirPath()).toStdWString();
            SHELLEXECUTEINFOW launch{};
            launch.cbSize = sizeof(launch);
            launch.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
            launch.lpVerb = L"runas";
            launch.lpFile = exe.c_str();
            launch.lpDirectory = dir.c_str();
            launch.lpParameters = L"--elevated-start";
            launch.nShow = SW_SHOWNORMAL;
            if (ShellExecuteExW(&launch))
                return 0;
            const auto error = GetLastError();
            if (error != ERROR_CANCELLED)
                QMessageBox::warning(nullptr, QStringLiteral("ClearPhone"),
                    QStringLiteral("无法取得管理员权限，将以普通权限启动。Windows 错误 %1").arg(error));
        }
        activation.handle = CreateEventW(nullptr, FALSE, FALSE, eventName);
        if (!activation.handle && GetLastError() == ERROR_ACCESS_DENIED) {
            QMessageBox::information(nullptr, QStringLiteral("ClearPhone"),
                                     QStringLiteral("已有不同权限的实例，请在托盘打开或退出 ClearPhone。"));
            return 0;
        }
        if (activation.handle && GetLastError() == ERROR_ALREADY_EXISTS) {
            SetEvent(activation.handle);
            return 0;
        }
        if (activation.handle) {
            notifier = std::make_unique<QWinEventNotifier>(activation.handle);
            QObject::connect(notifier.get(), &QWinEventNotifier::activated,
                             &hotkey, &WindowHotkey::showWindow);
        }
    }
#endif
    clearphone::AppController controller;
    PcHost pcHost;
    pcHost.setAskBeforeConnect(controller.askBeforeConnect());
    QObject::connect(&controller, &clearphone::AppController::connectionPolicyChanged,
                     &pcHost, [&] { pcHost.setAskBeforeConnect(controller.askBeforeConnect()); });
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("pcHost", &pcHost);
    engine.addImageProvider(QStringLiteral("qr"), new QrImageProvider);
    engine.rootContext()->setContextProperty(QStringLiteral("app"), &controller);
    engine.rootContext()->setContextProperty(QStringLiteral("direct"), controller.direct());
    engine.rootContext()->setContextProperty(QStringLiteral("mirror"), controller.mirror());
    engine.rootContext()->setContextProperty(QStringLiteral("hotkey"), &hotkey);

    // The two short packaging checks only load the UI. Keep longer interactive
    // test sessions and normal startup unchanged.
    const bool packageCheck = qEnvironmentVariable("CLEARPHONE_SMOKE_TEST") == "1";
    if (packageCheck) {
        engine.setInitialProperties({{QStringLiteral("packageCheck"), true}});
    } else {
        QObject::connect(&engine, &QQmlApplicationEngine::objectCreated, &application,
                         [&hotkey, &controller](QObject *object, const QUrl &) {
            if (auto *window = qobject_cast<QWindow *>(object))
                hotkey.attach(window, controller.direct());
        }, Qt::QueuedConnection);
    }
    QObject::connect(&application, &QCoreApplication::aboutToQuit,
                     &controller, &clearphone::AppController::shutdown);

    engine.loadFromModule("ClearPhone", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    if (packageCheck && engine.rootObjects().first()->property("visible").toBool())
        return 1;
    if (qEnvironmentVariableIsSet("CLEARPHONE_SMOKE_TEST")) {
        // Longer isolated runs exercise the packaged UI alongside an installed client.
        const int ms = qEnvironmentVariableIntValue("CLEARPHONE_SMOKE_TEST");
        QTimer::singleShot(qBound(1800, ms, 1800000), &application, &QCoreApplication::quit);
    }
    return application.exec();
}
