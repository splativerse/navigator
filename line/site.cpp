#include "line.h"
#include "coordinates.h"
#include "session_storage.h"
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
QString reading(const QJsonObject& fact) {
    const auto v = fact.value("value");
    if (v.isUndefined() || v.isNull()) return fact["none"].toString("unavailable");
    if (v.isString()) return v.toString();
    if (!v.isDouble()) return "unavailable";
    return (QString::number(v.toDouble(), 'g', 6) + " " + fact["unit"].toString()).trimmed();
}

QJsonObject sampleSchema(const decltype(Line::sample)& sample) {
    const auto reply = sample({"--schema"},{});
    return reply.code ? QJsonObject{} : QJsonDocument::fromJson(reply.out).object();
}

QJsonObject named(const QJsonArray& entries, const QString& name) {
    for (const auto entry : entries)
        if (entry.toObject()["name"] == name) return entry.toObject();
    return {};
}

bool unavailable(const QJsonObject& fact) {
    static const QStringList absent{"unknown","missing","inapplicable","unsupported"};
    return absent.contains(fact["status"].toString()) && fact["value"].isNull() && !fact["none"].toString().isEmpty();
}

bool validInterval(const QJsonArray& bounds) {
    return bounds.size() == 2 && bounds[0].isDouble() && bounds[1].isDouble()
        && std::isfinite(bounds[0].toDouble()) && std::isfinite(bounds[1].toDouble())
        && bounds[0].toDouble() <= bounds[1].toDouble();
}

QString iceLiftDescription(const QJsonObject& fact) {
    static const QStringList states{"dry","below","possible","above"};
    const auto state = fact["value"].toString();
    const auto levels = fact["levels"].toArray();
    if (!states.contains(state) || levels.size() != 9) return {};
    double previous = 0, low = 0, high = 0;
    for (const auto item : levels) {
        const auto level = item.toObject();
        const double pressure = level["pressurePa"].toDouble();
        const auto rise = level["riseM"].toArray();
        const auto temperature = level["temperatureK"].toArray();
        const auto ratio = level["iceRatio"].toArray();
        if (!std::isfinite(pressure) || pressure <= 0 || (previous > 0 && pressure >= previous)
            || !validInterval(rise) || rise[0].toDouble() < 0
            || !validInterval(temperature) || temperature[0].toDouble() <= 0
            || !validInterval(ratio) || ratio[0].toDouble() < 0) return {};
        if (previous == 0 ? (rise[0].toDouble() != 0 || rise[1].toDouble() != 0)
                          : (rise[0].toDouble() <= low || rise[1].toDouble() <= high)) return {};
        previous = pressure;
        low = rise[0].toDouble();
        high = rise[1].toDouble();
    }
    const auto top = levels.last().toObject();
    const auto rise = top["riseM"].toArray();
    return QString("%1 · top %2 to %3 m above reference at %4 Pa").arg(state)
        .arg(rise[0].toDouble(),0,'g',6).arg(rise[1].toDouble(),0,'g',6).arg(top["pressurePa"].toDouble(),0,'g',6);
}

bool validIceParcel(const QJsonObject& record, double expected, bool profile) {
    const auto agrees = [](double actual, double expected) {
        return std::isfinite(actual) && std::abs(actual - expected) <= 1e-10 * expected;
    };
    for (const auto key : {"waterKgM2","vapourKgM2","iceKgM2","topK","startK","startMoleFraction"}) {
        const double value = record[key].toDouble(-1);
        if (!std::isfinite(value) || value < 0) return false;
    }
    const double ice = record["iceKgM2"].toDouble();
    if (record["topK"].toDouble() <= 0 || record["startK"].toDouble() <= 0
        || record["startMoleFraction"].toDouble() > 1
        || !agrees(ice, expected)
        || !agrees(ice + record["vapourKgM2"].toDouble(), record["waterKgM2"].toDouble())) return false;
    if (!profile) return true;
    const auto levels = record["levels"].toArray();
    if (levels.size() != 9) return false;
    double total = 0, previous = 0, height = 0;
    for (qsizetype j = 0; j < levels.size(); ++j) {
        const auto level = levels[j].toObject();
        const double pressure = level["pressurePa"].toDouble();
        const double rise = level["riseM"].toDouble(-1);
        const double fraction = level["iceMassFraction"].toDouble(-1);
        const double contribution = level["iceKgM2"].toDouble(-1);
        if (!(pressure > 0 && level["temperatureK"].toDouble() > 0) ||
            (j ? pressure >= previous || rise <= height : rise != 0) ||
            !(fraction >= 0 && fraction <= 1 && contribution >= 0) ||
            (fraction == 0) != (contribution == 0)) return false;
        previous = pressure;
        height = rise;
        total += contribution;
    }
    return agrees(total, ice) && levels.last().toObject()["temperatureK"] == record["topK"];
}

bool validIceStock(const QJsonArray& bounds, const QJsonObject& fact) {
    const auto cases = fact["cases"].toArray();
    if (bounds[0].toDouble() < 0 || cases.size() != 2) return false;
    // Revision 1 has only the inventory. Never accept half a profile.
    const bool profile = fact["revision"] == "2" || cases.first().toObject().contains("levels")
                         || cases.last().toObject().contains("levels");
    for (qsizetype i = 0; i < cases.size(); ++i)
        if (!validIceParcel(cases[i].toObject(), bounds[i].toDouble(), profile)) return false;
    return true;
}

QString sourceBandDescription(const QJsonObject& band) {
    const int latitude = band["latitudeDeg"].toInt(91);
    const int step = band["step"].toInt(-1);
    if (latitude < -90 || latitude > 90 || latitude % 10 || step < 0 || step >= 24) return {};
    return QString(" · source band %1° latitude · step %2/24").arg(latitude).arg(step + 1);
}

bool validRegionalSource(const QJsonObject& regional) {
    const int step = regional["step"].toInt(-1);
    const int available = regional["available"].toInt();
    const double area = regional["areaFraction"].toDouble();
    const double centroid = regional["centroidM"].toDouble(-1);
    return step >= 0 && step < 24 && available >= 1 && available <= 19
        && area > 0 && area <= 1 && std::isfinite(centroid) && centroid >= 0;
}

QString iceSupplyDescription(const QJsonObject& fact) {
    const double ice = fact["value"].toDouble(-1);
    const double reference = fact["referenceM"].toDouble();
    if (!std::isfinite(ice) || ice < 0 || !std::isfinite(reference) || reference <= 0) return {};
    if (fact["source"] == "bodies.column-regional-ice") {
        const auto regional = fact["regional"].toObject();
        if (!validRegionalSource(regional) || fact.contains("parcel") || fact.contains("band")
            || fact.contains("otherIceKgM2")) return {};
        return reading(fact) + QString(" · regional mean over supported area · %1/19 zones · %2% of surface · step %3/24 · centroid %4 m")
            .arg(regional["available"].toInt()).arg(100 * regional["areaFraction"].toDouble(),0,'g',6)
            .arg(regional["step"].toInt() + 1).arg(regional["centroidM"].toDouble(),0,'g',6);
    }
    const auto parcel = fact["parcel"].toObject();
    const double centroid = parcel["centroidM"].toDouble(-1);
    if (fact.contains("regional") || !std::isfinite(centroid) || centroid < 0
        || !validIceParcel(parcel, ice, true)) return {};
    if (fact["source"] == "bodies.column-ice-stock") {
        const double other = fact["otherIceKgM2"].toDouble(-1);
        if (fact.contains("band") || !std::isfinite(other) || other < ice) return {};
        return reading(fact) + " · lower of two trials";
    }
    if (fact["source"] != "bodies.column-band-ice" || fact.contains("otherIceKgM2")) return {};
    const auto band = fact["band"].toObject();
    const auto source = sourceBandDescription(band);
    if (source.isEmpty() || band["iceKgM2"] != fact["value"]) return {};
    return reading(fact) + source;
}

