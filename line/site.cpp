#include "line.h"
#include "coordinates.h"
#include <QFileInfo>
#include <QJsonDocument>

namespace {
QString reading(const QJsonObject& fact) {
    const auto v = fact.value("value");
    if (v.isUndefined() || v.isNull()) return fact["none"].toString("unavailable");
    if (v.isString()) return v.toString();
    if (!v.isDouble()) return "unavailable";
    return (QString::number(v.toDouble(), 'g', 6) + " " + fact["unit"].toString()).trimmed();
}
}

QString Line::inspectSite(const QStringList& words, const QJsonObject& clock, QString& said) {
    const auto* target = body(words.value(1));
    if (!target) return "Select a body in this system first.";
    if (target->data["ground"].toObject()["value"] != "yes")
        return target->id + " has no known ground for a site inspection.";
    const auto at = Coordinates::read(words.mid(2).join(' '));
    if (!at || at->orbit) return "Use site BODY LAT LON, for example site p12 31.5 N 14 W.";
    if (!sample || !clock["seconds"].isDouble()) return "Site sampling requires a point provider and session clock.";

    // The browser can be in a different system from Ray. Use the resolved
    // rows of this job, including edits, without the UI neighborhood metadata.
    const QJsonObject anchor{{"id","site.point"}, {"kind","scene"}, {"asset","survey/reference"},
                             {"parent",target->id}, {"latitude",at->latitude}, {"longitude",at->longitude}, {"height",0}};
    QByteArray input;
    const auto append = [&](const QJsonObject& row) { input += QJsonDocument(row).toJson(QJsonDocument::Compact) + '\n'; };
    for (const auto row : about) append(row.toObject());
    for (const auto& item : bodies) append(item.data);
    append(anchor);
    const double seconds = clock["seconds"].toDouble();
    // Compare multiple illuminators at the selected point. The adapter's
    // overview is evaluated at the body's centre and cannot supply that flux.
    QStringList requested{target->id};
    const auto lights = illumination[target->id].toArray();
    if (lights.size() > 1) {
        for (const auto& light : lights) {
            const auto id = light.toObject()["id"].toString();
            if (body(id) && !requested.contains(id)) requested << id;
        }
    }
    const auto reply = sample(QStringList{anchor["id"].toString(), "0", "0", "0", QString::number(seconds,'g',17), "0"} + requested,input);
    if (reply.code) return "Cannot inspect this site. " + QString::fromUtf8(reply.error).trimmed().left(400);

    auto result = QJsonDocument::fromJson(reply.out).object();
    auto targets = result["targets"].toArray();
    if (result["frame"] != anchor["id"] || result["parent"] != target->id ||
        result["seconds"] != seconds || result["radius"] != 0 || result["metres"].toArray() != QJsonArray{0,0,0} ||
        targets.size() != requested.size())
        return "The point provider did not confirm the requested site and time.";
    for (qsizetype i = 0; i < targets.size(); ++i)
        if (targets[i].toObject()["id"] != requested[i]) return "The point provider returned a different target.";
    const auto point = targets.takeAt(0).toObject();
    result["targets"] = QJsonArray{point};

    QJsonObject properties;
    for (auto key : {"ground","air","pressure","water","sea","sea-of","sea-phase","sea-density","sea-index","sea-tension"})
        if (target->data.contains(key)) properties[key] = target->data[key];
    const auto host = state.nearby.isEmpty() ? QString("home") : state.nearby;
    const auto system = QFileInfo(state.seed).fileName();
    QJsonObject site{{"system",system}, {"host",host}, {"body",target->id}, {"clock",clock},
                     {"frame",anchor}, {"sample",result}, {"properties",properties}};
    if (state.catalogue) site["catalogue"] = QString::number(*state.catalogue);
    if (!systemParts.isEmpty()) site["systemParts"] = QJsonArray::fromStringList(systemParts);
    if (!targets.isEmpty()) site["sources"] = targets;
    answer.details["site"] = site;
    answer.open = true;

    const auto coverage = point["bodies.sea-covered"].toObject();
    const auto sea = coverage["value"];
    // Display the signed local up component. Keep the provider's complete
    // east/up/south vector and all its metadata in the structured result.
    auto gravity = point["bodies.gravity"].toObject();
    if (const auto vector = gravity["value"].toArray(); vector.size() == 3)
        gravity["value"] = vector[1];
    // Fit the default three-line session pane. Keep site and body distinct.
    answer.summary = host + " / " + system + " / " + target->id + "   " + at->text() + "   "
                   + QString::number(seconds) + " s   Gravity along local up · " + reading(gravity);
    QString local;
    if (sea == 0) local = "No sea at this point.";
    else if (sea == 1) {
        local = "Sea here · reference phase " + reading(point["bodies.sea-phase"].toObject())
              + "   Density " + reading(point["bodies.sea-density"].toObject())
              + "   Index at 589 nm " + reading(point["bodies.sea-index"].toObject())
              + "   Tension " + reading(point["bodies.sea-tension"].toObject());
    } else {
        const auto terrain = point["ray.terrain.sea-covered"].toObject();
        const auto wet = terrain["value"];
        if (wet == 0 || wet == 1) {
            local = wet == 1 ? "Rendered terrain · sea here" : "Rendered terrain · dry here";
            const auto evidence = result["shoreline"].toObject();
            if (wet == 1 && evidence["depthM"].isDouble())
                local += QString(" · depth %1 m").arg(evidence["depthM"].toDouble(), 0, 'f', 2);
            if (evidence["cellM"].isDouble())
                local += QString(" · %1 m filter").arg(evidence["cellM"].toDouble());
            local += "   Physical coverage unresolved.";
        } else local = "Local sea coverage · " + reading(coverage);
    }
    QString whole = "Whole body · sea fraction " + reading(properties["sea"].toObject());
    if (sea != 1 && properties["sea-phase"].toObject()["value"].isString())
        whole += "   Reference phase " + reading(properties["sea-phase"].toObject());
    whole += "   Pressure " + reading(properties["pressure"].toObject());
    for (const auto& source : targets) {
        const auto row = source.toObject();
        whole += "\nIrradiance from " + row["id"].toString() + " · " + reading(row["bodies.irradiance"].toObject());
    }
    answer.details["text"] = local + '\n' + whole;
    said = answer.summary + '\n' + answer.details["text"].toString();
    return {};
}
