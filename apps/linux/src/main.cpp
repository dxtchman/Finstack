// Finstack for Linux and macOS.
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>

#include "bridge.hpp"

int main(int argc, char** argv) {
#ifdef Q_OS_LINUX
    // Films and shows draw into a window the player is handed (mpv's "wid"), which Wayland doesn't allow: under
    // Wayland the app runs through XWayland unless told otherwise.
    if (qEnvironmentVariableIsSet("WAYLAND_DISPLAY") && !qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "xcb");
#endif
    QGuiApplication app(argc, argv);
    app.setOrganizationName("Finstack");
    app.setApplicationName("Finstack");
    app.setApplicationVersion(FINSTACK_DESKTOP_VERSION);
    app.setWindowIcon(QIcon::fromTheme("multimedia-video-player"));
    QQuickStyle::setStyle("Basic");

    Bridge bridge;
    QQmlApplicationEngine engine;
    bridge.setEngine(&engine);
    engine.rootContext()->setContextProperty("core", &bridge);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
                     Qt::QueuedConnection);
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Finstack/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Finstack/Main.qml")));
    return app.exec();
}