QString iceOpticsDescription(const QJsonObject& fact) {
    const double depth = fact["value"].toDouble(-1);
    if (!std::isfinite(depth) || depth < 0) return {};
    if (!fact.contains("optics")) return depth == 0 ? reading(fact) : QString{};

    const auto optics = fact["optics"].toObject();
    const auto method = optics["method"].toString();
    const double retained = optics["retainedKgM2"].toDouble();
    const double lost = optics["lostKgM2"].toDouble(-1);
    const double extinction = optics["extinctionM2Kg"].toDouble(-1);
    if (!std::isfinite(retained) || retained <= 0 || !std::isfinite(lost) || lost < 0
        || !std::isfinite(extinction) || extinction < 0) return {};
    auto result = reading(fact) + QString(" · %1 · %2 kg/m² retained · %3 kg/m² lost · %4 m²/kg")
        .arg(method).arg(retained,0,'g',6).arg(lost,0,'g',6).arg(extinction,0,'g',6);
    if (method == "stated") {
        if (optics.contains("radiusM") || optics.contains("particlesPerM2")) return {};
    } else if (method == "spheres") {
        const double radius = optics["radiusM"].toDouble();
        const double count = optics["particlesPerM2"].toDouble();
        if (!std::isfinite(radius) || radius <= 0 || !std::isfinite(count) || count <= 0 || extinction <= 0) return {};
        result += QString(" · radius %1 m · %2 particles/m²").arg(radius,0,'g',6).arg(count,0,'g',6);
    } else return {};
    return result;
}

QString hazeDescription(const QJsonObject& fact) {
    const double depth = fact["value"].toDouble(-1);
    if (!std::isfinite(depth) || depth < 0) return {};
    if (depth == 0) return fact.contains("haze") ? QString{} : reading(fact);

    const auto haze = fact["haze"].toObject();
    for (const auto key : {"referenceM","bodyRadiusM","fraction","massKgM2","extinctionM2Kg"}) {
        const double value = haze[key].toDouble();
        if (!(std::isfinite(value) && value > 0)) return {};
    }
    const double base = haze["baseM"].toDouble(-1), top = haze["topM"].toDouble();
    const auto albedo = haze["albedo"].toArray();
    if (!(base >= 0 && top > base && std::isfinite(top)) || albedo.size() != 3 ||
        haze["fraction"].toDouble() > 1) return {};
    for (const auto channel : albedo) {
        const double value = channel.toDouble(-1);
        if (!(value >= 0 && value <= 1)) return {};
    }
    return reading(fact) + QString(" · %1 to %2 m above reference").arg(base,0,'g',6).arg(top,0,'g',6);
}

QString seasonalIceDescription(const QJsonObject& fact, const Coordinates& direction) {
    const auto positive = [](const QJsonValue& v) {
        return std::isfinite(v.toDouble()) && v.toDouble() > 0;
    };
    const auto latitude = 10 * std::round(direction.latitude / 10);
    const auto trials = fact["trials"].toArray();
    if (fact["latitudeDeg"] != latitude || !positive(fact["pressurePa"]) || trials.size() != 24)
        return {};
    int accepted = 0;
    double peak = 0;
    for (const auto trial : trials) {
        const auto row = trial.toObject();
        if (row.contains("none")) {
            if (row.size() != 1 || row["none"].toString().trimmed().isEmpty()) return {};
            continue;
        }
        const double ice = row["iceKgM2"].toDouble(-1);
        const double water = row["waterKgM2"].toDouble(-1);
        const double vapour = row["waterPa"].toDouble(-1);
        if (row.size() != 4 || !positive(row["startK"])
            || !std::isfinite(water) || water < 0 || !std::isfinite(vapour) || vapour < 0
            || (water == 0) != (vapour == 0)
            || !std::isfinite(ice) || ice < 0 || ice > water) return {};
        ++accepted;
        peak = std::max(peak, ice);
    }
    if (!accepted || fact["value"] != peak) return {};
    return QString("sea-level climate at %1° latitude · %2/24 accepted · peak %3 kg/m² · no clock mapping")
        .arg(latitude).arg(accepted).arg(peak,0,'g',6);
}

bool validIceEpoch(const QJsonObject& fact) {
    const double fraction = fact["yearFraction"].toDouble(-1);
    const int step = fact["step"].toInt(-1);
    const double declination = fact["solarDeclinationDeg"].toDouble(180);
    for (const auto key : {"yearSeconds","pressurePa"}) {
        const double value = fact[key].toDouble();
        if (!std::isfinite(value) || value <= 0) return false;
    }
    return !fact.contains("none") && fraction >= 0 && fraction < 1 && step == std::floor(24 * fraction)
        && std::isfinite(declination) && std::abs(declination) <= 90;
}

bool validIceEstimate(const QJsonObject& row, double ice) {
    const double water = row["waterKgM2"].toDouble(-1);
    const double start = row["startK"].toDouble();
    return std::isfinite(ice) && ice >= 0 && std::isfinite(water) && water >= ice
        && std::isfinite(start) && start > 0;
}

QString epochIceDescription(const QJsonObject& fact, double latitude) {
    const double ice = fact["value"].toDouble(-1);
    if (!std::isfinite(latitude) || std::abs(latitude) > 90 || std::fmod(latitude, 10) != 0
        || fact["latitudeDeg"] != latitude || !validIceEpoch(fact) || !validIceEstimate(fact, ice)) return {};
    return QString("model step %1/24 at %2° latitude · %3 kg/m² · solar declination %4°")
        .arg(fact["step"].toInt() + 1).arg(latitude).arg(ice,0,'g',6).arg(fact["solarDeclinationDeg"].toDouble(),0,'g',6);
}

QString regionalIceDescription(const QJsonObject& fact) {
    if (unavailable(fact)) {
        static const QSet<QString> metadata{"unit","provider","revision","method","validity","resolutionM",
                                            "uncertainty","status","none","value"};
        for (const auto& key : fact.keys())
            if (!metadata.contains(key)) return {};
        const auto reason = fact["none"].toString().simplified();
        if (reason.isEmpty()) return {};
        return fact["status"].toString() + " · " + reason;
    }
    const auto zones = fact["zones"].toArray();
    const auto validity = fact["validity"].toString().simplified();
    const double resolution = fact["resolutionM"].toDouble();
    if (fact["status"] != "available" || !validIceEpoch(fact) || validity.isEmpty()
        || !std::isfinite(resolution) || resolution <= 0 || zones.size() != 19) return {};
    QStringList rows;
    int available = 0;
    for (int i = 0; i < zones.size(); ++i) {
        const auto row = zones[i].toObject();
        const int latitude = -90 + 10*i;
        if (row["latitudeDeg"] != latitude) return {};
        const auto status = row["status"].toString();
        const auto prefix = QString("%1° · ").arg(latitude,3) + status + " · ";
        if (status == "available") {
            const double ice = row["iceKgM2"].toDouble(-1);
            if (row.size() != 5 || !validIceEstimate(row, ice)) return {};
            rows << prefix + QString("ice %1 kg/m² · water %2 kg/m² · start %3 K")
                .arg(ice,0,'g',6).arg(row["waterKgM2"].toDouble(),0,'g',6).arg(row["startK"].toDouble(),0,'g',6);
            ++available;
        } else {
            const auto reason = row["none"].toString().simplified();
            if (row.size() != 3 || reason.isEmpty() ||
                (status != "unknown" && status != "unsupported" && status != "inapplicable")) return {};
            rows << prefix + reason;
        }
    }
    if (fact["value"].toInt(-1) != available) return {};
    return QString("%1/19 zones available · model step %2/24 · solar declination %3°\n")
        .arg(available).arg(fact["step"].toInt() + 1).arg(fact["solarDeclinationDeg"].toDouble(),0,'g',6)
        + validity + '\n' + rows.join('\n');
}

