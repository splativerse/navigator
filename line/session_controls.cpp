#include "session_controls.h"
#include "coordinates.h"
#include <QFile>
#include <QJsonDocument>
#include <QKeySequence>

void SessionControls::load(const QString& folder) {
    QFile file(folder + "/config.json");
    if (!file.exists()) return;
    if (!file.open(QIODevice::ReadOnly)) return qWarning("Cannot read %s",qPrintable(file.fileName()));
    const auto doc = QJsonDocument::fromJson(file.readAll());
    const auto keys = doc.object().value("bindings");
    if (!doc.isObject() || (!keys.isUndefined() && !keys.isObject())) return qWarning("Invalid profile in %s",qPrintable(file.fileName()));
    const auto overrides = keys.toObject();
    for (auto it = overrides.begin(); it != overrides.end(); ++it) {
        if (!it.value().isString() && !it.value().isNull()) { qWarning("Expected a command or null for %s",qPrintable(it.key())); continue; }
        if (const auto why = bind(it.key(),it.value().toString()); !why.isEmpty()) qWarning("%s",qPrintable(why));
    }
}

QString SessionControls::bind(const QString& chord, const QString& line) {
    const auto key = QKeySequence::fromString(chord,QKeySequence::PortableText);
    const auto name = key.toString(QKeySequence::PortableText);
    if (key.count() != 1 || name.isEmpty() || key[0].key() == Qt::Key_unknown || key[0].key() == Qt::Key_Escape)
        return "Use one key combination. Esc stays available.";
    if (line.contains('\n') || line.contains('\r')) return "A binding takes one command line.";
    if (line.trimmed().startsWith(':') && line.trimmed() != ":compact" && line.trimmed() != ":expand")
        return "Unknown panel action. Use :compact or :expand.";
    if (line.trimmed().isEmpty()) bindings.remove(name);
    else bindings[name] = line.trimmed();
    return {};
}

QString SessionControls::listing() const {
    QStringList rows;
    for (auto it = bindings.begin(); it != bindings.end(); ++it) rows << it.key() + "  " + it.value().toString();
    return rows.isEmpty() ? "No session bindings." : rows.join('\n');
}

QJsonValue SessionControls::property(const QString& id, const QJsonObject& body, const QString& name) const {
    if (id == selection && !spot.isEmpty()) {
        if (const auto point = Coordinates::read(spot)) {
            if (name == "latitude") return point->latitude;
            if (name == "longitude") return point->longitude;
        }
    }
    return body.value(name);
}

QString SessionControls::expand(QStringList& w, const QJsonObject& body, const QStringList& places) const {
    if (w.isEmpty() || w[0] == "bind") return {};
    for (int i = 1; i < w.size(); ++i) {
        if (w[i] != "$selection" && !w[i].startsWith("$selection.")) continue;
        if (body.isEmpty()) return "Select a body in System, Spatial or Ray first.";
        if (w[i] == "$selection") {
            if (i == 2 && w[0] == "ray" && w[1] == "goto" && w.size() == 3) {
                if (!spot.isEmpty()) {
                    w = QStringList{"go",selection} + spot.split(' ');
                    return {};
                }
                if (places.isEmpty()) return "The selected body has no Ray view.";
                const auto view = places.contains("orbit") ? QString("orbit") : places.first();
                w = QStringList{"go",selection,view};
                return {};
            }
            w[i] = selection;
        } else {
            const auto name = w[i].mid(11);
            // Reading the property can show a vector or an explicit null.
            // Substituting an argument into another command remains scalar.
            if (i == 1 && w.size() == 2 && w[0] == "cat") {
                w = QStringList{"values",selection,name};
                return {};
            }
            auto v = property(selection,body,name);
            if (v.isObject()) v = v.toObject().value("value");
            if (!v.isString() && !v.isDouble() && !v.isBool()) return "No scalar property " + name + " on " + selection + ".";
            w[i] = v.toVariant().toString();
        }
    }
    return {};
}
