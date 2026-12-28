// A private opening preference. The observer checkpoint remains independent.
#include "line.h"
#include "session_storage.h"
#include <QRegularExpression>
#include <QSaveFile>
#include <QThread>

namespace {
const QRegularExpression token("^[A-Za-z][A-Za-z0-9_.-]{0,63}\\z");
}

void Line::readPin() {
    QString ignored;
    bool published = false;
    configurePin({"pin"}, ignored, published);
}

QStringList Line::pinTargets() const {
    if (state.home || !state.file.isEmpty() || !state.stated.isEmpty()) return {};
    bool ok;
    const auto seed = state.seed.toULongLong(&ok);
    if (!ok || QString::number(seed) != state.seed) return {};
    QStringList ids;
    for (const auto& b : bodies)
        if ((b.kind == "planet" || b.kind == "moon") && token.match(b.id).hasMatch()
            && worlds[b.id].toArray().contains("orbit")) ids << b.id;
    return ids;
}

QString Line::configurePin(const QStringList& words, QString& said, bool& published) {
    if (settingsFolder.isEmpty()) return "Startup settings unavailable.";
    const auto path = QDir(settingsFolder).filePath("startup.json");
    QFile file(path);
    const QFileInfo info(file);
    if (info.isSymLink() || (info.exists() && (!info.isFile() || info.size() > 8192)))
        return "The startup file cannot be used as a pin. It was left unchanged.";
    QJsonObject current;
    if (info.exists()) {
        if (!file.open(QIODevice::ReadOnly)) return "Cannot read the startup pin.";
        current = QJsonDocument::fromJson(file.read(8193)).object();
        file.close();
        if (current["version"] != 1 || current["view"] != "orbit" || current.size() != 7 ||
            !token.match(current["body"].toString()).hasMatch() || !QRegularExpression("^(0|[1-9][0-9]{0,19})\\z").match(current["seed"].toString()).hasMatch() ||
            !current["profile"].isString() || !current["parts"].isArray() || !current["generatorSha256"].isString())
            return "Unrecognized startup file. It was left unchanged.";
    }
    if (words.size() == 1) {
        said = current.isEmpty() ? "No startup pin." :
            "Startup orbit · system " + current["seed"].toString() + " / " + current["body"].toString();
        pinnedOrbit = current.isEmpty() ? QString() : current["seed"].toString() + " / " + current["body"].toString();
        return {};
    }
    if (words.size() == 2 && words[1] == "clear") {
        if (QThread::currentThread()->isInterruptionRequested()) return "Command cancelled.";
        if (info.exists() && !file.remove()) return "Cannot clear the startup pin.";
        published = info.exists();
        pinnedOrbit.clear();
        said = published ? "Startup pin cleared. Saved observers are unchanged." : "No startup pin.";
        return {};
    }
    if (words.size() != 3 || words[1] != "orbit") return "Use pin, pin orbit BODY or pin clear.";
    if (!pinTargets().contains(words[2]))
        return "Choose a planet or moon in an unedited generated system. Kept systems and nearby hosts require their own source data.";
    const auto digest = session_storage::revision(generatorPath);
    if (digest.isEmpty()) return "Cannot verify the system generator.";
    for (const auto& part : systemParts) if (!token.match(part).hasMatch()) return "Unsupported generator part name.";
    const QJsonObject record{{"version",1},{"profile",graph["profile"].toString("local")},{"seed",state.seed},
        {"body",words[2]},{"view","orbit"},{"parts",QJsonArray::fromStringList(systemParts)},{"generatorSha256",digest}};
    const auto bytes = QJsonDocument(record).toJson();
    QSaveFile next(path);
    if (bytes.size() > 8192 || !QDir().mkpath(settingsFolder) || !next.open(QIODevice::WriteOnly) ||
        !next.setPermissions(QFile::ReadOwner | QFile::WriteOwner) || next.write(bytes) != bytes.size())
        return "Cannot write the startup pin.";
    if (QThread::currentThread()->isInterruptionRequested()) return "Command cancelled.";
    if (!next.commit()) return "Cannot publish the startup pin.";
    published = true;
    pinnedOrbit = state.seed + " / " + words[2];
    said = "Pinned system " + state.seed + " / " + words[2] + " for startup. A saved observer in this system takes precedence.";
    return {};
}