bool hasSheetData(const QJsonObject& fact) {
    for (const auto key : {"band","regional","radiusRatio","thicknessRatio","profile","detail","taper","driftRadPerSec","phaseRad",
                           "upperDriftRadPerSec","upperPhaseRad","ascentWind","momentum","flow","width","height","precision","rgbaSha256","probe"})
        if (fact.contains(key)) return true;
    return false;
}

bool validSheetSpan(const QJsonObject& layer) {
    const double radius = layer["radiusRatio"].toDouble(), width = layer["thicknessRatio"].toDouble();
    return width > 0 && radius-width/2 > 1 && radius+width/2 <= 2;
}

bool validSheetProfile(const QJsonObject& profile) {
    const auto fractions = profile["fractions"].toArray();
    if (!validSheetSpan(profile) || fractions.size() != 4) return false;
    double total = 0;
    for (const auto item : fractions) {
        const double share = item.toDouble(-1);
        if (!(share >= 0 && share <= 1)) return false;
        total += share;
    }
    return std::abs(total - 1) <= 1e-10;
}

QString ascentWindDescription(const QJsonObject& model, double drift, bool split) {
    const double spin = model["spinRadPerSec"].toDouble();
    const double reference = model["referenceRadiusM"].toDouble();
    const double centroid = model["centroidRadiusM"].toDouble();
    const double radius = model["speedRadiusM"].toDouble(), speed = model["speedMps"].toDouble();
    const int count = model["profiles"].toInt();
    if (model["method"] != "ascent" || !(spin > 0 && std::isfinite(spin)
          && reference > 0 && centroid > reference && std::isfinite(centroid)
          && radius > 0 && std::isfinite(radius) && count > 0 && speed < 0 && std::isfinite(speed)
          && drift < 0 && qFuzzyCompare(drift, speed/radius))) return {};
    return QString(" · %1 from ascent · %2 m/s westward (%3 %4)")
        .arg(split ? "lower wind" : "wind").arg(-speed,0,'g',6)
        .arg(count).arg(count == 1 ? "profile" : "profiles");
}

QString momentumDescription(const QJsonObject& model, bool seasonal) {
    const double slip = model["slip"].toDouble(-1);
    const double spin = model["spinRadPerSec"].toDouble();
    const double lower = model["lowerRadiusM"].toDouble(), upper = model["upperRadiusM"].toDouble();
    const int count = model["profiles"].toInt();
    if (!(slip >= 0 && slip <= 1 && spin > 0 && std::isfinite(spin)
          && lower > 0 && upper > lower && std::isfinite(upper) && count > 0)) return {};
    auto text = QString(" · modelled upper wind · slip %1").arg(slip,0,'g',6);
    if (slip == 0) text += " (rigid)";
    else if (slip == 1) text += " (torque-free)";
    if (seasonal) text += QString(" · annual mean radii (%1 %2)").arg(count).arg(count == 1 ? "profile" : "profiles");
    return text;
}

QString iceSheetDescription(const QJsonObject& fact, const Coordinates& at) {
    const double peak = fact["value"].toDouble(-1);
    if (!std::isfinite(peak) || peak < 0) return {};
    if (peak == 0) return hasSheetData(fact) ? QString{} : reading(fact);

    static const QRegularExpression digest("^[0-9a-fA-F]{64}\\z");
    const auto inRange = [](const QJsonValue& value, double low, double high) {
        return value.isDouble() && value.toDouble() >= low && value.toDouble() <= high;
    };
    const auto validMotion = [&](const QJsonValue& drift, const QJsonValue& phase) {
        return inRange(drift, -1, 1) && inRange(phase, -std::numbers::pi, std::numbers::pi);
    };
    const bool split = fact.contains("upperDriftRadPerSec") || fact.contains("upperPhaseRad")
                       || fact.contains("momentum") || fact.contains("flow");
    if (split && (!fact.contains("profile") || !validMotion(fact["upperDriftRadPerSec"], fact["upperPhaseRad"])))
        return {};
    const auto probe = fact["probe"].toObject();
    const int width = fact["width"].toInt(), height = fact["height"].toInt();
    if (fact.contains("regional") != probe.contains("supplyStatus")) return {};
    if (fact.contains("regional")) {
        if (!validRegionalSource(fact["regional"].toObject()) || fact.contains("band")
            || fact.contains("profile") || width != 1024 || height != 512) return {};
    } else if (fact.contains("band")) {
        if (height != 1024 || (width != 512 && width != 1024 && width != 2048)) return {};
    } else if (width != 512 || height != 256) return {};
    if (!inRange(fact["radiusRatio"], 1, 2) || !validMotion(fact["driftRadPerSec"], fact["phaseRad"])
        || !digest.match(fact["rgbaSha256"].toString()).hasMatch()
        || !inRange(probe["latitudeDeg"], -90, 90) || !inRange(probe["longitudeDeg"], -180, 180)
        || std::abs(probe["latitudeDeg"].toDouble()-at.latitude) > 1e-7
        || std::abs(std::remainder(probe["longitudeDeg"].toDouble()-at.longitude,360.)) > 1e-7
        || !inRange(probe["opticalDepth"], 0, peak)) return {};
    const QString where = at.latitude || at.longitude ? at.text() : QString("0°N 0°E");
    auto result = reading(fact) + QString(" · probe at %1 %2").arg(where).arg(probe["opticalDepth"].toDouble(),0,'g',6);
    if (fact.contains("ascentWind")) {
        const auto model = ascentWindDescription(fact["ascentWind"].toObject(), fact["driftRadPerSec"].toDouble(), split);
        if (model.isEmpty()) return {};
        result += model;
    }
    if (fact.contains("regional")) {
        const auto status = probe["supplyStatus"].toString();
        result += " · regional layer · local supply " + status;
        if (status == "unsupported") {
            const auto reason = probe["none"].toString().simplified();
            if (reason.isEmpty() || probe["opticalDepth"] != 0) return {};
            result += " · " + reason;
        } else if (status != "available" || probe.contains("none")) return {};
    } else if (fact.contains("band")) {
        const auto band = fact["band"].toObject();
        const auto source = sourceBandDescription(band);
        const double stock = band["iceKgM2"].toDouble();
        if (source.isEmpty() || !std::isfinite(stock) || stock <= 0) return {};
        result += source + QString(" · %1 kg/m²").arg(stock,0,'g',6);
    }
    if (fact.contains("detail") != probe.contains("resolvedDepth")) return {};
    if (fact.contains("taper") || probe.contains("insetFraction") ||
        probe.contains("baseRadiusRatio") || probe.contains("topRadiusRatio")) {
        if (split || !fact.contains("detail") || !fact.contains("profile") ||
            !inRange(fact["taper"], 0, .75) ||
            !inRange(probe["insetFraction"], 0, fact["taper"].toDouble())) return {};
    }
    if (probe.contains("lowerOpticalDepth") || probe.contains("upperOpticalDepth")) {
        if (!split || !inRange(probe["lowerOpticalDepth"], 0, peak)
            || !inRange(probe["upperOpticalDepth"], 0, peak)) return {};
    }
    if (probe.contains("lowerResolvedDepth") || probe.contains("upperResolvedDepth")) {
        if (!split || !fact.contains("detail")
            || !inRange(probe["lowerResolvedDepth"], 0, 2*probe["lowerOpticalDepth"].toDouble(peak))
            || !inRange(probe["upperResolvedDepth"], 0, 2*probe["upperOpticalDepth"].toDouble(peak))) return {};
    }
    if (fact.contains("detail")) {
        const auto fine = fact["detail"].toObject();
        const int repeats = fine["repeats"].toInt();
        if (!fact.contains("thicknessRatio") || repeats < 2 || repeats > 16384 || repeats % 2
            || fine["width"].toInt() < 1 || fine["height"].toInt() < 1
            || !digest.match(fine["rgbaSha256"].toString()).hasMatch()
            || !inRange(probe["resolvedDepth"], 0, 2*probe["opticalDepth"].toDouble())) return {};
        result += QString(" · with local detail %1").arg(probe["resolvedDepth"].toDouble(),0,'g',6);
    }
    if (fact.contains("profile")) {
        const auto profile = fact["profile"].toObject();
        if (!validSheetSpan(fact) || !validSheetProfile(profile)) return {};
        result += QString(" · profile thickness %1 body radii").arg(profile["thicknessRatio"].toDouble(),0,'g',6);
        if (fact.contains("taper")) {
            const double radius = profile["radiusRatio"].toDouble(), span = profile["thicknessRatio"].toDouble();
            const double base = probe["baseRadiusRatio"].toDouble(), top = probe["topRadiusRatio"].toDouble();
            const double inset = probe["insetFraction"].toDouble();
            if (!(base >= radius-span/2 && top <= radius+span/2 && top > base) ||
                std::abs((top-base) - span*(1-inset)) > 1e-12) return {};
            result += QString(" · taper %1 · local inset %2 · base %3, top %4 body radii")
                .arg(fact["taper"].toDouble(),0,'g',6).arg(inset,0,'g',6)
                .arg(base,0,'g',10).arg(top,0,'g',10);
        }
        if (split) {
            result += QString(" · lower drift %1 rad/s, phase %2 rad · upper drift %3 rad/s, phase %4 rad")
                .arg(fact["driftRadPerSec"].toDouble(),0,'g',6).arg(fact["phaseRad"].toDouble(),0,'g',6)
                .arg(fact["upperDriftRadPerSec"].toDouble(),0,'g',6).arg(fact["upperPhaseRad"].toDouble(),0,'g',6);
            if (fact.contains("flow")) {
                const auto flow = fact["flow"].toObject();
                if (!inRange(flow["phaseRad"], -std::numbers::pi, std::numbers::pi) ||
                    !inRange(flow["sineRad"], -.1, .1) || !inRange(flow["cosineRad"], -.1, .1)) return {};
                result += QString(" · shared outline, phase %1 rad").arg(flow["phaseRad"].toDouble(),0,'g',6);
            }
            if (fact.contains("momentum")) {
                const auto model = momentumDescription(fact["momentum"].toObject(), fact.contains("band"));
                if (model.isEmpty()) return {};
                result += model;
            }
        }
    } else if (fact.contains("thicknessRatio")) {
        if (!validSheetSpan(fact)) return {};
        result += QString(" · thickness %1 body radii").arg(fact["thicknessRatio"].toDouble(),0,'g',6);
    }
    if (fact.contains("precision")) {
        if (fact["precision"] != 16) return {};
        result += " · 16-bit optical map";
    }
    return result;
}

