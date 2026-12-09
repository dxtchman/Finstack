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
#include <mutex>

class QQmlEngine;
class QWindow;
class AlsaMidi;

namespace firefin {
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
    // Lyric cards: a new file name in the Pictures folder (Firefin/), and the card and its words on the clipboard.
    Q_INVOKABLE QString lyricCardPath() const;
    Q_INVOKABLE void copyShare(const QString& png, const QString& text) const;
    Q_INVOKABLE void copyText(const QString& text) const;
    // DJ controllers while the DJ Deck shows: every MIDI device's notes and knobs go to the core (dj.deck.midi), and
    // the core's lights back to them. Nothing happens on a build without ALSA.
    Q_INVOKABLE void startMidi();
    Q_INVOKABLE void stopMidi();

    // Updates. The app can update itself when it runs from an AppImage whose folder it can write to.
    // startUpdates: tells the core the app is up (from then it checks GitHub by itself) and answers with
    // app.update.status, plus updatedTo the first time a newer version runs. Not while the window is only being
    // tried out (FIREFIN_START_CHECK, FIREFIN_SCREENSHOT, FIREFIN_NO_UPDATES): then nothing is asked of GitHub.
    Q_INVOKABLE QVariant startUpdates();
    // Puts the downloaded AppImage (app.update's "file") in the running one's place, off the window's thread;
    // updateStaged answers.
    Q_INVOKABLE void stageUpdate(const QString& file, const QString& version);
    // Starts the AppImage again (the new one, once staged) when this one has quit, and quits.
    Q_INVOKABLE void restartToUpdate();

Q_SIGNALS:
    void event(const QString& type, const QVariant& data);
    // ok: the new AppImage is in place ("Restart to update"). Not ok: why; unusable when the download itself is no
    // good (the core should throw it away) rather than the folder.
    void updateStaged(bool ok, const QString& version, const QString& why, bool unusable);

private:
    std::unique_ptr<firefin::Core> core_;
    QThreadPool pool_;
    QQmlEngine* engine_ = nullptr;
    QHash<int, QJSValue> callbacks_;
    int nextId_ = 1;
    bool awake_ = false;
    uint awakeCookie_ = 0;
    QString appImage_;   // the AppImage this runs from, when it can be replaced
    std::mutex midiMutex_;
    std::shared_ptr<AlsaMidi> midi_;
};
