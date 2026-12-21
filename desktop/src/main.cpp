#include "AppController.h"
#include "QrImageProvider.h"
#include "VideoItem.h"
#include "WindowHotkey.h"

#include <QApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QtQml>

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("ClearPhone"));
    QCoreApplication::setApplicationName(QStringLiteral("ClearPhone"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.13.0"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    qmlRegisterType<VideoItem>("ClearPhone.Native", 1, 0, "VideoItem");

    clearphone::AppController controller;
    WindowHotkey hotkey;
    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("qr"), new QrImageProvider);
    engine.rootContext()->setContextProperty(QStringLiteral("app"), &controller);
    engine.rootContext()->setContextProperty(QStringLiteral("direct"), controller.direct());
    engine.rootContext()->setContextProperty(QStringLiteral("mirror"), controller.mirror());
    engine.rootContext()->setContextProperty(QStringLiteral("hotkey"), &hotkey);

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated, &application,
                     [&hotkey](QObject *object, const QUrl &) {
        if (auto *window = qobject_cast<QWindow *>(object))
            hotkey.attach(window);
    }, Qt::QueuedConnection);
    QObject::connect(&application, &QCoreApplication::aboutToQuit,
                     &controller, &clearphone::AppController::shutdown);

    engine.loadFromModule("ClearPhone", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    if (qEnvironmentVariableIsSet("CLEARPHONE_SMOKE_TEST"))
        QTimer::singleShot(1800, &application, &QCoreApplication::quit);
    return application.exec();
}