// The global envelope estimate and a pressure column can be present
// independently. Keep their radii, validity and refusal reasons separate.
QString envelopeDescription(const QJsonObject& point, QJsonObject& envelope, QString& text) {
    enum Shape { Level, Positive, Latitude, Speed };
    struct Field { QString name, label, unit; Shape shape = Positive; };
    const Field readings[] = {
        {"level", "Layer", "", Level}, {"radius", "Bulk radius", "m"},
        {"rotation", "Rotation", "rad/s"}, {"latitude", "Reference latitude", "degree", Latitude},
        {"beta", "Coriolis gradient", "1/(m*s)"}, {"wind", "RMS eddy speed", "m/s", Speed},
        {"jet-spacing", "Jet spacing", "m"}
    };
    QStringList lines, limits;
    bool relevant = false;
    for (const auto& field : readings) {
        const auto key = "bodies.envelope-" + field.name;
        if (!point.contains(key)) continue; // Optional, including on older samplers.
        const auto fact = point[key].toObject();
        const auto error = "Invalid envelope observation or unit for " + key + ".";
        if (!fact["unit"].isString() || fact["unit"] != field.unit) return error;
        const auto validity = fact["validity"].toString().simplified();
        const auto status = fact["status"].toString();
        QString label;
        if (unavailable(fact)) {
            const auto reason = fact["none"].toString().simplified();
            if (reason.isEmpty() || fact.contains("origin")) return error;
            label = status + " · " + reason;
        } else {
            const auto origin = fact["origin"].toString();
            const auto value = fact["value"];
            if (status != "available" || fact.contains("none") || origin.trimmed().isEmpty() || validity.isEmpty()) return error;
            if (field.shape == Level) {
                if (value.toString().trimmed().isEmpty()) return error;
            } else {
                const double n = value.toDouble();
                if (!value.isDouble() || !std::isfinite(n) || (field.shape == Latitude && std::abs(n) > 90) ||
                    (field.shape == Speed && n < 0) || (field.shape == Positive && n <= 0))
                    return error;
            }
            label = reading(fact) + " · " + origin;
            const auto note = fact["note"].toString().simplified();
            if (!note.isEmpty()) label += " · " + note;
        }
        envelope[key] = fact;
        relevant |= status != "inapplicable";
        // Summarise the global scale and keep the inputs in the record.
        if (status != "available" || field.name == "wind" || field.name == "jet-spacing")
            lines << field.label + " · " + label;
        if (!validity.isEmpty() && !limits.contains(validity)) limits << validity;
    }
    if (relevant) {
        text += "\nGlobal envelope";
        const auto radius = envelope.value("bodies.envelope-radius").toObject();
        if (radius["status"] == "available") text += " at the bulk radius · " + reading(radius);
        text += '\n' + (limits + lines).join('\n');
    }
    return {};
}

