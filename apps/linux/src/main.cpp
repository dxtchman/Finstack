// Firefin for Linux.
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>

#include <cstdio>

#include "bridge.hpp"

namespace {

// Firefin was called Finstack. The first start moves the old app's folders over, unless Firefin already has its own:
// the data folder (the database with the sign-in, the sound files) and the settings folder.
void moveFromOldName() {
    const QString shared = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString oldData = shared + QStringLiteral("/Finstack/Finstack");
    if (!QFileInfo::exists(data) && QFileInfo::exists(oldData)) {
        QDir().mkpath(QFileInfo(data).absolutePath());
        if (QDir().rename(oldData, data)) {
            QDir().rmdir(shared + QStringLiteral("/Finstack"));  // only when nothing else is left in it
            std::printf("Moved %s to %s\n", qPrintable(oldData), qPrintable(data));
        } else {
            std::printf("Couldn't move %s to %s\n", qPrintable(oldData), qPrintable(data));
        }
    }
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    const QString oldConfig = config + QStringLiteral("/Finstack"), newConfig = config + QStringLiteral("/Firefin");
    if (!QFileInfo::exists(newConfig) && QFileInfo::exists(oldConfig) && QDir().rename(oldConfig, newConfig)) {
        QFile::rename(newConfig + QStringLiteral("/Finstack.conf"), newConfig + QStringLiteral("/Firefin.conf"));
        std::printf("Moved %s to %s\n", qPrintable(oldConfig), qPrintable(newConfig));
    }
    std::fflush(stdout);
}

} // namespace

int main(int argc, char** argv) {
#ifdef Q_OS_LINUX
    // Films and shows draw into a window the player is handed (mpv's "wid"), which Wayland doesn't allow: under
    // Wayland the app runs through XWayland unless told otherwise.
    if (qEnvironmentVariableIsSet("WAYLAND_DISPLAY") && !qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "xcb");
#endif
    QGuiApplication app(argc, argv);
    app.setOrganizationName("Firefin");
    app.setApplicationName("Firefin");
    app.setApplicationVersion(FIREFIN_DESKTOP_VERSION);
    QGuiApplication::setDesktopFileName("firefin");  // the menu entry (firefin.desktop) and its icon
    QIcon icon;
    icon.addFile(QStringLiteral(":/icons/256x256/apps/firefin.png"));
    icon.addFile(QStringLiteral(":/icons/512x512/apps/firefin.png"));
    app.setWindowIcon(icon);
    QQuickStyle::setStyle("Basic");
    moveFromOldName();

    Bridge bridge;
    QQmlApplicationEngine engine;
    bridge.setEngine(&engine);
    engine.rootContext()->setContextProperty("core", &bridge);
    // For working on the look without rebuilding: FIREFIN_QML_DIR loads the window's QML from that folder (which
    // needs a qmldir naming Theme as a singleton), and FIREFIN_DEV hands the window a JSON of start options (the tab,
    // the section, the window's size) as devOptions.
    engine.rootContext()->setContextProperty("devOptions", qEnvironmentVariable("FIREFIN_DEV"));
    const QString qmlDir = qEnvironmentVariable("FIREFIN_QML_DIR");
    engine.load(qmlDir.isEmpty() ? QUrl(QStringLiteral("qrc:/qt/qml/Firefin/Main.qml"))
                                 : QUrl::fromLocalFile(qmlDir + QStringLiteral("/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 1;
    // FIREFIN_START_CHECK=1 (CI): the window has loaded; it quits once it has settled.
    if (qEnvironmentVariableIsSet("FIREFIN_START_CHECK"))
        QTimer::singleShot(2000, &app, [] {
            std::puts("window ready");
            std::fflush(stdout);
            QCoreApplication::exit(0);
        });
    // FIREFIN_SCREENSHOT=<file.png>: the window as drawn after FIREFIN_SCREENSHOT_MS (8 s), saved, then it quits.
    const QString shot = qEnvironmentVariable("FIREFIN_SCREENSHOT");
    if (!shot.isEmpty()) {
        const int ms = qEnvironmentVariableIntValue("FIREFIN_SCREENSHOT_MS");
        QTimer::singleShot(ms > 0 ? ms : 8000, &app, [&engine, shot] {
            auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
            const bool saved = window && window->grabWindow().save(shot);
            std::printf("%s %s\n", saved ? "saved" : "couldn't save", qPrintable(shot));
            std::fflush(stdout);
            QCoreApplication::exit(saved ? 0 : 1);
        });
    }
    return app.exec();
}
