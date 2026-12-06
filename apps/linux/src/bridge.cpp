#include "bridge.hpp"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonObject>
#include <QRegularExpression>
#include <QJsonDocument>
#include <QQmlEngine>
#include <QStandardPaths>
#include <QSysInfo>
#include <QWindow>
#include <QDir>

#include "finstack/core.hpp"

namespace {

QVariant toVariant(const finstack::Json& j) {
    // Wrapped so a bare value (a string, a number) parses too.
    const QByteArray text = QByteArray::fromStdString(finstack::Json{{"v", j}}.dump());
    return QJsonDocument::fromJson(text).object().value("v").toVariant();
}

finstack::Json toJson(const QVariant& v) {
    if (!v.isValid() || v.isNull()) return finstack::Json::object();
    QVariant plain = v;
    if (plain.userType() == qMetaTypeId<QJSValue>()) plain = plain.value<QJSValue>().toVariant();
    const QJsonDocument doc = QJsonDocument::fromVariant(QVariantMap{{"v", plain}});
    try {
        return finstack::Json::parse(doc.toJson(QJsonDocument::Compact).toStdString()).value("v", finstack::Json::object());
    } catch (const std::exception&) {
        return finstack::Json::object();
    }
}

} // namespace

Bridge::Bridge(QObject* parent) : QObject(parent) {
    finstack::CoreConfig c;
    const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(data);
    c.dataDir = data.toStdString();
#ifdef Q_OS_MACOS
    c.platform = "macos";
#else
    c.platform = "linux";
#endif
    c.deviceName = QSysInfo::machineHostName().toStdString();
    c.clientName = "Finstack";
    c.clientVersion = FINSTACK_DESKTOP_VERSION;
    core_ = std::make_unique<finstack::Core>(c);
    core_->setEventSink([this](const std::string& type, const std::string& json) {
        QVariant data;
        try {
            data = toVariant(finstack::Json::parse(json));
        } catch (const std::exception&) {
        }
        const QString t = QString::fromStdString(type);
        QMetaObject::invokeMethod(this, [this, t, data] { Q_EMIT event(t, data); }, Qt::QueuedConnection);
    });
    pool_.setMaxThreadCount(6);
}

Bridge::~Bridge() {
    keepAwake(false);
    pool_.waitForDone(3000);
    core_.reset();
}

void Bridge::keepAwake(bool on) {
    if (on == awake_) return;
    awake_ = on;
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;
    const QString service = QStringLiteral("org.freedesktop.ScreenSaver"), path = QStringLiteral("/org/freedesktop/ScreenSaver");
    if (on) {
        QDBusMessage ask = QDBusMessage::createMethodCall(service, path, service, QStringLiteral("Inhibit"));
        ask << QStringLiteral("Finstack") << QStringLiteral("Now playing is open and music is playing");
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
    const finstack::Json p = toJson(params);
    pool_.start([this, id, m, p] {
        finstack::Json r;
        try {
            r = core_->call(m, p);
        } catch (const std::exception& e) {
            r = finstack::Json{{"ok", false}, {"error", {{"message", e.what()}}}};
        }
        const bool ok = r.value("ok", false);
        const QVariant value = toVariant(ok ? r.value("result", finstack::Json()) : r.value("error", finstack::Json::object()));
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
    const finstack::Json r = core_->call(method.toStdString(), toJson(params));
    return toVariant(r.value("ok", false) ? r.value("result", finstack::Json()) : finstack::Json());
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