// A spherical atmospheric reference belongs to the body frame. No
// geographic anchor, landing site or map cell is implied by its radius.
QString columnDescription(const QJsonObject& point, const Coordinates& direction, bool directed,
                          QJsonObject& fields, QString& text) {
    enum Shape { Scalar, MolarMass, DryExponent, Interval, Lift, Stock, Supply, Optics, Sheet, Haze, Seasonal, Epoch, Band };
    struct Field { QString name, label, unit; Shape shape = Scalar; };
    const Field readings[] = {
        {"pressure", "Pressure", "Pa"}, {"radius", "Radius", "m"},
        {"gravity", "Gravity", "m/s2"}, {"mass", "Mass above", "kg/m2"},
        {"temperature", "Temperature", "K", Interval},
        {"water-fraction", "Water vapour mole fraction", "", Interval},
        {"water-pressure", "Water vapour partial pressure", "Pa", Interval},
        {"ice-equilibrium", "Equilibrium pressure over ice", "Pa", Interval},
        {"ice-ratio", "Ice saturation ratio", "", Interval},
        {"molar-mass", "Dry gas molar mass", "g/mol", MolarMass},
        {"dry-exponent", "Dry gas exponent", "", DryExponent},
        {"ice-lift", "Ice saturation on lift", "", Lift},
        {"ice-stock", "Suspended ice estimate", "kg/m2", Stock},
        {"ice-supply", "Modelled ice supply", "kg/m2", Supply},
        {"ice-optics", "Reference vertical optical depth", "", Optics},
        {"ice-sheet", "Ice sheet peak optical depth", "", Sheet},
        {"seasonal-ice", "Seasonal ice trial", "kg/m2", Seasonal},
        {"epoch-ice", "Epoch ice", "kg/m2", Epoch},
        {"band-ice", "Source ice", "kg/m2", Band},
        {"haze", "Haze optical depth", "", Haze}
    };
    QStringList lines;
    const bool noPressure = unavailable(point["bodies.column-pressure"].toObject());
    const auto supply = point["bodies.column-ice-supply"].toObject();
    for (const auto& field : readings) {
        const auto key = "bodies.column-" + field.name;
        if (!point.contains(key)) {
            if (field.shape != Scalar) continue; // Older providers supply only the four scalars.
            return "This sample provider does not supply " + key + ".";
        }
        const auto fact = point[key].toObject();
        const auto value = fact["value"];
        const bool dryGas = field.shape == MolarMass || field.shape == DryExponent;
        const bool climate = field.shape == Seasonal || field.shape == Epoch;
        const bool suspended = field.shape == Supply || field.shape == Optics || field.shape == Haze;
        const auto error = "Invalid atmospheric observation or unit for " + key + ".";
        if (!fact["unit"].isString() || fact["unit"] != field.unit) return error;
        QString label;
        if (unavailable(fact)) {
            if (dryGas && (fact.contains("origin") || fact["none"].toString().trimmed().isEmpty()))
                return error;
            if (field.shape == Lift && fact.contains("levels")) return error;
            if (field.shape == Stock && fact.contains("cases")) return error;
            if ((suspended || field.shape == Sheet) && fact["none"].toString().trimmed().isEmpty()) return error;
            if (field.shape == Haze && fact.contains("haze")) return error;
            if (field.shape == Supply) {
                for (const auto name : {"source","referenceM","parcel","band","regional","otherIceKgM2"})
                    if (fact.contains(name)) return error;
            }
            if (field.shape == Optics && fact.contains("optics")) return error;
            if (field.shape == Sheet && hasSheetData(fact)) return error;
            if (field.shape == Seasonal && (fact.contains("latitudeDeg") || fact.contains("pressurePa")
                                            || fact.contains("trials"))) return error;
            if (field.shape == Epoch || field.shape == Band) {
                if (fact["none"].toString().trimmed().isEmpty()) return error;
                for (const auto name : {"latitudeDeg","step","yearFraction","yearSeconds","solarDeclinationDeg",
                                        "startK","waterKgM2","pressurePa"})
                    if (fact.contains(name)) return error;
            }
            label = fact["status"].toString();
            if (field.name == "pressure" || dryGas ||
                ((climate || suspended || field.shape == Sheet) && directed))
                label += " · " + fact["none"].toString().simplified();
        } else if (fact["status"] != "available") return error;
        else if (dryGas) {
            const auto origin = fact["origin"].toString();
            const auto validity = fact["validity"].toString().simplified();
            const double n = value.toDouble();
            if (fact.contains("none") || !value.isDouble() || !std::isfinite(n) || n <= 0 ||
                (field.shape == DryExponent && n >= 1) ||
                (origin != "follows" && origin != "stated") || validity.isEmpty()) return error;
            // Keep enough digits to replay the derived value as an explicit input.
            label = QString::number(n, 'g', QLocale::FloatingPointShortest);
            if (!field.unit.isEmpty()) label += " " + field.unit;
            label += (origin == "follows" ? " · derived · " : " · stated · ") + validity;
        }
        else if (suspended) {
            if (fact.contains("none")) return error;
            if (field.shape == Haze) label = hazeDescription(fact);
            else label = field.shape == Supply ? iceSupplyDescription(fact) : iceOpticsDescription(fact);
            if (label.isEmpty()) return error;
        } else if (climate || field.shape == Band) {
            // A host selects the source latitude independently of this probe.
            const double latitude = field.shape == Band ? fact["latitudeDeg"].toDouble(91)
                                                        : 10 * std::round(direction.latitude / 10);
            label = field.shape == Seasonal ? seasonalIceDescription(fact, direction)
                                            : epochIceDescription(fact, latitude);
            if (label.isEmpty()) return error;
        } else if (field.shape == Lift || field.shape == Sheet) {
            label = field.shape == Lift ? iceLiftDescription(fact) : iceSheetDescription(fact, direction);
            if (label.isEmpty()) return error;
            if (field.shape == Sheet && value.toDouble() > 0 && point.contains("bodies.column-ice-supply")
                && fact["regional"] != supply["regional"]) return error;
        } else if (field.shape == Interval || field.shape == Stock) {
            const auto bounds = value.toArray();
            if (!validInterval(bounds)) return error;
            if (field.shape == Stock && !validIceStock(bounds, fact)) return error;
            label = QString("%1 to %2 %3").arg(bounds[0].toDouble(),0,'g',6)
                .arg(bounds[1].toDouble(),0,'g',6).arg(field.unit).trimmed();
        } else {
            if (!value.isDouble()) return error;
            label = reading(fact);
        }
        fields[key] = fact;
        if (field.shape == Haze && !directed && unavailable(fact)) continue;
        // Preserve the full inventory for clients. Its summary already
        // appears beside the optical probe when a band is present.
        if (field.shape == Band) {
            for (const auto name : {"bodies.column-ice-supply","bodies.column-ice-sheet"}) {
                const auto source = point[name].toObject()["band"].toObject();
                if (!source.isEmpty() && (source["latitudeDeg"] != fact["latitudeDeg"] ||
                    source["step"] != fact["step"] || source["iceKgM2"] != value)) return error;
            }
            continue;
        }
        // Seasonal supply and optics can use the climate trials' own pressure.
        if (noPressure && field.name != "pressure" && !dryGas &&
            !((climate || suspended) && (directed || !unavailable(fact)))
            && !(field.shape == Sheet && (fact.contains("band") || fact.contains("regional")
                                          || supply.contains("regional")))) continue;
        lines << field.label + " · " + label;
    }
    text = lines.join('\n');
    return {};
}

bool validFlux(const QJsonObject& fact) {
    if (fact["unit"] != "W/m2") return false;
    if (fact["status"] == "available")
        return fact["value"].isDouble() && std::isfinite(fact["value"].toDouble()) && fact["value"].toDouble() >= 0;
    return unavailable(fact);
}

QString pointDescription(const QJsonObject& point, const QJsonObject& evidence) {
    const auto coverage = point["bodies.sea-covered"].toObject();
    const auto sea = coverage["value"];
    QString local;
    const auto temperature = point["bodies.thermal-temperature"].toObject();
    if (temperature["status"] == "available" && temperature["unit"] == "K" &&
        temperature["value"].isDouble())
        local = "Projected ground temperature · " + reading(temperature);
    else if (sea == 0) local = "No sea at this point.";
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
            if (wet == 1 && evidence["depthM"].isDouble())
                local += QString(" · depth %1 m").arg(evidence["depthM"].toDouble(), 0, 'f', 2);
            if (evidence["cellM"].isDouble())
                local += QString(" · %1 m filter").arg(evidence["cellM"].toDouble());
            local += "   Physical coverage unresolved.";
        } else {
            local = "Local sea coverage · " + reading(coverage);
            if (terrain.contains("none")) local += "   Rendered terrain · " + reading(terrain);
        }
    }
    return local;
}

