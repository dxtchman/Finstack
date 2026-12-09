#include "bridge.hpp"

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QJsonDocument>
#include <QQmlEngine>
#include <QStandardPaths>
#include <QSysInfo>
#include <QWindow>
#include <QDir>

#include "firefin/core.hpp"
#ifdef Q_OS_LINUX
#include "appimage_update.hpp"
#endif
#ifdef FIREFIN_HAS_ALSA
#include "midi_alsa.hpp"
#endif

namespace {

QVariant toVariant(const firefin::Json& j) {
    // Wrapped so a bare value (a string, a number) parses too.
    const QByteArray text = QByteArray::fromStdString(firefin::Json{{"v", j}}.dump());
    return QJsonDocument::fromJson(text).object().value("v").toVariant();
}

firefin::Json toJson(const QVariant& v) {
    if (!v.isValid() || v.isNull()) return firefin::Json::object();
    QVariant plain = v;
    if (plain.userType() == qMetaTypeId<QJSValue>()) plain = plain.value<QJSValue>().toVariant();
    const QJsonDocument doc = QJsonDocument::fromVariant(QVariantMap{{"v", plain}});
    try {
        return firefin::Json::parse(doc.toJson(QJsonDocument::Compact).toStdString()).value("v", firefin::Json::object());
    } catch (const std::exception&) {
        return firefin::Json::object();
    }
}

} // namespace

Bridge::Bridge(QObject* parent) : QObject(parent) {
    firefin::CoreConfig c;
    const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(data);
    c.dataDir = data.toStdString();
#ifdef Q_OS_MACOS
    c.platform = "macos";
#else
    c.platform = "linux";
#endif
    c.deviceName = QSysInfo::machineHostName().toStdString();
    c.clientName = "Firefin";
    c.clientVersion = FIREFIN_DESKTOP_VERSION;
    core_ = std::make_unique<firefin::Core>(c);
    core_->setEventSink([this](const std::string& type, const std::string& json) {
#ifdef FIREFIN_HAS_ALSA
        // The controllers' lights go straight out, not through the window.
        if (type == "dj.deck.lights") {
            std::shared_ptr<AlsaMidi> midi;
            {
                std::lock_guard<std::mutex> g(midiMutex_);
                midi = midi_;
            }
            if (!midi) return;
            std::vector<std::array<int, 3>> out;
            try {
                for (const auto& m : firefin::Json::parse(json).value("messages", firefin::Json::array()))
                    if (m.is_array() && m.size() >= 3) out.push_back({m[0].get<int>(), m[1].get<int>(), m[2].get<int>()});
            } catch (const std::exception&) {
            }
            midi->send(out);
            return;
        }
#endif
        QVariant data;
        try {
            data = toVariant(firefin::Json::parse(json));
        } catch (const std::exception&) {
        }
        const QString t = QString::fromStdString(type);
        QMetaObject::invokeMethod(this, [this, t, data] { Q_EMIT event(t, data); }, Qt::QueuedConnection);
    });
    pool_.setMaxThreadCount(6);
}

Bridge::~Bridge() {
    stopMidi();
    keepAwake(false);
    pool_.waitForDone(3000);
    core_.reset();
}

QString Bridge::lyricCardPath() const {
    QString pics = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (pics.isEmpty()) pics = QDir::homePath();
    const QDir dir(pics + "/Firefin");
    if (!dir.mkpath(".")) return {};
    return dir.filePath("lyrics-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + ".png");
}

void Bridge::copyShare(const QString& png, const QString& text) const {
    auto* data = new QMimeData;
    data->setText(text);
    const QImage image(png);
    if (!image.isNull()) data->setImageData(image);
    QGuiApplication::clipboard()->setMimeData(data);
}

void Bridge::copyText(const QString& text) const {
    QGuiApplication::clipboard()->setText(text);
}

void Bridge::keepAwake(bool on) {
    if (on == awake_) return;
    awake_ = on;
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;
    const QString service = QStringLiteral("org.freedesktop.ScreenSaver"), path = QStringLiteral("/org/freedesktop/ScreenSaver");
    if (on) {
        QDBusMessage ask = QDBusMessage::createMethodCall(service, path, service, QStringLiteral("Inhibit"));
        ask << QStringLiteral("Firefin") << QStringLiteral("Now playing is open and music is playing");
        const QDBusMessage reply = bus.call(ask, QDBus::Block, 2000);
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty())
            awakeCookie_ = reply.arguments().first().toUInt();
    } else if (awakeCookie_) {
        QDBusMessage done = QDBusMessage::createMethodCall(service, path, service, QStringLiteral("UnInhibit"));
        done << awakeCookie_;
        bus.call(done, QDBus::NoBlock);
        awakeCookie_ = 0;
    }
}

