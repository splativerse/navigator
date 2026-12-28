#include "observer.h"
#include "coordinates.h"
#include "ray.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>

namespace {
QByteArray json(const QJsonObject& o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

QString digest(const QByteArray& data) {
    return QString::fromLatin1(QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex());
}

QString sourceId(const QByteArray& bytes, const QString& name) {
    return digest(bytes.isEmpty() ? "seed:" + name.toUtf8() : "system:" + bytes);
}

// A stored catalogue path can only name a scene under the installed root.
// Resolve symlinks before deciding. Arbitrary files require --scene again.
QString catalogue(const QString& path) {
    const auto root = QFileInfo(Ray::scenes).canonicalFilePath();
    if (root.isEmpty() || path.isEmpty() || QDir::isAbsolutePath(path)) return {};
    const auto file = QFileInfo(QDir(root).filePath(path)).canonicalFilePath();
    if (!file.startsWith(root + '/') || !file.endsWith(".scene") || !QFileInfo(file).isFile()) return {};
    return file;
}

QString revision(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) return {};
    return QString::fromLatin1(hash.result().toHex());
}

bool valid(const QJsonObject& camera) {
    if (camera["sample"]!="rendered" || camera["lastRecordedFrame"].toInteger()<=0 ||
        camera["navigation"]=="journey" || !camera["timeSeconds"].isDouble() || !camera["paused"].isBool() ||
        (camera["frame"]!="world" && camera["frame"]!="scene")) return false;
    for (auto key : {"position","target","forward","up"}) {
        const auto vector = camera[key].toArray();
        if (vector.size()!=3) return false;
        for (auto x : vector) if (!x.isDouble()) return false;
    }
    return true;
}
}

Observer::Observer(Line& session, Ray& viewer, QString folder, QString profileName, bool active)
    : line(session), ray(viewer), directory(std::move(folder)), profile(std::move(profileName)), enabled(active) {
    deadline.setSingleShot(true);
    deadline.callOnTimeout([this] {
        warn("No completed frame before exit. Kept the previous session.");
        QCoreApplication::quit();
    });
    if (!enabled) return;
    ray.checkpoint = [this](const QJsonObject& camera,bool final){ return sample(camera,final); };
    ray.restored = [this] {
        if (!awaiting) return;
        awaiting = false;
        publish("restored",record["camera"].toObject());
    };
}

// A compatible home, profile, neighbor and scene recipe must all match.
// The scene is regenerated in a new private directory on every launch.
void Observer::prepare(Line& initial, bool restore, const decltype(Line::scene)& build) {
    if (!enabled) return;
    reality = sourceId(initial.state.file,initial.state.seed);
    path = QDir(directory).filePath("sessions/" + digest(profile.toUtf8()+'\0'+reality.toUtf8()) + "/session.json");
    QFile file(path);
    if (!restore || !file.exists()) return;
    notice = "Saved observer is incompatible. Keeping the previous save and using the opening view.";
    if (!file.open(QIODevice::ReadOnly) || file.size()>65536 || !QFileInfo(file).isFile()) return;
    auto stored = QJsonDocument::fromJson(file.readAll()).object();
    const auto camera = stored["camera"].toObject();
    const auto check = stored.take("checksum").toString();
    if (stored["format"]!=1 || stored["profile"]!=profile || stored["reality"]!=reality ||
        stored["revision"].toString().isEmpty() || !valid(camera) || digest(json(stored))!=check ||
        stored["clock"].toObject()["seconds"]!=camera["timeSeconds"] ||
        stored["clock"].toObject()["paused"]!=camera["paused"]) return;
    const auto anchor = stored["anchor"].toObject();
    if (anchor["kind"]=="scene") {
        const auto file = catalogue(anchor["path"].toString());
        if (file.isEmpty() || revision(file)!=stored["revision"]) return;
        scene = file;
    } else if (anchor["kind"]=="body") {
        const auto host = anchor["host"].toString();
        const auto id = anchor["body"].toString();
        const auto view = anchor["place"].toString();
        QString said;
        if (!host.isEmpty() && !initial.visitNeighbor({"near",host},said).isEmpty()) return;
        if (initial.body(id) && (Coordinates::read(view) || initial.worlds[id].toVariant().toStringList().contains(view)))
            prepared = build(initial.data(),id,view);
        if (prepared.file.isEmpty() || revision(prepared.file)!=stored["revision"]) {
            if (!host.isEmpty()) initial.visitNeighbor({"near","home"},said);
            return;
        }
        scene = prepared.file;
        body = id;
        place = view;
    } else return;
    record = stored;
    notice.clear();
}

