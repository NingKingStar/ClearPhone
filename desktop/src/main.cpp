#include "AppController.h"
#include "QrImageProvider.h"
#include "PcHost.h"
#include "VideoItem.h"
#include "WindowHotkey.h"

#include <QApplication>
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
#endif

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("ClearPhone"));
    QCoreApplication::setApplicationName(QStringLiteral("ClearPhone"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.18.0"));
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
        activation.handle = CreateEventW(nullptr, FALSE, FALSE, L"Local\\ClearPhone.ShowMain");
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
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("pcHost", &pcHost);
    engine.addImageProvider(QStringLiteral("qr"), new QrImageProvider);
    engine.rootContext()->setContextProperty(QStringLiteral("app"), &controller);
    engine.rootContext()->setContextProperty(QStringLiteral("direct"), controller.direct());
    engine.rootContext()->setContextProperty(QStringLiteral("mirror"), controller.mirror());
    engine.rootContext()->setContextProperty(QStringLiteral("hotkey"), &hotkey);

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated, &application,
                     [&hotkey, &controller](QObject *object, const QUrl &) {
        if (auto *window = qobject_cast<QWindow *>(object))
            hotkey.attach(window, controller.direct());
    }, Qt::QueuedConnection);
    QObject::connect(&application, &QCoreApplication::aboutToQuit,
                     &controller, &clearphone::AppController::shutdown);

    engine.loadFromModule("ClearPhone", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    if (qEnvironmentVariableIsSet("CLEARPHONE_SMOKE_TEST")) {
        // Longer isolated runs exercise the packaged UI alongside an installed client.
        const int ms = qEnvironmentVariableIntValue("CLEARPHONE_SMOKE_TEST");
        QTimer::singleShot(qBound(1800, ms, 1800000), &application, &QCoreApplication::quit);
    }
    return application.exec();
}