// Older samplers may omit the schema or the optional survey entirely.
// When supplied, the reading must match the selected provider's declaration.
QString checkShoreline(const QJsonObject& point, const QJsonObject& schema, const QString& key) {
    if (!point.contains(key)) return {};
    const auto fact = point[key].toObject();
    const auto offer = named(schema["providers"].toArray(), key);
    if (((fact.contains("provider") || !offer.isEmpty()) && fact["provider"] != key) ||
        (offer.contains("revision") && fact["revision"] != offer["revision"]) ||
        (offer.contains("unit") && fact["unit"] != offer["unit"]) ||
        (fact.contains("unit") && fact["unit"] != ""))
        return "The shoreline reading disagrees with its provider, revision or unit.";
    if (fact["status"] == "available") {
        if (fact["value"].isDouble() && !fact.contains("none")) return {};
    } else if (unavailable(fact) && !fact["none"].toString().trimmed().isEmpty()) return {};
    return "The shoreline reading has an inconsistent status, value or absence reason.";
}

QString footprint(const QJsonObject& fact, const QJsonObject& evidence, double radius, double filter, QString& text) {
    if (fact.isEmpty()) {
        text = "No shoreline provider for this footprint. Check the terrain probe and sample version.";
        return {};
    }
    if (unavailable(fact)) {
        text = "Footprint · " + fact["status"].toString() + " · " + reading(fact);
        return {};
    }
    const auto points = evidence["points"].toArray();
    const QStringList names{"center","east","west","north","south"};
    if (fact["status"] != "available" || fact["resolutionM"] != filter ||
        evidence["radiusM"] != radius || evidence["cellM"] != filter || points.size() != names.size())
        return "The shoreline provider did not confirm the requested radius, filter and five samples.";
    int wet = 0;
    for (qsizetype i = 0; i < points.size(); ++i) {
        const auto row = points[i].toObject();
        if (row["name"] != names[i] || !row["seaCovered"].isBool() || row["cellM"] != filter)
            return "The shoreline provider returned inconsistent sample points.";
        wet += row["seaCovered"].toBool();
    }
    if (fact["value"] != double(wet) / points.size())
        return "The shoreline share disagrees with its five samples.";
    text = QString("Rendered terrain · %1 m filter · Sea at %2 of 5 samples. Area coverage unknown.").arg(filter).arg(wet);
    return {};
}

QString landscapeDescription(const QJsonObject& point, QString& text) {
    const auto spacing = point["bodies.landscape-spacing"].toObject();
    if (spacing.isEmpty())
        return "The sample provider omitted bodies.landscape-spacing. Use a version supporting --with=landscape.";
    if (unavailable(spacing)) {
        text = "Landscape · " + spacing["status"].toString() + " · " + reading(spacing);
        return {};
    }
    // Keep valid zeros distinct from unavailable estimates. Each complete
    // observation, including the reason for any absence, stays in the sample.
    QString error;
    const auto show = [&](const QString& name, const QString& unit) -> QString {
        const auto key = "bodies." + name;
        const auto fact = point[key].toObject();
        if (fact.isEmpty()) return "missing";
        if (unavailable(fact)) return fact["status"].toString();
        const auto value = fact["value"];
        if (fact["status"] == "available" && fact["unit"] == unit) {
            if (unit.isEmpty() && (value == "sea" || value == "boundary")) return value.toString();
            const double v = value.toDouble(-1);
            if (v >= 0 && std::isfinite(v)) {
                if (name == "catchment-edge") {
                    if (v == 1) return "truncated";
                    if (v == 0) return "interior";
                } else if (unit == "1" && (v <= 1 || name == "bed-grade")) return QString::number(v,'g',4);
                else if ((unit == "m" || unit == "m2") && (v > 0 || name == "spill-depth" || name == "liquid-depth"))
                    return reading(fact);
            }
        }
        error = "Invalid landscape estimate or unit for " + key + ".";
        return {};
    };
    text = "Landscape · grid " + show("landscape-spacing","m");
    if (point["bodies.liquid-depth"].toObject()["status"] == "available") {
        text += QString(" · liquid depth %1 · bed grade %2").arg(show("liquid-depth","m"),show("bed-grade","1"));
        return error;
    }
    text += QString(" · sky view %1 · primary incidence %2").arg(show("sky-view","1"),show("slope-incidence","1"));
    const auto incidence = point["bodies.slope-incidence"].toObject();
    if (incidence["status"] == "available" && incidence["value"] == 0) {
        const auto reason = incidence["primary"].toObject()["visibility"].toString();
        if (reason == "below-horizontal") text += " (below horizontal)";
        else if (reason == "terrain") text += " (blocked by terrain)";
        else if (reason == "back-facing") text += " (slope faces away)";
    }
    text += QString("\nPotential drainage · catchment %1 (%2) · outlet %3 · spill depth %4")
        .arg(show("catchment-area","m2"),show("catchment-edge","1"),show("drain-outlet",""),show("spill-depth","m"));
    return error;
}

QString regolithDescription(const QJsonObject& point, QString& text) {
    const auto observation = point.value("bodies.regolith-depth");
    if (observation.isUndefined()) return {}; // Optional landscape provider.
    const auto fact = observation.toObject();
    const auto uncertainty = fact.value("uncertainty");
    const bool known = !uncertainty.isUndefined() && !uncertainty.isNull();
    if (known && (fact["status"] != "available" || !uncertainty.isDouble() ||
                  !std::isfinite(uncertainty.toDouble()) || uncertainty.toDouble() < 0))
        return "Invalid uncertainty for bodies.regolith-depth.";
    if (unavailable(fact)) {
        text += "\nLoose layer depth · " + fact["status"].toString();
        return {};
    }
    const auto depth = fact["value"].toDouble(-1);
    if (fact["status"] != "available" || fact["unit"] != "m" || !std::isfinite(depth) || depth < 0)
        return "Invalid landscape estimate or unit for bodies.regolith-depth.";
    text += "\nLoose layer depth · " + reading(fact) + " · uncertainty ";
    text += known ? QString::number(uncertainty.toDouble(),'g',6) + " " + fact["unit"].toString() : "unknown";
    return {};
}

QString mobilityDescription(const QJsonObject& point, const QJsonObject& body, QString& text) {
    if (!point.contains("bodies.loose-depth")) return {}; // Optional provider.
    // A declared disk can yield only unavailable observations, for example
    // when the footprint crosses its edge. Keep those states visible.
    for (auto key : {"loose-latitude","loose-longitude","loose-radius"}) {
        const auto input = body[key].toObject();
        if (input["origin"] != "stated" || !input["value"].isDouble()) return {};
    }
    QStringList labels{"Stated material"};
    struct Field { QString key, unit, label; };
    for (const auto& field : {Field{"bodies.loose-depth","m","depth"},
                              Field{"bodies.slope-excess","m/s2","excess acceleration"},
                              Field{"bodies.loose-active","1","onset"}}) {
        const auto fact = point[field.key].toObject();
        QString value;
        if (!point.contains(field.key)) value = "missing";
        else if (unavailable(fact)) value = fact["status"].toString();
        else {
            const double v = fact["value"].toDouble(-1);
            const bool flag = field.key == "bodies.loose-active";
            if (fact["status"] != "available" || fact["unit"] != field.unit || !std::isfinite(v) ||
                v < 0 || (flag && v != 0 && v != 1))
                return "Invalid landscape estimate or unit for " + field.key + ".";
            value = flag ? (v == 1 ? "possible" : "not indicated") : reading(fact);
        }
        labels << field.label + " " + value;
    }
    text += '\n' + labels.join(" · ");
    return {};
}