// ---------------------------------------------------------------- DJ controllers

void Bridge::startMidi() {
#ifdef FIREFIN_HAS_ALSA
    {
        std::lock_guard<std::mutex> g(midiMutex_);
        if (midi_) return;
    }
    firefin::Core* core = core_.get();
    auto midi = std::make_shared<AlsaMidi>(
        [core](const std::vector<std::array<int, 3>>& messages) {
            firefin::Json list = firefin::Json::array();
            for (const auto& m : messages) list.push_back(firefin::Json::array({m[0], m[1], m[2]}));
            core->call("dj.deck.midi", firefin::Json{{"messages", list}});
        },
        [core](const std::vector<std::string>& names) { core->call("dj.deck.midi.devices", firefin::Json{{"names", names}}); });
    // Kept before it starts (not under the lock): the controllers found first get their lights straight away.
    {
        std::lock_guard<std::mutex> g(midiMutex_);
        midi_ = midi;
    }
    if (!midi->start()) {
        std::lock_guard<std::mutex> g(midiMutex_);
        if (midi_ == midi) midi_.reset();
    }
#endif
}

void Bridge::stopMidi() {
#ifdef FIREFIN_HAS_ALSA
    std::shared_ptr<AlsaMidi> midi;
    {
        std::lock_guard<std::mutex> g(midiMutex_);
        midi.swap(midi_);
    }
    if (midi) {
        midi->stop();
        core_->call("dj.deck.midi.devices", firefin::Json{{"names", firefin::Json::array()}});
    }
#endif
}

// ---------------------------------------------------------------- updates

QVariant Bridge::startUpdates() {
    // Only being tried out (CI's start check, a screenshot, FIREFIN_NO_UPDATES): nothing is asked of GitHub. The
    // look's dev mode (FIREFIN_DEV, a hidden window included) is a real run and does look.
    if (qEnvironmentVariableIsSet("FIREFIN_START_CHECK") || qEnvironmentVariableIsSet("FIREFIN_SCREENSHOT") ||
        qEnvironmentVariableIsSet("FIREFIN_NO_UPDATES"))
        return callNow("app.update.status");
    bool self = false;
    QString why = QStringLiteral("This copy of Firefin can't replace itself");
#ifdef Q_OS_LINUX
    std::filesystem::path file;
    std::string reason;
    self = firefin::appimage::canReplace(qEnvironmentVariable("APPIMAGE").toStdString(), file, reason);
    why = QString::fromStdString(reason);
    appImage_ = self ? QString::fromStdString(file.string()) : QString();
#endif
    return callNow("app.update.start", QVariantMap{{"selfUpdate", self}, {"why", why}});
}

void Bridge::stageUpdate(const QString& file, const QString& version) {
#ifdef Q_OS_LINUX
    if (appImage_.isEmpty()) {
        Q_EMIT updateStaged(false, version, QStringLiteral("Firefin isn't running from its AppImage"), false);
        return;
    }
    const std::string from = file.toStdString(), to = appImage_.toStdString();
    pool_.start([this, from, to, version] {
        std::string why;
        const bool ok = firefin::appimage::replace(from, to, why);
        // The download itself is no good when it isn't an AppImage; anything else is about the folder.
        const bool unusable = !ok && !firefin::appimage::looksLikeAppImage(from);
        const QString said = QString::fromStdString(why);
        QMetaObject::invokeMethod(this, [this, ok, version, said, unusable] { Q_EMIT updateStaged(ok, version, said, unusable); },
                                  Qt::QueuedConnection);
    });
#else
    Q_UNUSED(file)
    Q_EMIT updateStaged(false, version, QStringLiteral("This copy of Firefin can't replace itself"), false);
#endif
}

