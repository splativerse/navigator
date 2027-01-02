#pragma once
#include "surface_datum.h"
#include <QFile>
#include <QJsonDocument>

// Only the producer knows the membership of a complete revision. The line
// matches its receipt to the visit, then requires all advertised bindings
// from the normal scene provider. It never opens a survey or a cache index.
namespace terrain_offer {
inline QJsonObject read(const QString& name) {
    const auto root = qEnvironmentVariable("SPLATIVERSE_TERRAIN_SESSION");
    if (root.isEmpty()) return {};
    QFile file(root + "/" + name);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 65536) return {};
    return QJsonDocument::fromJson(file.read(65536)).object();
}

inline QString visit() { return read("request.json")["requestId"].toString(); }

inline QJsonObject ready(const QString& visitId) {
    const auto status = read("status.json");
    if (visitId.isEmpty() || status["state"] != "ready" || status["requestId"] != visitId ||
        visit() != visitId) return {};
    return status["bindings"].toObject();
}

inline bool complete(const QJsonObject& expected, const QJsonObject& actual) {
    if (expected.isEmpty()) return false;
    for (auto it = expected.begin(); it != expected.end(); ++it)
        if (actual[it.key()] != it.value()) return false;
    return true;
}

// Limit the pilot to a high flight hold. A later rendered receipt has
// to confirm it again after scene preparation, including its serial.
inline bool high(const SurfaceDatum& source, const QJsonObject& pose) {
    return !source.terrain.isEmpty() && pose["sceneSerial"].toInteger() > 0 &&
           pose["navigation"] == "flight" && pose["heightM"].toDouble() >= 100000 &&
           !pose.contains("epochScope") && source.matches(pose);
}

inline bool held(const QJsonObject& before, const QJsonObject& after) {
    for (auto key : {"scene","sceneSerial","navigation","position","forward","up","focalLengthMm"})
        if (before[key] != after[key]) return false;
    return true;
}
}