// The optional land provider ranks projected cover within each stratum.
// A growth shape is a separate estimate. Some members have no passing stage.
QString seasonalCover(const QJsonObject& point) {
    const auto fact = point["life.cover"].toObject();
    if (fact.isEmpty()) return {};
    const auto cover = fact["value"].toArray();
    if (fact["status"] != "available" || fact["unit"] != "1" || cover.size() != 2 ||
        !cover[0].isDouble() || !cover[1].isDouble())
        return "\nSeasonal cover · " + reading(fact);
    const auto members = fact["members"].toArray();
    const auto growth = point["life.growth"].toObject();
    const auto shapes = growth["status"] == "available" ? growth["shapes"].toArray() : QJsonArray{};
    auto text = QString("\nSeasonal estimate · ground %1%   canopy %2%   %3 lineages")
        .arg(100*cover[0].toDouble(),0,'f',1).arg(100*cover[1].toDouble(),0,'f',1).arg(members.size());
    for (const auto layer : {"ground","canopy"}) {
        int count = 0;
        for (const auto item : members) {
            const auto member = item.toObject();
            if (member["stratum"] != layer) continue;
            const auto id = member["id"].toString(), form = member["form"].toString();
            const double share = member["fraction"].toDouble();
            if (id.isEmpty() || form.isEmpty() || !(share > 0 && share <= 1)) continue;
            text += QString("\n%1 %2 · %3 %4%").arg(layer, count ? "secondary" : "dominant", form,
                                                 QString::number(100*share,'g',3));
            for (const auto value : shapes) {
                const auto shape = value.toObject();
                if (shape["id"] == id && shape["form"] == form && shape["stratum"] == layer &&
                    shape["fraction"] == share && shape["heightM"].toDouble() > 0) {
                    text += QString(" · %1 m tall").arg(shape["heightM"].toDouble(),0,'g',3);
                    break;
                }
            }
            text += " · " + id;
            if (++count == 2) break;
        }
    }
    return text;
}
}