void Bridge::restartToUpdate() {
    if (appImage_.isEmpty()) return;
    // The new one starts with what the system gave this one, not what the old AppImage added for itself: its own
    // mount point is in several variables (the library and plugin paths), and goes away when this one quits.
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString mount = env.value(QStringLiteral("APPDIR"));
    if (!mount.isEmpty()) {
        const QStringList keys = env.keys();
        for (const QString& key : keys) {
            const QStringList parts = env.value(key).split(QLatin1Char(':'));
            QStringList kept;
            for (const QString& part : parts)
                if (!part.startsWith(mount)) kept.append(part);
            if (kept.size() == parts.size()) continue;
            if (kept.isEmpty()) env.remove(key);
            else env.insert(key, kept.join(QLatin1Char(':')));
        }
    }
    for (const char* key : {"APPDIR", "APPIMAGE", "ARGV0", "OWD"}) env.remove(QString::fromLatin1(key));
    // A small helper waits for this one to quit (ten seconds at most), so two never run at once on the same data.
    QProcess helper;
    helper.setProgram(QStringLiteral("/bin/sh"));
    QStringList args{QStringLiteral("-c"),
                     QStringLiteral("n=0; while kill -0 \"$1\" 2>/dev/null && [ $n -lt 50 ]; do sleep 0.2; n=$((n+1)); done; shift; exec \"$@\""),
                     QStringLiteral("firefin-restart"), QString::number(QCoreApplication::applicationPid()), appImage_};
    args += QCoreApplication::arguments().mid(1);
    helper.setArguments(args);
    helper.setProcessEnvironment(env);
    helper.setStandardInputFile(QProcess::nullDevice());
    helper.setStandardOutputFile(QProcess::nullDevice());
    helper.setStandardErrorFile(QProcess::nullDevice());
    if (!helper.startDetached()) return;
    QCoreApplication::quit();
}

QString Bridge::platform() const {
#ifdef Q_OS_MACOS
    return "macos";
#else
    return "linux";
#endif
}

void Bridge::call(const QString& method, const QVariant& params, const QJSValue& callback) {
    const int id = nextId_++;
    if (callback.isCallable()) callbacks_.insert(id, callback);
    const std::string m = method.toStdString();
    const firefin::Json p = toJson(params);
    pool_.start([this, id, m, p] {
        firefin::Json r;
        try {
            r = core_->call(m, p);
        } catch (const std::exception& e) {
            r = firefin::Json{{"ok", false}, {"error", {{"message", e.what()}}}};
        }
        const bool ok = r.value("ok", false);
        const QVariant value = toVariant(ok ? r.value("result", firefin::Json()) : r.value("error", firefin::Json::object()));
        QMetaObject::invokeMethod(this, [this, id, ok, value] {
            auto it = callbacks_.find(id);
            if (it == callbacks_.end()) return;
            QJSValue cb = it.value();
            callbacks_.erase(it);
            if (engine_) cb.call({QJSValue(ok), engine_->toScriptValue(value)});
        }, Qt::QueuedConnection);
    });
}

QVariant Bridge::callNow(const QString& method, const QVariant& params) {
    const firefin::Json r = core_->call(method.toStdString(), toJson(params));
    return toVariant(r.value("ok", false) ? r.value("result", firefin::Json()) : firefin::Json());
}

void Bridge::attachVideo(QWindow* window) {
    if (!window) return;
    core_->setVideoWindow(static_cast<int64_t>(window->winId()), window->width(), window->height());
}

void Bridge::detachVideo() { core_->setVideoWindow(0, 0, 0); }

QVariantList Bridge::scanFolders(const QStringList& folders) {
    static const QStringList kinds = {"*.mp3", "*.flac", "*.m4a", "*.aac", "*.ogg", "*.opus", "*.wav", "*.alac", "*.wma"};
    QVariantList out;
    int id = 0;
    for (const QString& folder : folders) {
        QDirIterator it(folder, kinds, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext() && out.size() < 20000) {
            const QFileInfo f(it.next());
            // "Artist - Title.mp3" when the name says so; the folders above as album and artist otherwise.
            QString title = f.completeBaseName(), artist = f.dir().dirName();
            QString album = f.dir().dirName();
            const QDir up = f.dir();
            if (title.contains(" - ")) {
                artist = title.section(" - ", 0, 0).trimmed();
                title = title.section(" - ", 1).trimmed();
            } else {
                QDir parent = up;
                if (parent.cdUp()) artist = parent.dirName();
            }
            title.remove(QRegularExpression("^\\d+[ .\\-_]+"));
            out.append(QVariantMap{{"id", QString::number(++id)}, {"title", title}, {"artist", artist}, {"album", album},
                                   {"durationMs", 0}, {"path", f.absoluteFilePath()}});
        }
    }
    return out;
}
