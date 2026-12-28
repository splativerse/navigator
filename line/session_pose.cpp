#include "session_pose.h"
#include "line.h"
#include <QDir>
#include <QFileInfo>

namespace {
bool matchesScene(const Ray& ray, const QString& scene) {
    if (scene.isEmpty() || !ray.loading().isEmpty()) return false;
    if (ray.shows(scene)) return true;
    // A named standalone scene can be opened by its catalogue name.
    // Ray reports the resolved path. Never match generated scenes by basename.
    if (Ray::scenes.isEmpty() || !scene.endsWith(".scene")) return false;
    const auto path = QDir(Ray::scenes).relativeFilePath(scene);
    if (path.startsWith("../") || QDir::isAbsolutePath(path)) return false;
    const auto file = QFileInfo(path).fileName();
    return ray.shows(path) || ray.shows(path.chopped(6)) || ray.shows(file) || ray.shows(file.chopped(6));
}
}

void SessionPose::publish(const QJsonObject& next) {
    if (state == next) return;
    state = next;
    line.tell({{"changed","session"},{"to",state}});
}

SessionPose::SessionPose(Line& host) : line(host), state{{"clock", host.clockState()}} {
    line.clockChanged = [this](const QJsonObject& frame) {
        // Publish one coherent snapshot per tick. Clearing first would
        // blink the observer marker until the next periodic camera sample.
        if (frame.isEmpty() || !accept(frame,true)) clear();
    };
}

void SessionPose::clear() { publish({{"clock",line.clockState()}}); }

bool SessionPose::receive(const QJsonObject& sample) { return accept(sample,false); }

bool SessionPose::accept(const QJsonObject& sample, bool confirmed) {
    // A live or delayed packet cannot advance or replace the rendered focus receipt.
    if (!confirmed && line.followingPreview()) return false;
    const auto scene = sample["scene"].toString();
    if (!line.clock.matches(sample) || sample["sample"] != (confirmed ? "rendered" : "live") || (sample["frame"] != "world" && sample["frame"] != "scene") ||
        sample["focalLengthMm"].toDouble() <= 0 || !line.ray || !matchesScene(*line.ray,scene)) return false;
    for (const auto* key : {"position","forward","up"}) {
        const auto vector = sample[key].toArray();
        if (vector.size() != 3) return false;
        for (auto component : vector) if (!component.isDouble()) return false;
    }
    const auto& source = line.departure ? line.departure->scene : line.world;
    if (scene == source.file && !source.datum.matches(sample)) return false;
    const auto serial = sample["sceneSerial"].toInteger();
    if (serial > 0) {
        if (line.ray->sceneSerial && line.ray->sceneSerial != serial) return false;
        line.ray->sceneSerial = serial;
    }
    QJsonObject pose;
    for (const auto* key : {"sample","frame","scene","epochSeconds","position","forward","up","focalLengthMm","navigation",
                            "cartesian","body","bodyCenter","bodyRadius","metresPerUnit","sceneSerial","epochScope","sceneEpochSeconds",
                            "terrain","address","latitudeDeg","longitudeDeg","heightM","headingDeg","pitchDeg","rollDeg"})
        if (sample.contains(key)) pose[key] = sample[key];

    // Browsing another host must never reparent Ray's current camera.
    // Bind once per scene, using the departure if the browser moved first.
    auto next = state;
    next["clock"] = line.clockState();
    if (!state.contains("pose")) {
        const auto& body = line.departure ? line.departure->body : line.shown;
        if (scene == source.file && !body.isEmpty()) {
            const auto& origin = line.departure ? line.departure->origin : line.state;
            next["system"] = QFileInfo(origin.seed).fileName();
            next["host"] = origin.nearby.isEmpty() ? "home" : origin.nearby;
            next["body"] = body;
        }
    }
    next["pose"] = pose;
    publish(next);
    return true;
}
