#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <cmath>
#include <optional>

// A camera's XYZ belongs to the projection the adapter actually used.
// Neither the requested body radius nor the footprint radius identifies it.
struct SurfaceDatum {
    QString terrain;
    double referenceRadiusM = 0;
    bool explicitRadius = false;

    bool operator==(const SurfaceDatum&) const = default;

    static std::optional<SurfaceDatum> read(const QJsonObject& scene) {
        const auto data = scene["terrain"].toObject();
        if (!data.contains("referenceRadiusM") && !data.contains("radiusExplicit"))
            return SurfaceDatum{}; // unmapped or legacy scene
        const auto token = scene["ground"].toString();
        if (token.isEmpty() || !data["radiusExplicit"].isBool() ||
            !(data["referenceRadiusM"].toDouble() > 0) ||
            (scene.contains("stand") && scene["stand"].toObject().value("planet") != token))
            return std::nullopt;
        return SurfaceDatum{token, data["referenceRadiusM"].toDouble(), data["radiusExplicit"].toBool()};
    }

    bool matches(const QJsonObject& camera) const {
        if (terrain.isEmpty()) return true;
        const auto reported = camera["terrain"].toObject().value("referenceRadiusM");
        // Older renderers lack radius telemetry on the default projection.
        if ((explicitRadius || !reported.isUndefined()) && reported != referenceRadiusM) return false;
        const auto p = camera["position"].toArray();
        if (camera["frame"] != "world" || camera["cartesian"].toBool() ||
            !camera["address"].toString().startsWith(terrain + '@') ||
            !camera["heightM"].isDouble() || p.size() != 3) return false;
        for (const auto x : p) if (!x.isDouble()) return false;
        const auto distance = std::hypot(p[0].toDouble(), p[1].toDouble(), p[2].toDouble());
        return std::abs(distance - camera["heightM"].toDouble() - referenceRadiusM) < .01;
    }
};
