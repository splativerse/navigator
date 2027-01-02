#include "observer.h"
#include "coordinates.h"
#include "ray.h"
#include "session_storage.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QRegularExpression>

namespace {
QByteArray json(const QJsonObject& o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

using session_storage::digest;
using session_storage::sourceId;

// A stored catalogue path can only name a scene under the installed root.
// Resolve symlinks before deciding. Arbitrary files require --scene again.
QString catalogue(const QString& path) {
    const auto root = QFileInfo(Ray::scenes).canonicalFilePath();
    if (root.isEmpty() || path.isEmpty() || QDir::isAbsolutePath(path)) return {};
    const auto file = QFileInfo(QDir(root).filePath(path)).canonicalFilePath();
    if (!file.startsWith(root + '/') || !file.endsWith(".scene") || !QFileInfo(file).isFile()) return {};
    return file;
}

using session_storage::revision;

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
        if (const auto mode = FocusFrame::mode(record["clock"].toObject()["frame"].toString()))
            line.attach(body,*mode);
        publish("restored",record["camera"].toObject());
    };
}

// A compatible home, profile, neighbor and scene recipe must all match.
// The scene is regenerated in a new private directory on every launch.
void Observer::prepare(Line& initial, bool restore, const decltype(Line::scene)& build,
                       const std::function<bool(const QJsonArray&)>& previousProjection) {
    if (!enabled) return;
    reality = sourceId(initial.state.file,initial.state.seed,initial.systemParts);
    path = session_storage::directory(directory,profile,reality) + "/session.json";
    QFile file(path);
    if (!restore || !file.exists()) return;
    notice = "Saved observer is incompatible. Keeping the previous save and using the opening view.";
    if (!file.open(QIODevice::ReadOnly) || file.size()>65536 || !QFileInfo(file).isFile()) return;
    auto stored = QJsonDocument::fromJson(file.readAll()).object();
    const auto camera = stored["camera"].toObject();
    const auto check = stored.take("checksum").toString();
    if (stored["profile"]!=profile || stored["reality"]!=reality ||
        stored["revision"].toString().isEmpty() || !Ray::validCamera(camera) || digest(json(stored))!=check) return;
    SessionClock saved;
    const auto clock = stored["clock"].toObject();
    QString focus;
    const auto mode = FocusFrame::mode(clock["frame"].toString());
    if (stored["format"] == 1) {
        // Legacy saves contain only Ray's local track clock.
        if (clock.contains("frame") || clock.contains("focusId") ||
            clock["seconds"] != camera["timeSeconds"] || clock["paused"] != camera["paused"]) return;
    } else if (stored["format"] == 2) {
        if (!clock["seconds"].isDouble() || !SessionClock::valid(clock["seconds"].toDouble())) return;
        saved.epoch = clock["seconds"].toDouble();
        auto expected = saved.json();
        if (mode) {
            focus = clock["focusId"].toString();
            if (focus.isEmpty()) return;
            expected["frame"] = FocusFrame::label(*mode);
            expected["focusId"] = focus;
        }
        if (expected != clock) return;
    } else return;
    if (!saved.matches(camera)) return;
    const auto anchor = stored["anchor"].toObject();
    if (anchor["kind"]=="scene") {
        const auto file = catalogue(anchor["path"].toString());
        if (saved.epoch || file.isEmpty() || revision(file)!=stored["revision"]) return;
        scene = file;
    } else if (anchor["kind"]=="body") {
        const auto host = anchor["host"].toString();
        const auto id = anchor["body"].toString();
        const auto view = anchor["place"].toString();
        QString said;
        if (!host.isEmpty() && !initial.visitNeighbor({"near",host},said).isEmpty()) return;
        bool retry = false;
        if (initial.body(id) && (Coordinates::read(view) || initial.worlds[id].toVariant().toStringList().contains(view))) {
            const auto rows = initial.sceneData();
            prepared = build(rows,id,view,saved);
            // An adapter can gain a new projection for an existing terrain.
            // Rebuild the original recipe before checking its exact revision.
            const auto token = camera["address"].toString().section('@',0,0);
            const auto& datum = prepared.datum;
            if (datum.explicitRadius && !token.isEmpty() &&
                datum.terrain == token + "-r" + QString::number(datum.referenceRadiusM,'f',0) &&
                !camera["terrain"].toObject()["radiusExplicit"].toBool() && previousProjection(rows)) {
                retry = true;
                prepared = build(rows,id,view,saved);
            }
        }
        initial.clock = saved;
        if (prepared.file.isEmpty() || revision(prepared.file)!=stored["revision"] || !prepared.datum.matches(camera) ||
            (!focus.isEmpty() && (focus != id || !prepared.focus.valid(focus,saved) ||
              !prepared.focus.sameAttachment(anchor["focusFrame"].toObject(),*mode) ||
              !prepared.focus.matches(camera,camera["sceneSerial"].toInteger()))) ||
            ((saved.epoch || retry) && !initial.places(initial,initial.data()).isEmpty())) {
            if (retry) previousProjection({});
            initial.clock = {};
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
    ray.begin(scene,line.clock);
    const bool attached = record["clock"].toObject().contains("focusId");
    // Keep the full observation for attachment checks. The rebuilt scene
    // supplies the sky, which can exceed the launch token's size limit.
    auto camera = record["camera"].toObject();
    for (const auto key : {"distant","farLights","epochInterval","epochSegment"}) camera.remove(key);
    ray.start(json(camera), attached ? prepared.focus : FocusFrame{});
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
        line.passage.isEmpty() && Ray::validCamera(camera)) {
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
    if (line.playback.running() || line.preview || camera.contains("epochScope") ||
        path.isEmpty() || actual.isEmpty() || !line.clock.matches(camera)) return false;
    const auto& source = line.departure ? line.departure->scene : line.world;
    QJsonObject anchor;
    if (source.file == actual && ray.scene==actual) {
        if (!source.datum.matches(camera)) return false;
        const auto& origin = line.departure ? line.departure->origin : line.state;
        const auto& home = origin.home ? *origin.home : origin;
        if (!home.stated.isEmpty() || sourceId(home.file,home.seed,line.systemParts)!=reality || !source.refused.isEmpty()) return false;
        anchor = {{"kind","body"},{"host",origin.nearby},
                  {"body",line.departure ? line.departure->body : line.shown},
                  {"place",line.departure ? line.departure->place : line.place}};
        if (!line.attached.isEmpty()) {
            if (anchor["body"] != line.attached || !source.focus.valid(line.attached,line.clock) ||
                !source.focus.matches(camera,ray.sceneSerial)) return false;
            anchor["focusFrame"] = source.focus.data;
        }
    } else {
        const auto file = QDir(Ray::scenes).relativeFilePath(actual);
        if (line.clock.epoch || catalogue(file).isEmpty() || catalogue(file)!=QFileInfo(actual).canonicalFilePath()) return false;
        anchor = {{"kind","scene"},{"path",file}};
    }
    const auto key = revision(actual);
    if (key.isEmpty()) return false;
    const auto clock = line.clock.epoch ? line.savedClock()
        : QJsonObject{{"seconds",camera["timeSeconds"]},{"paused",camera["paused"]}};
    QJsonObject next{{"format",line.clock.epoch ? 2 : 1},{"profile",profile},{"reality",reality},{"revision",key},
                     {"anchor",anchor},{"clock",clock},{"camera",camera}};
    if (!line.systemParts.isEmpty()) next["systemParts"] = QJsonArray::fromStringList(line.systemParts);
    next["checksum"] = digest(json(next));
    const auto bytes = json(next) + '\n';
    QSaveFile out(path);
    if (bytes.size()>65536 || !QDir().mkpath(QFileInfo(path).absolutePath()) ||
        !out.open(QIODevice::WriteOnly) || !out.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner) ||
        out.write(bytes)!=bytes.size() || !out.commit()) return false;
    // Use the actual scene on disk. The latest background request may
    // already belong to another destination. A failed checkpoint never
    // replaces the previous pin. Only the launcher supplies a cache path.
    const auto root = qEnvironmentVariable("SPLATIVERSE_TERRAIN_ROOT");
    if (!root.isEmpty()) {
        const auto saved = root + "/.saved";
        const auto pin = saved + "/" + digest(QFileInfo(path).absoluteFilePath().toUtf8());
        QFile height(QFileInfo(actual).dir().filePath("planet.height"));
        if (anchor["kind"] == "body" && height.exists()) {
            if (!height.open(QIODevice::ReadOnly)) {
                warn("Cannot inspect saved terrain. Kept previous terrain pin.");
            } else {
                // A surveyed bed has its own geometric identity. Only the
                // underlying terrain names files in the prediction cache.
                constexpr int limit = 128 * 1024;
                const auto data = height.read(limit+1);
                const auto survey = data.size() <= limit && height.atEnd() && height.error()==QFileDevice::NoError
                    ? QJsonDocument::fromJson(data).object() : QJsonObject{};
                const auto terrain = survey.contains("banks") ? survey["banks"].toObject()["base"].toString()
                                                               : survey["terrain"].toString();
                // Store the entire digest suffix atomically. A mosaic includes
                // its sorted cell indices just before the survey digests.
                const bool joined = terrain.section('/',-3,-3) == "joined-v1";
                const auto marker = QStringLiteral("/mosaic-v1/");
                const auto mosaic = terrain.indexOf(marker);
                const auto suffix = terrain.mid(mosaic + marker.size());
                const auto id = mosaic >= 0 ? suffix.section('/',1) : terrain.section('/', joined ? -2 : -1);
                const auto count = mosaic >= 0 ? suffix.section('/',0,0).count(',')+1 : (joined ? 2 : 1);
                static const QRegularExpression valid("^[a-f0-9]{64}(/[a-f0-9]{64}){0,3}$");
                if (valid.match(id).hasMatch() && id.count('/')+1 == count) {
                    QSaveFile ref(pin);
                    if (!QDir().mkpath(saved) || !ref.open(QIODevice::WriteOnly) ||
                        ref.write(id.toLatin1()) != id.size() || !ref.commit())
                        warn("Cannot protect saved terrain from cache eviction.");
                } else if (joined || mosaic >= 0 || terrain.isEmpty()) {
                    warn("Cannot inspect saved terrain. Kept previous terrain pin.");
                } else QFile::remove(pin);
            }
        } else QFile::remove(pin);
    }
    record = next;
    publish("saved",camera);
    return true;
}