QString Line::inspectSite(const QStringList& words, const QJsonObject& clock, QString& said) {
    const auto* target = body(words.value(1));
    if (!target) return "Select a body in this system first.";
    const bool column = words.value(2) == "column";
    const bool zones = column && words.size() == 4 && words[3] == "zones";
    const bool directed = column && !zones && words.size() > 3;
    const auto direction = directed ? Coordinates::read(words.mid(3).join(' '), nullptr, false) : std::optional{Coordinates{}};
    if (!direction)
        return "Use site BODY column [LAT LON | zones] for the atmospheric reference.";
    if (!column && target->data["ground"].toObject()["value"] != "yes")
        return target->id + " has no known ground for a site inspection. Try site " + target->id + " column.";
    const auto within = words.indexOf("within",2);
    const bool landscape = words.last() == "landscape";
    if (landscape && within < 0) return "Landscape requires a positive radius. Use within METRES [filter METRES] landscape.";
    const auto at = column ? std::nullopt : Coordinates::read(words.mid(2,within < 0 ? -1 : within - 2).join(' '));
    if (!column && (!at || at->orbit)) return "Use site BODY column or site BODY LAT LON, optionally followed by within METRES [filter METRES] [landscape].";
    double radius = 0, filter = 2;
    if (within >= 0) {
        auto tail = words.mid(within + 1);
        if (landscape) tail.removeLast();
        if (tail.size() == 3 && tail[1] == "filter") filter = tail[2].toDouble();
        else if (tail.size() != 1) return "Use within METRES [filter METRES] [landscape].";
        radius = tail.first().toDouble();
        if (!std::isfinite(radius) || radius <= 0 || !std::isfinite(filter) || filter <= 0)
            return "Radius and filter must be positive finite distances in metres.";
    }
    if (!sample || !clock["seconds"].isDouble()) return "Site sampling requires a point provider and session clock.";

    // The browser can be in a different system from Ray. Use the resolved
    // rows of this job, including edits, without the UI neighborhood metadata.
    const QJsonObject anchor = column ? QJsonObject{} : QJsonObject{{"id","site.point"}, {"kind","scene"}, {"asset","survey/reference"},
                             {"parent",target->id}, {"latitude",at->latitude}, {"longitude",at->longitude}, {"height",0}};
    QByteArray input;
    const auto append = [&](const QJsonObject& row) { input += QJsonDocument(row).toJson(QJsonDocument::Compact) + '\n'; };
    for (const auto row : about) append(row.toObject());
    for (const auto& item : bodies) append(item.data);
    const auto& home = state.home ? *state.home : state;
    const auto reality = session_storage::sourceId(home.file, home.seed, systemParts);
    const auto revision = session_storage::digest(input);
    if (!column) append(anchor);
    const auto frame = column ? target->id : anchor["id"].toString();
    const double seconds = clock["seconds"].toDouble();
    // Discover sources in the physical sample. An older sampler can still
    // resolve the explicit targets named in a multi-light preview.
    const auto schema = column ? QJsonObject{} : sampleSchema(sample);
    const auto extensions = schema["extensions"].toArray();
    const bool discover = !radius && !named(extensions, "bodies.sample.irradiance").isEmpty();
    QStringList requested{target->id};
    const auto lights = illumination[target->id].toArray();
    if (!column && !radius && !discover && lights.size() > 1) {
        for (const auto& light : lights) {
            const auto id = light.toObject()["id"].toString();
            if (body(id) && !requested.contains(id)) requested << id;
        }
    }
    // The body-frame vector encodes only a radial direction. No surface,
    // local ground height or geographic anchor is needed on a gas envelope.
    QJsonArray metres{0,0,0};
    if (directed) {
        const double lat = direction->latitude * std::numbers::pi / 180;
        const double lon = direction->longitude * std::numbers::pi / 180;
        metres = {std::sin(lon)*std::cos(lat), std::sin(lat), std::cos(lon)*std::cos(lat)};
    }
    QStringList arguments{frame};
    for (const auto& value : metres) arguments << QString::number(value.toDouble(),'g',17);
    arguments << QStringList{QString::number(seconds,'g',17),
                          QString::number(radius,'g',17), "--reality=" + reality, "--revision=" + revision};
    if (discover) arguments << "--sources=irradiance";
    if (landscape) arguments.prepend("--with=landscape");
    if (zones) arguments.prepend("--with=regional-ice");
    if (radius) arguments << "--resolution=" + QString::number(filter,'g',17);
    const auto reply = sample(arguments + requested,input);
    if (reply.code) {
        const auto error = QString::fromUtf8(reply.error).trimmed().left(400);
        if (landscape && (error.contains("--with") || error.startsWith("sample [")))
            return "Use a sample provider that supports --with=landscape. " + error;
        if (zones && (error.contains("--with") || error.contains("sample profile") || error.startsWith("sample [")))
            return "Use a sample provider that supports --with=regional-ice. " + error;
        if (error.contains("--reality") || error.contains("--revision") || error.contains("--resolution"))
            return "Use a sample provider that supports --reality, --revision and --resolution. " + error;
        return "Cannot inspect this site. " + error;
    }

    auto result = QJsonDocument::fromJson(reply.out).object();
    auto targets = result["targets"].toArray();
    if (result["reality"] != reality || result["revision"] != revision)
        return "The provider did not confirm this catalogue. Check sample support for --reality and --revision.";
    if (result["frame"] != frame || (!column && result["parent"] != target->id) ||
        result["seconds"] != seconds || result["radius"] != radius || result["metres"].toArray() != metres ||
        (radius ? result["resolutionM"] != filter : !result["resolutionM"].isNull()) ||
        targets.size() != requested.size())
        return "The provider did not confirm the requested site, time, radius and filter.";
    if (column) {
        const auto record = targets.first().toObject();
        if (record["id"] != target->id || result.contains("anchor"))
            return "The provider did not confirm the atmospheric host.";
        QJsonObject fields;
        QString text;
        if (auto error = columnDescription(record, *direction, directed, fields, text); !error.isEmpty()) return error;
        if (zones) {
            const QString key = "bodies.column-regional-ice";
            if (!record.contains(key))
                return "The sample provider omitted " + key + ". Try a planet with support for --with=regional-ice.";
            const auto fact = record[key].toObject();
            const auto label = regionalIceDescription(fact);
            if (!fact["unit"].isString() || fact["unit"] != "" || label.isEmpty())
                return "Invalid atmospheric observation or unit for " + key + ".";
            fields[key] = fact;
            text += "\nRegional ice · " + label;
        }
        if (directed)
            result["direction"] = QJsonObject{{"latitudeDeg",direction->latitude},{"longitudeDeg",direction->longitude}};
        QJsonObject envelope;
        if (auto error = envelopeDescription(record, envelope, text); !error.isEmpty()) return error;
        result.remove("envelope");
        if (!envelope.isEmpty()) result["envelope"] = envelope;
        result["fields"] = fields;
        result.remove("targets");
        result["system"] = QFileInfo(state.seed).fileName();
        result["host"] = state.nearby.isEmpty() ? QString("home") : state.nearby;
        answer.summary = QString("%1 / %2 / %3 · Atmospheric reference · %4 s")
            .arg(result["host"].toString(), result["system"].toString(), frame).arg(seconds);
        answer.details["column"] = result;
        answer.details["text"] = text;
        answer.open = true;
        said = answer.summary + '\n' + text;
        return {};
    }
    // The same scene ID and catalogue revision can describe another selection.
    // Validate the origin before attaching this sample to a map or tool snapshot.
    const auto origin = result.value("anchor").toObject();
    const bool confirmed = result.contains("anchor");
    if ((confirmed || !named(extensions, "bodies.sample.geographic-anchor").isEmpty()) &&
        (origin["latitudeDeg"] != anchor["latitude"] || origin["longitudeDeg"] != anchor["longitude"] ||
         origin["heightM"] != anchor["height"]))
        return "The sample provider did not confirm the selected geographic anchor.";
    for (qsizetype i = 0; i < targets.size(); ++i)
        if (targets[i].toObject()["id"] != requested[i]) return "The point provider returned a different target.";
    const auto point = targets.takeAt(0).toObject();
    QString terrain;
    if (landscape) {
        if (const auto why = landscapeDescription(point,terrain); !why.isEmpty()) return why;
        if (const auto why = regolithDescription(point,terrain); !why.isEmpty()) return why;
        if (const auto why = mobilityDescription(point,target->data,terrain); !why.isEmpty()) return why;
    }
    result["targets"] = QJsonArray{point};
    if (discover) {
        if (!result["sources"].isArray()) return "The point provider omitted the requested illumination sources.";
        targets = result.take("sources").toArray();
        QSet<QString> ids;
        for (const auto item : targets) {
            const auto row = item.toObject();
            const auto id = row["id"].toString();
            if (id.isEmpty() || !body(id) || ids.contains(id) || !validFlux(row["bodies.irradiance"].toObject()))
                return "The point provider returned an unknown or duplicate source, or invalid irradiance.";
            ids.insert(id);
        }
    }
    // A point-only sampler may still have useful graph facts. Do not export
    // an incidental point as measured coverage of the requested footprint.
    const QString key = radius ? "ray.terrain.wet-share" : "ray.terrain.sea-covered";
    if (const auto why = checkShoreline(point,schema,key); !why.isEmpty()) return why;
    const auto survey = point[key].toObject();
    if (survey["status"] != "available") result.remove("shoreline");
    const auto evidence = result.value("shoreline").toObject();
    if (!evidence.isEmpty() && (evidence["body"] != target->id || evidence["seconds"] != seconds ||
        evidence["latitudeDeg"] != at->latitude || evidence["longitudeDeg"] != at->longitude ||
        evidence["radiusM"] != radius))
        return "The shoreline evidence belongs to another site, time or radius.";
    if (!radius && survey["status"] == "available" &&
        (!evidence["seaCovered"].isBool() || survey["value"] != int(evidence["seaCovered"].toBool()) ||
         !(survey["resolutionM"].toDouble() > 0) || evidence["cellM"] != survey["resolutionM"]))
        return "The shoreline point disagrees with its coverage or terrain filter.";

    QJsonObject properties;
    for (auto key : {"ground","air","pressure","water","biosphere","biosphere-reason","sea","sea-of","sea-phase","sea-density","sea-solid-density","sea-index","sea-tension","sea-rms-slope"})
        if (target->data.contains(key)) properties[key] = target->data[key];
    const auto host = state.nearby.isEmpty() ? QString("home") : state.nearby;
    const auto system = QFileInfo(state.seed).fileName();
    QJsonObject site{{"system",system}, {"host",host}, {"body",target->id}, {"clock",clock},
                     {"frame",anchor}, {"sample",result}, {"properties",properties}};
    site["anchorStatus"] = confirmed ? "confirmed" : "unconfirmed";
    if (state.catalogue) site["catalogue"] = QString::number(*state.catalogue);
    if (!systemParts.isEmpty()) site["systemParts"] = QJsonArray::fromStringList(systemParts);
    if (discover || !targets.isEmpty()) site["sources"] = targets;
    // Keep site and body distinct in the common CLI and Session reply.
    answer.summary = host + " / " + system + " / " + target->id + "   " + at->text() + "   "
                   + QString::number(seconds) + " s";
    if (!confirmed) answer.summary += "   Provider did not confirm the geographic anchor.";
    QString local;
    if (radius) {
        if (const auto why = footprint(survey, evidence, radius, filter, local);
            !why.isEmpty()) return why;
        answer.summary += QString("   %1 m radius").arg(radius);
    } else {
        local = pointDescription(point, evidence);
        // Gravity is a point observation. Keep the complete east/up/south
        // vector and its metadata in the structured response.
        auto gravity = point["bodies.gravity"].toObject();
        if (const auto vector = gravity["value"].toArray(); vector.size() == 3)
            gravity["value"] = vector[1];
        answer.summary += "   Gravity along local up · " + reading(gravity);
    }
    QString whole = "Whole body · sea fraction " + reading(properties["sea"].toObject());
    if ((radius || point["bodies.sea-covered"].toObject()["value"] != 1) && properties["sea-phase"].toObject()["value"].isString())
        whole += "   Reference phase " + reading(properties["sea-phase"].toObject());
    whole += "   Pressure " + reading(properties["pressure"].toObject());
    for (const auto& source : targets) {
        const auto row = source.toObject();
        whole += "\nIrradiance from " + row["id"].toString() + " · " + reading(row["bodies.irradiance"].toObject());
    }
    const auto cell = mapCell ? mapCell(data(), target->id, at->latitude, at->longitude)
                              : QJsonObject{{"status","missing"}, {"none","No map provider is configured."}};
    site["mapCell"] = cell;
    const auto map = cell["status"] == "available"
        ? QString("Map at centre only · %1 · %2 %3").arg(cell["layer"].toString(), cell["letters"].toString(), cell["words"].toString())
        : "Map unavailable · " + cell["none"].toString();
    if (landscape) whole += '\n' + terrain;
    if (radius) whole += seasonalCover(point);
    answer.details["site"] = site;
    answer.open = true;
    answer.details["text"] = local + "   " + map + '\n' + whole;
    said = answer.summary + '\n' + answer.details["text"].toString();
    return {};
}
