#pragma once
#include "session_clock.h"
#include <QJsonArray>

// Optical part of a focused observation. No layer contract, explicit zero
// and a failed observation must have distinct effects on playback.
struct FocusSheet {
    QJsonObject sheet, veil;

    bool requested() const { return !sheet.isEmpty(); }
    bool available(SessionClock clock) const {
        if (!clock.matches(sheet) || sheet["status"] != "available") return false;
        if (sheet.contains("taper")) {
            const double amount = sheet["taper"].toDouble(-1);
            if (!(amount >= 0 && amount <= .75) || sheet["actual"] != "sheet" ||
                sheet["fractions"].toArray().size() != 4 || !sheet["detail"].isObject() ||
                sheet.contains("upperDriftRadPerSec") || sheet.contains("flow") ||
                sheet.contains("taperReason")) return false;
        }
        if (sheet["actual"] == "omitted") return sheet["depth"] == 0.;
        return sheet["actual"] == "sheet" && sheet["depth"].toDouble() > 0 &&
            sheet["phaseRad"].isDouble() && sheet["flow"].isObject() == sheet["flowCoefficients"].isArray();
    }

    // The veil is static in this protocol. A changed overlap needs a rebuild.
    QJsonObject veilOptics() const {
        QJsonObject out;
        for (auto k : {"actual","status","innerRatio","outerRatio","depth","albedo"}) out[k] = veil[k];
        return out;
    }
    QJsonObject update() const {
        if (!requested()) return {};
        if (sheet["actual"] == "omitted") return {{"sheet",QJsonValue::Null}};
        QJsonObject optics;
        for (auto k : {"picture","width","height","rgbaSha256","precision","radiusRatio","depth",
                       "albedo","thicknessRatio","driftRadPerSec","upperDriftRadPerSec","fractions","taper"})
            optics[k] = sheet[k];
        if (sheet.contains("detail")) {
            QJsonObject tile;
            const auto detail = sheet["detail"].toObject();
            for (auto k : {"picture","width","height","rgbaSha256","repeats"}) tile[k] = detail[k];
            optics["detail"] = tile;
        }
        optics["flow"] = sheet["flowCoefficients"];
        return {{"sheet",optics}};
    }

    // Ray normalizes profile weights, and the provider may round a phase
    // differently. Keep map identity, presence and dimensions exact.
    static bool sameNumbers(QJsonValue a, QJsonValue b) {
        if (a == b) return true;
        if (a.isDouble() && b.isDouble()) return std::abs(a.toDouble()-b.toDouble()) <= 1e-12;
        if (a.isArray() && b.isArray()) {
            auto x = a.toArray(), y = b.toArray();
            if (x.size() != y.size()) return false;
            for (qsizetype i = 0; i < x.size(); ++i)
                if (!sameNumbers(x[i],y[i])) return false;
            return true;
        }
        return false;
    }

    bool matches(const QJsonObject& view) const {
        if (!requested()) return true;
        const auto distant = view["distant"].toObject();
        if (!distant["focusId"].isString() || view["epochSeconds"] != sheet["epochSeconds"]) return false;
        for (auto entry : distant["spheres"].toArray()) {
            const auto body = entry.toObject();
            if (body["id"] != distant["focusId"]) continue;
            if (sheet["actual"] == "omitted") return !body.contains("sheet");
            const auto shown = body["sheet"].toObject();
            if (shown["status"] != "loaded") return false;
            for (auto k : {"width","height","rgbaSha256","precision","flow","taper"})
                if (shown[k] != sheet[k]) return false;
            for (auto k : {"radiusRatio","depth","albedo",
                           "thicknessRatio","driftRadPerSec","upperDriftRadPerSec","fractions",
                           "phaseRad","upperPhaseRad"})
                if (!sameNumbers(shown[k],sheet[k])) return false;
            if (shown.contains("detail") != sheet.contains("detail")) return false;
            if (sheet.contains("detail")) {
                const auto tile = shown["detail"].toObject(), expected = sheet["detail"].toObject();
                if (tile["status"] != "loaded") return false;
                for (auto k : {"width","height","rgbaSha256","repeats"})
                    if (tile[k] != expected[k]) return false;
            }
            return true;
        }
        return false;
    }
};
