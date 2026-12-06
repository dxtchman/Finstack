// The window's way to the core: commands run off the window's thread and answer through a callback; the core's
// events arrive as a signal. Values cross as JSON, so QML sees plain objects and lists.
#pragma once

#include <QHash>
#include <QJSValue>
#include <QObject>
#include <QThreadPool>
#include <QUrl>
#include <QVariant>
#include <memory>

class QQmlEngine;
class QWindow;

namespace finstack {
class Core;
}

class Bridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString platform READ platform CONSTANT)
public:
    explicit Bridge(QObject* parent = nullptr);
    ~Bridge() override;

    void setEngine(QQmlEngine* engine) { engine_ = engine; }
    QString platform() const;

    // Runs a core command; callback(ok, result-or-error) on the window's thread.
    Q_INVOKABLE void call(const QString& method, const QVariant& params, const QJSValue& callback = QJSValue());
    // Quick commands only (settings, state): answers at once.
    Q_INVOKABLE QVariant callNow(const QString& method, const QVariant& params = QVariant());
    // The window films and shows play in.
    Q_INVOKABLE void attachVideo(QWindow* window);
    Q_INVOKABLE void detachVideo();
    // Songs in folders the person picked (nothing else on the computer is read): for music.local.play.
    Q_INVOKABLE QVariantList scanFolders(const QStringList& folders);
    Q_INVOKABLE QString localPath(const QUrl& url) const { return url.toLocalFile(); }
    // While Now playing shows and music plays: the screen doesn't sleep or lock by itself (the desktop's
    // org.freedesktop.ScreenSaver Inhibit over D-Bus; nothing happens where there's none).
    Q_INVOKABLE void keepAwake(bool on);

Q_SIGNALS:
    void event(const QString& type, const QVariant& data);

private:
    std::unique_ptr<finstack::Core> core_;
    QThreadPool pool_;
    QQmlEngine* engine_ = nullptr;
    QHash<int, QJSValue> callbacks_;
    int nextId_ = 1;
    bool awake_ = false;
    uint awakeCookie_ = 0;
};
