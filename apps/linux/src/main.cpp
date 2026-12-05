// Finstack for Linux.
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>

#include <cstdio>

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
    QGuiApplication::setDesktopFileName("finstack");  // the menu entry (finstack.desktop) and its icon
    app.setWindowIcon(QIcon::fromTheme("finstack", QIcon::fromTheme("multimedia-video-player")));
    QQuickStyle::setStyle("Basic");

    Bridge bridge;
    QQmlApplicationEngine engine;
    bridge.setEngine(&engine);
    engine.rootContext()->setContextProperty("core", &bridge);
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Finstack/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 1;
    // FINSTACK_START_CHECK=1 (CI): the window has loaded; it quits once it has settled.
    if (qEnvironmentVariableIsSet("FINSTACK_START_CHECK"))
        QTimer::singleShot(2000, &app, [] {
            std::puts("window ready");
            std::fflush(stdout);
            QCoreApplication::exit(0);
        });
    return app.exec();
}