void Observer::publish(QString status, const QJsonObject& camera) {
    QJsonObject state{{"status",status},{"reality",reality},{"profile",profile},
                      {"clock",record["clock"]},{"revision",record["revision"]},{"anchor",record["anchor"]}};
    if (!camera.isEmpty()) state["camera"] = camera;
    line.checkpoint = state;
    line.tell({{"changed","checkpoint"},{"to",state}});
}

void Observer::warn(const QString& message) {
    line.tell({{"from","session"},{"said",message}});
}

bool Observer::open() {
    if (!enabled) return false;
    if (!notice.isEmpty()) {
        blocked = true;
        warn(notice);
    }
    if (scene.isEmpty()) return false;
    if (!body.isEmpty()) {
        line.world = prepared;
        line.shown = body;
        line.place = place;
    } else line.shown.clear();
    awaiting = true;
    publish("restoring");
    ray.begin(scene);
    ray.start(json(record["camera"].toObject()));
    return true;
}

void Observer::loading(const QJsonObject& change) {
    if (!enabled) return;
    if (change.contains("done") && (change["done"]!="shows" || awaiting)) {
        blocked = true;
        if (awaiting) {
            publish("restore failed");
            warn("Ray could not confirm the restored camera. Kept the previous session.");
        }
        awaiting = false;
    }
}

void Observer::ended() {
    if (stopping) QCoreApplication::quit();
    awaiting = false;
}

void Observer::quit() {
    const auto exit = [] { QTimer::singleShot(0,QCoreApplication::instance(),&QCoreApplication::quit); };
    if (stopping) return;
    if (!enabled || !line.startup.isEmpty() || !line.preparing.isEmpty() || blocked || awaiting || !ray.running() ||
        !ray.ready || !ray.loading().isEmpty() || ray.landing || !line.passage.isEmpty() ||
        !Ray::knows("view-sample")) return exit();
    stopping = true;
    deadline.start(2500);
    ray.tell({"view-sample"});
}

bool Observer::sample(QJsonObject camera, bool final) {
    if (!final && !stopping) return false;
    if (!blocked && !awaiting && line.preparing.isEmpty() && ray.ready && ray.loading().isEmpty() && !ray.landing &&
        line.passage.isEmpty() && valid(camera)) {
        if (!save(camera)) warn("Cannot checkpoint this view. Kept the previous session.");
    }
    if (stopping) {
        deadline.stop();
        QCoreApplication::quit();
    }
    return true;
}

bool Observer::save(QJsonObject camera) {
    const auto actual = camera.take("scene").toString();
    if (path.isEmpty() || actual.isEmpty()) return false;
    const auto& source = line.departure ? line.departure->scene : line.world;
    QJsonObject anchor;
    if (source.file == actual && ray.scene==actual) {
        const auto& origin = line.departure ? line.departure->origin : line.state;
        const auto& home = origin.home ? *origin.home : origin;
        if (!home.stated.isEmpty() || sourceId(home.file,home.seed)!=reality || !source.refused.isEmpty()) return false;
        anchor = {{"kind","body"},{"host",origin.nearby},
                  {"body",line.departure ? line.departure->body : line.shown},
                  {"place",line.departure ? line.departure->place : line.place}};
    } else {
        const auto file = QDir(Ray::scenes).relativeFilePath(actual);
        if (catalogue(file).isEmpty() || catalogue(file)!=QFileInfo(actual).canonicalFilePath()) return false;
        anchor = {{"kind","scene"},{"path",file}};
    }
    const auto key = revision(actual);
    if (key.isEmpty()) return false;
    const QJsonObject clock{{"seconds",camera["timeSeconds"]},{"paused",camera["paused"]}};
    QJsonObject next{{"format",1},{"profile",profile},{"reality",reality},{"revision",key},
                     {"anchor",anchor},{"clock",clock},{"camera",camera}};
    next["checksum"] = digest(json(next));
    const auto bytes = json(next) + '\n';
    QSaveFile out(path);
    if (bytes.size()>65536 || !QDir().mkpath(QFileInfo(path).absolutePath()) ||
        !out.open(QIODevice::WriteOnly) || !out.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner) ||
        out.write(bytes)!=bytes.size() || !out.commit()) return false;
    record = next;
    publish("saved",camera);
    return true;
}
