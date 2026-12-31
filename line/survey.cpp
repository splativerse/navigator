#include "survey.h"
#include "value_text.h"
#include "line.h"
#include "session_programs.h"
#include "session_pose.h"
#include <QDir>
#include <QSaveFile>
#include <QUuid>
#include <algorithm>

namespace {
constexpr const char* points[] = {"center","north","east","south","west"};

bool valid(const QJsonObject& camera, const QJsonObject& terrain) {
    for (auto key : {"latitudeDeg","longitudeDeg","heightM"})
        if (!camera[key].isDouble()) return false;
    for (auto key : {"cellM","radiusM","referenceRadiusM","gravityMps2"})
        if (terrain[key].toDouble()<=0) return false;
    for (auto key : points) {
        const auto point = terrain[key].toObject();
        if (!point["groundM"].isDouble() || point["depthM"].toDouble(-1)<0) return false;
    }
    return true;
}

QString metres(double value) { return QString::number(value,'f',2)+" m"; }

QString tableRow(const QStringList& cells) {
    QString row = "<tr>";
    for (const auto& cell : cells) row += "<td>"+cell.toHtmlEscaped()+"</td>";
    return row+"</tr>";
}

// Ray resolves identity and rank. Keep the observer's page counts separate
// from records that may belong to an adjacent page.
struct RegionalObservation {
    QString summary;
    QString entities;
    QString rows;
};

QString placementName(const QJsonObject& record) {
    const auto properties = record["properties"].toObject();
    QStringList parts;
    for (auto key : {"form","morphology","stratum","material","phase","layer"})
        if (const auto text = properties[key].toString(); !text.isEmpty()) parts << text;
    if (properties["heightM"].isDouble()) parts << valueText(properties["heightM"],4) + " m tall";
    if (properties["majorM"].isDouble()) parts << valueText(properties["majorM"],4) + " m long";
    parts << record["id"].toString();
    return parts.join(" · ");
}

QString placementRows(const QJsonObject& record) {
    const auto id = record["id"].toString();
    const auto properties = record["properties"].toObject();
    QString rows;
    const auto field = [&](const QString& name, const QJsonValue& value, const QString& unit = {}) {
        if (value.isDouble() || (unit.isEmpty() && !value.toString().isEmpty()))
            rows += tableRow({name,valueText(value,7) + unit});
    };
    if (const auto owner = record["home"].toArray(); owner.size()==3)
        rows += tableRow({"Entity region (face, X, Z)",valueText(owner)});
    field("Chart distance",record["distanceNominalM"]," m");
    field("Entity",id);
    field("Parent",record["parentId"]);
    field("Lineage",properties["lineageId"]);
    field("Form",properties["form"]);
    field("Morphology",properties["morphology"]);
    field("Stratum",properties["stratum"]);
    field("Height",properties["heightM"]," m");
    field("Material",properties["material"]);
    field("Phase",properties["phase"]);
    field("Layer",properties["layer"]);
    field("Major axis",properties["majorM"]," m");
    field("Minor axis",properties["minorM"]," m");
    field("Thickness",properties["thicknessM"]," m");
    field("Burial",properties["burialM"]," m");
    const auto at = record["nominalXZ"].toArray();
    if (at.size()==2 && at[0].isDouble() && at[1].isDouble())
        rows += tableRow({"Nominal X, Z",valueText(at[0],7)+", "+valueText(at[1],7)});
    field("Ground",record["groundM"]," m");
    field("Turn",record["turnDeg"],"°");
    field("Provider revision",record["revision"]);
    return "<section><table><tr><th>Property<th>Value</tr>" + rows + "</table></section>";
}

bool searchedAll(const QJsonObject& nearby) {
    const int required = nearby["required"].toInt();
    return required>0 && nearby["searched"].toInt()==required &&
           (!nearby["cubeVertex"].toBool() || required==3);
}

bool completeSearch(const QJsonObject& nearby) {
    return nearby["complete"].toBool() && searchedAll(nearby) &&
           nearby["radiusNominalM"].toDouble()>0 && !nearby["groupsOmitted"].toInt();
}

RegionalObservation observeRegion(const QJsonObject& stream) {
    if (stream.isEmpty()) return {};
    RegionalObservation result;
    const auto nearby = stream["nearby"].toObject();
    const bool bounded = stream.contains("nearby");
    const auto nearest = (bounded ? nearby : stream)["nearest"].toObject();
    const auto id = nearest["id"].toString();
    if (bounded) {
        const auto radius = nearby["radiusNominalM"].toDouble();
        const auto searched = nearby["searched"].toInt();
        const auto required = nearby["required"].toInt();
        const auto omitted = nearby["groupsOmitted"].toInt();
        const bool vertex = nearby["cubeVertex"].toBool();
        const bool covered = searchedAll(nearby);
        const bool complete = completeSearch(nearby);
        const auto scope = radius>0 ? " within " + metres(radius) + " on the chart" : QString();
        if (!id.isEmpty()) {
            result.summary = complete ? "Nearest" : "Closest found";
            if (nearest["distanceNominalM"].isDouble())
                result.summary += " · " + metres(nearest["distanceNominalM"].toDouble()) + " on the chart";
            result.summary += " · " + placementName(nearest);
        } else {
            result.summary = complete ? "No accepted placements" + scope + "." : "No placements confirmed.";
        }
        if (!complete) result.summary += " · Incomplete search";
        auto coverage = QString("Ray searched %1 of %2 level-zero regions%3.").arg(searched).arg(required).arg(scope);
        if (vertex) coverage += " The search includes a cube corner.";
        if (omitted>0) coverage += QString(" %1 additional groups omitted.").arg(omitted);
        if (!covered || (vertex && !complete && !omitted)) coverage += " The closest placement may be missing.";
        result.entities = "<p>" + coverage + " Distance is measured from the camera footprint in nominal chart "
                          "coordinates. It excludes height. Accepted placements may be hidden from view.</p>";
        if (!id.isEmpty()) result.entities += placementRows(nearest);
        QString others;
        for (const auto& item : nearby["groups"].toArray()) {
            const auto record = item.toObject();
            const auto key = record["id"].toString();
            if (key.isEmpty() || key==id) continue;
            const auto distance = record["distanceNominalM"];
            const auto prefix = distance.isDouble() ? metres(distance.toDouble()) + " · " : QString();
            others += "<details><summary>" + prefix + placementName(record).toHtmlEscaped() +
                      "</summary>" + placementRows(record) + "</details>";
        }
        if (!others.isEmpty())
            result.entities += "<h2>Other nearby groups</h2><p>Expand a row to inspect the closest "
                               "placement found for that group.</p>" + others;
    } else {
        if (!id.isEmpty()) result.summary = "Nearest in current region · " + placementName(nearest);
        else if (stream["accepted"] == 0) result.summary = "No supported entities in the current region.";
        else if (stream["accepted"].isDouble()) result.summary = "Nearest entity details unavailable for this region.";
        else result.summary = "Current region unavailable. Survey again once the ground loads.";
        result.entities = "<p>Ray searched only the current level-zero region in nominal X and Z. "
                          "Neighbouring regions are excluded.</p>";
        if (!id.isEmpty()) result.entities += placementRows(nearest);
    }
    // The summary is shared with terminals. Preserve raw values only in the JSON event.
    for (auto& ch : result.summary) if (!ch.isPrint()) ch = QChar::ReplacementCharacter;
    const auto field = [&](const QString& name, const QJsonValue& value) {
        if (value.isDouble() || !value.toString().isEmpty()) result.rows += tableRow({name,valueText(value,7)});
    };
    field("Support",stream["support"]);
    const auto home = stream["home"].toArray();
    if (home.size()==3) result.rows += tableRow({"Region (face, X, Z)",valueText(home)});
    field("Accepted in region",stream["accepted"]);
    field("Supplied in region",stream["supplied"]);
    if (stream["omitted"].toDouble() > 0) field("Omitted at delivery limit",stream["omitted"]);
    field("Region digest",stream["digest"]);
    if (stream["failures"].toDouble()>0) field("Stream failures so far",stream["failures"]);
    return result;
}

QByteArray page(const QJsonObject& report, const RegionalObservation& region) {
    const auto camera = report["camera"].toObject(), terrain = report["terrain"].toObject();
    auto html = QStringLiteral(R"(<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Splativerse field report</title>
<style>
body{margin:auto;max-width:54rem;padding:1em 4%;background:#101f2c;color:#e9eee9;font:16px/1.5 sans-serif}
h1,h2{font-weight:500;color:#ffd58d;margin-bottom:.3em}h2{font-size:1.25em;margin-top:1.7em}
table{border-collapse:collapse;width:100%;font-variant-numeric:tabular-nums}
th,td{text-align:left;padding:.35em .45em;border-bottom:1px solid #395368;overflow-wrap:anywhere}
th{color:#a6d9df;white-space:nowrap}td:first-child{white-space:nowrap}p{color:#cad9df;overflow-wrap:anywhere}section{overflow-x:auto}
.planet td:nth-child(3){white-space:nowrap}
summary{color:#a6d9df;cursor:pointer;overflow-wrap:anywhere;padding:.45em 0}details{border-bottom:1px solid #395368}
</style></head><body><h1>Field report · )");
    html += report["body"].toString().toHtmlEscaped()+"</h1>";
    html += QString("<p>System %1 · %2<br>%3° latitude · %4° longitude · %5 camera height</p>")
        .arg(report["system"].toString().toHtmlEscaped(),
             report["host"].toString().isEmpty() ? "home" : report["host"].toString().toHtmlEscaped(),
             QString::number(camera["latitudeDeg"].toDouble(),'f',7),
             QString::number(camera["longitudeDeg"].toDouble(),'f',7),metres(camera["heightM"].toDouble()));
    const auto clock = report["clock"].toObject();
    if (clock["seconds"].isDouble())
        html += QString("<p>Session epoch %1 s%2 · %3</p>").arg(QString::number(clock["seconds"].toDouble(),'g',15),
            clock["paused"].toBool() ? " · paused" : "",
            clock["explicit"].toBool() ? "physical lighting" : "authored lighting");
    html += QString("<h2>Local terrain · %1 radius</h2><p>%2 sampled relief · %3 above the filtered surface</p>")
        .arg(metres(terrain["radiusM"].toDouble()),metres(report["reliefM"].toDouble()),metres(report["clearanceM"].toDouble()));
    const auto support = terrain["walkSupport"].toObject();
    if (support["clearanceM"].isDouble())
        html += QString("<p>Walker · %1 from eye to %2 · %3</p>")
            .arg(metres(support["clearanceM"].toDouble()), support["source"].toString().toHtmlEscaped(),
                 support["grounded"].toBool() ? "grounded" : "in the air");
    const auto modes = terrain["center"].toObject()["waves"].toObject();
    if (modes["status"] == "available") {
        html += "<section><table><tr><th>Resolved waves at centre<th>Value</tr>";
        html += tableRow({"Height above mean",metres(modes["heightM"].toDouble())});
        html += tableRow({"East slope",valueText(modes["slopeEast"])});
        html += tableRow({"North slope",valueText(modes["slopeNorth"])});
        html += tableRow({"Clock",modes["clock"].toString() + " · " + valueText(modes["seconds"]) + " s"});
        html += "</table></section><p>" + modes["validity"].toString().toHtmlEscaped() + "</p>";
    }
    html += "<section><table><tr><th>Site<th>Ground<th>Rise from center<th>Model depth</tr>";
    const auto center = terrain["center"].toObject()["groundM"].toDouble();
    for (auto key : points) {
        const auto point = terrain[key].toObject();
        const auto height = point["groundM"].toDouble();
        html += tableRow({key,metres(height),metres(height-center),metres(point["depthM"].toDouble())});
    }
    html += QString("</table></section><p>Ray sampled five points at %1 detail on a sphere of radius %2. "
        "Heights use that sphere as zero. Clearance uses the static surface, excluding vegetation and waves. "
        "Relief is the highest minus lowest sampled ground. Simulated gravity is %3 m/s².</p>")
        .arg(metres(terrain["cellM"].toDouble()),metres(terrain["referenceRadiusM"].toDouble()),
             QString::number(terrain["gravityMps2"].toDouble()));
    if (const auto map = terrain["heightMap"].toObject(); !map.isEmpty()) {
        html += QString("<p>Source elevation %1 above the reference sphere. Ray scales broad relief by %2 "
                        "and adds local detail. The table shows the resulting ground.</p>"
                        "<p>Terrain revision <code>%3</code></p>")
            .arg(metres(map["heightM"].toDouble()), QString::number(map["renderScale"].toDouble(), 'g', 6),
                 map["id"].toString().toHtmlEscaped());
    }
    if (!region.summary.isEmpty()) {
        html += "<h2>Surface entities</h2><p>" + region.summary.toHtmlEscaped() + "</p>" + region.entities;
        if (!region.rows.isEmpty())
            html += "<h2>Camera region</h2><section><table><tr><th>Property<th>Value</tr>" + region.rows + "</table></section>";
    }
    if (terrain["seaFraction"].toDouble() > 0 && terrain["frozenSea"].isBool()) {
        const bool ice = terrain["frozenSea"].toBool();
        html += QString("<h2>Rendered sea</h2><p>%1% coverage · %2</p>")
            .arg(QString::number(100 * terrain["seaFraction"].toDouble()), ice ? "frozen" : "liquid");
        if (terrain["assumedDepthM"].isDouble())
            html += "<p>Ray assumes a seabed depth of " + metres(terrain["assumedDepthM"].toDouble()) +
                    ". This value gives no information about ice thickness.</p>";
        const auto facets = terrain["solidFacets"].toObject();
        if (ice && facets["refractiveIndex"].isDouble() && facets["rmsSlope"].isDouble()) {
            html += "<section><table><tr><th>Applied setting<th>Value</tr>";
            html += tableRow({"Refractive index",valueText(facets["refractiveIndex"])});
            html += tableRow({"RMS slope per axis",valueText(facets["rmsSlope"])});
            html += "</table><p>The surface is stationary. Roughness affects reflections only.</p></section>";
        }
        if (!ice) {
            html += "<section><table><tr><th>Applied setting<th>Value</tr>";
            const auto applied = [&](const char* key, const char* label, const char* unit) {
                if (terrain[key].isDouble())
                    html += tableRow({label,QString::number(terrain[key].toDouble(),'g',7) + unit});
            };
            applied("densityKgM3", "Density", " kg/m³");
            applied("tensionNPerM", "Surface tension", " N/m");
            applied("refractiveIndex", "Refractive index", "");
            applied("windSpeedMps", "Wind speed", " m/s");
            applied("fetchM", "Wave fetch", " m");
            applied("heightRmsM", "RMS wave height", " m");
            applied("waveTimeSeconds", "Wave time", " s");
            html += "</table></section>";
            const auto wind = terrain["seaWind"].toObject();
            if (wind["status"] == "applied") {
                html += QString("<p>Wind anchored at %1°, %2° toward %3°. "
                                "One local wave spectrum applies across this scene.</p>")
                    .arg(QString::number(wind["anchorLatitudeDeg"].toDouble(), 'f', 7),
                         QString::number(wind["anchorLongitudeDeg"].toDouble(), 'f', 7),
                         QString::number(wind["towardDeg"].toDouble()));
                if (wind["edge"].toBool()) html += "<p>Fetch is a lower bound at the sample boundary.</p>";
            } else if (terrain["fetchSource"] == "open-sea-default") {
                if (!wind.isEmpty())
                    html += "<p>Wind sample unavailable (" + wind["status"].toString().toHtmlEscaped() + ").</p>";
                html += "<p>Ray assumes open water for the wave fetch.</p>";
            }
        }
    }
    const auto dynamics = terrain["dynamics"].toObject();
    const auto bodies = dynamics["bodies"].toArray();
    if (!bodies.isEmpty()) {
        html += "<h2>Local objects</h2><p>Immersion uses mean sea level at the latest physics step.</p>"
                "<section><table><tr><th>Object<th>Mass<th>Hull volume<th>Submerged</tr>";
        for (auto entry : bodies) {
            const auto object = entry.toObject();
            const auto fraction = object["submergedFraction"];
            html += tableRow({object["kind"].toString() + " " + object["id"].toString(),
                              QString::number(object["massKg"].toDouble()) + " kg",
                              QString::number(object["volumeM3"].toDouble(), 'g', 5) + " m³",
                              fraction.isDouble() ? QString::number(fraction.toDouble() * 100, 'f', 1) + "%" : "—"});
        }
        html += "</table></section>";
    }
    const auto heat = terrain["center"].toObject()["thermal"].toObject();
    if (heat["temperatureK"].isDouble() && heat["fluxWm2"].isDouble()) {
        html += QString("<h2>Surface emission</h2><p>At the camera footprint · %1 K · %2 W/m². "
                        "Ideal blackbody model. The surface also reflects starlight.</p>")
            .arg(QString::number(heat["temperatureK"].toDouble(), 'g', 6),
                 QString::number(heat["fluxWm2"].toDouble(), 'g', 6));
    }
    html += "<h2>Body properties</h2><p>These graph estimates apply to the whole body. "
            "The rendered terrain can differ in scale and composition.</p>"
            "<section><table class='planet'><tr><th>Property<th>Value<th>Origin<th>Provider note</tr>";
    const auto properties = report["properties"].toObject();
    for (auto it=properties.begin(); it!=properties.end(); ++it) {
        const auto p = it.value().toObject();
        const auto v = p.value("value");
        auto value = valueText(v, 15);
        if (!v.isNull() && !v.isUndefined()) value = (value+" "+p["unit"].toString()).trimmed();
        const auto note = p["none"].toString(p["note"].toString());
        html += tableRow({it.key(),value.isEmpty() ? "—" : value,p["origin"].toString(),note});
    }
    html += "</table></section>";
    for (const auto note : report["notes"].toArray())
        html += "<p>"+note.toString().toHtmlEscaped()+"</p>";
    return (html+"</body></html>").toUtf8();
}

QString save(const QJsonObject& report, const RegionalObservation& region) {
    QDir root(qEnvironmentVariable("SPLATIVERSE_OUTPUT","output"));
    if (QFileInfo(root.filePath("reports")).isSymLink() || !root.mkpath("reports")) return {};
    const auto name = root.absoluteFilePath("reports/survey-"+QUuid::createUuid().toString(QUuid::Id128)+".html");
    QSaveFile file(name);
    const auto html = page(report,region);
    if (!file.open(QIODevice::WriteOnly) || file.write(html)!=html.size() || !file.commit()) return {};
    return name;
}

// These are three distinct footprints. The worker's detail window is clipped
// to one page. The neighbourhood can include records on adjacent pages.
QJsonObject groundWalk(const QJsonObject& report, const QJsonObject& stream, const QString& form) {
    const auto camera = report["camera"].toObject();
    const auto detail = stream["detail"].toObject();
    const auto forms = detail["forms"].toObject();
    const auto nearby = stream["nearby"].toObject();
    QJsonObject walk{{"body",report["body"]},{"system",report["system"]},{"hostId",report["hostId"]},
                     {"clock",report["clock"]},{"latitudeDeg",camera["latitudeDeg"]},
                     {"longitudeDeg",camera["longitudeDeg"]},{"filter",form}};
    for (auto k : {"home","generation","digest","support","accepted","supplied","omitted","limited",
                   "groups","detailBounds","detail","nearby","nearest","pending","failures","renderResident"})
        if (stream.contains(k)) walk[k] = stream[k];
    QStringList text;
    text << QString("%1 · %2 · %3, %4 · page %5")
        .arg(report["system"].toString(),report["body"].toString(),valueText(camera["latitudeDeg"],9),
             valueText(camera["longitudeDeg"],9),valueText(stream["home"]));
    if (!form.isEmpty()) text << "Looking for " + form;
    if (stream.isEmpty()) text << "No placement stream in this scene.";
    else if (!stream.contains("accepted")) text << "No resident page counts available.";
    else text << QString("Whole page · %1 accepted of %2 supplied · %3")
        .arg(valueText(stream["accepted"]),valueText(stream["supplied"]),stream["support"].toString());
    const auto table = [&](const QJsonArray& columns, const QJsonArray& rows) {
        if (!rows.isEmpty()) text << Entries::text({{"details",QJsonObject{{"columns",columns},{"rows",rows}}}});
    };
    const auto label = [](const QJsonObject& p) {
        for (auto key : {"form","layer","material","morphology"})
            if (!p[key].toString().isEmpty()) return p[key].toString();
        return QString("unclassified");
    };
    QMap<QString,int> counts;
    for (auto g : stream["groups"].toArray()) {
        const auto group = g.toObject();
        const auto name = label(group["properties"].toObject());
        if (form.isEmpty() || name == form) counts[name] += group["accepted"].toInt();
    }
    QStringList totals;
    for (auto it = counts.begin(); it != counts.end(); ++it)
        totals << it.key() + " " + QString::number(it.value());
    if (!totals.isEmpty()) text << totals.join(" · ");
    if (!detail["forms"].isObject()) text << "No per-form placement decisions available.";
    else {
        text << "Ground window " + valueText(stream["detailBounds"]) + " · " + detail["provider"].toString();
        const auto generators = detail["generators"].toObject().keys();
        if (!generators.isEmpty()) text << "Window and neighbours · " + generators.join(", ");
        if (const int cleared = detail["clearedPlots"].toInt(); cleared > 0)
            text << QString("Authored clearings skipped %1 whole plots before placement.").arg(cleared);
        QJsonArray rows;
        for (auto it = forms.begin(); it != forms.end(); ++it) {
            if (!form.isEmpty() && it.key() != form) continue;
            const auto f = it.value().toObject(), d = f["decisions"].toObject();
            QStringList reasons;
            int proposed = 0;
            for (auto r = d.begin(); r != d.end(); ++r) {
                proposed += r.value().toInt();
                if (r.key() != "admitted") reasons << r.key() + " " + valueText(r.value());
            }
            rows.append(QJsonArray{it.key(),QString::number(proposed),QString::number(d["admitted"].toInt()),
                valueText(f["representedByStand"]),valueText(f["tapered"]),valueText(f["budgetOmitted"]),
                valueText(f["supplied"]),reasons.join(", ")});
        }
        if (rows.isEmpty()) text << "No matching proposals in this window.";
        table({"form","tried","admitted","grouped","tapered","budget cut","sent","rejection counts"},rows);
        if (!rows.isEmpty() && detail["representedByStand"].toInt() > 0)
            text << "Grouped roots share a stand. The visible blooms are part of its mesh.";
    }
    if (stream.contains("nearby")) {
        const auto omitted = nearby["groupsOmitted"].toInt();
        text << QString("Nearby · %1 of %2 pages · %3 m on chart · %4")
            .arg(valueText(nearby["searched"]),valueText(nearby["required"]),valueText(nearby["radiusNominalM"]),
                 completeSearch(nearby) ? "complete" : "incomplete");
        if (omitted) text.last() += QString(" · omitted groups %1").arg(omitted);
        for (auto g : nearby["groups"].toArray()) {
            const auto record = g.toObject();
            if (!form.isEmpty() && label(record["properties"].toObject()) != form) continue;
            text << "Closest reported · " + valueText(record["distanceNominalM"],4) + " m · " + placementName(record);
            if (record.contains("parentId")) text << "Parent · " + record["parentId"].toString();
            break;
        }
    } else if (stream.contains("nearest")) {
        const auto record = stream["nearest"].toObject();
        if (form.isEmpty() || label(record["properties"].toObject()) == form)
            text << "On this page · " + placementName(record);
    }
    auto said = text.join('\n');
    for (auto& c : said)
        if (c.category() == QChar::Other_Control && c != '\n') c = QChar::ReplacementCharacter;
    return {{"from","graph walk"},{"said",said},{"walk",walk}};
}
}

Survey::Survey(Line& session, Ray& renderer, SessionPrograms& scripts, const SessionPose& pose)
    : line(session), ray(renderer), programs(scripts), observer(pose) {
    line.walkGround = [this](const QString& form) { return start(form); };
    line.words.push_back({"survey","survey","Measure the ground below Ray and save a report of nearby surface entities.",
        [](const QStringList&) { return Line::Ask{}; },
        [this](const QStringList& w, QString&) -> QString {
            if (w.size()!=1) return "Use survey without arguments.";
            return start();
        }});
    deadline.setSingleShot(true);
    deadline.callOnTimeout([this] { refuse("Ray did not return a terrain sample in time."); });
    ray.sampled = [this](const QJsonObject& sample) { return receive(sample); };
}

QString Survey::start(std::optional<QString> form) {
    if (deadline.isActive()) return "A survey is already in progress.";
    const auto* body = line.body(line.shown);
    if (!body || !line.world.refused.isEmpty() || line.departure || !ray.shows(line.world.file) || !ray.loading().isEmpty())
        return "Wait for Ray to show a body in this system before surveying.";
    if (!Ray::knows("site-sample")) return "This Ray cannot sample terrain.";
    if (const auto why = ray.run("site-sample"); !why.isEmpty()) return why;
    walk = form;
    file = line.world.file;
    QJsonObject properties;
    for (auto key : {"radius","gravity","air","pressure","warmth","water","ice-shell","buried-water","heat-below","light",
                     "biosphere","biosphere-revision","biosphere-reason","biosphere-eligible","biosphere-age",
                     "biosphere-draw","biosphere-fraction","biosphere-min-age","climate-pressure","settled",
                     "gas-height","gas-column","gas-scatter","gas-absorb",
                     "surface-temperature","thermal-model","thermal-base","thermal-solar","thermal-peak","thermal-spectrum",
                     "sea","sea-of","sea-phase","sea-density","sea-solid-density","sea-index","sea-tension","sea-rms-slope"})
        if (body->data[key].isObject()) properties[key] = body->data[key];
    QJsonObject wind;
    for (auto key : {"wind-latitude","wind-longitude","wind-east","wind-north","wind-toward","wind-speed"})
        if (body->data[key].isObject()) wind[key] = body->data[key];
    report = {{"body",body->id},{"host",line.state.nearby},{"system",QFileInfo(line.state.seed).fileName()},
              {"hostId",line.state.nearby.isEmpty() ? QString("home") : line.state.nearby},
              {"clock",observer.current()["clock"]},{"properties",properties},{"notes",QJsonArray::fromStringList(line.world.said)}};
    if (!wind.isEmpty()) report["windObservation"] = wind;
    if (!line.systemParts.isEmpty()) report["systemParts"] = QJsonArray::fromStringList(line.systemParts);
    deadline.start(5000);
    programs.started(SessionPrograms::Work::Survey);
    return {};
}

void Survey::refuse(const QString& why) {
    line.tell({{"from",walk ? "graph walk" : "survey"},{"refused",why}});
    programs.completed(SessionPrograms::Work::Survey,why);
}

bool Survey::receive(const QJsonObject& sample) {
    if (!deadline.isActive()) return false;
    deadline.stop();
    const auto camera = sample["camera"].toObject(), terrain = sample["terrain"].toObject();
    if (camera["sample"]!="live" || camera["scene"]!=file || line.world.file!=file || line.departure ||
        !ray.shows(file) || !ray.loading().isEmpty() || report["body"]!=line.shown) {
        refuse("The sample does not match the current body.");
        return true;
    }
    if (report["clock"] != line.clockState() || !line.clock.matches(camera) || !line.clock.matches(terrain)) {
        refuse("The survey and Ray have different simulation times. Wait for the scene to load.");
        return true;
    }
    if (terrain.contains("none")) {
        refuse(terrain["none"].toString());
        return true;
    }
    if (!valid(camera,terrain)) {
        refuse("Ray returned an incomplete terrain sample.");
        return true;
    }
    const auto& datum = line.world.datum;
    if (!datum.matches(camera) || (!datum.terrain.isEmpty() && terrain["referenceRadiusM"] != datum.referenceRadiusM)) {
        refuse("The camera and survey must use the current terrain reference radius.");
        return true;
    }
    const auto center = terrain["center"].toObject();
    double low = center["groundM"].toDouble(), high = low;
    report["clearanceM"] = camera["heightM"].toDouble() - low - center["depthM"].toDouble();
    for (auto key : points) {
        const auto ground = terrain[key].toObject()["groundM"].toDouble();
        low = std::min(low,ground);
        high = std::max(high,ground);
    }
    report["reliefM"] = high-low;
    report["camera"] = camera;
    report["terrain"] = terrain;
    if (walk) {
        line.tell(groundWalk(report,terrain["surfaceStream"].toObject(),*walk));
        programs.completed(SessionPrograms::Work::Survey);
        return true;
    }
    const auto region = observeRegion(terrain["surfaceStream"].toObject());
    const auto path = save(report,region);
    if (path.isEmpty()) {
        refuse("Cannot save the field report in the output directory.");
        return true;
    }
    report["report"] = path;
    const auto support = terrain["walkSupport"].toObject();
    const auto clearance = support["clearanceM"].isDouble()
        ? metres(support["clearanceM"].toDouble()) + " from eye to " + support["source"].toString()
        : metres(report["clearanceM"].toDouble()) + " above the filtered surface";
    auto summary = QString("%1 · %2 survey radius · %3 relief · %4")
        .arg(line.shown,metres(terrain["radiusM"].toDouble()),metres(high-low),clearance);
    if (!region.summary.isEmpty()) summary += "\n" + region.summary;
    summary += "\n" + path;
    line.tell({{"from","survey"},{"said",summary},{"survey",report}});
    programs.completed(SessionPrograms::Work::Survey);
    return true;
}
