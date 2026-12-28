#pragma once
#include <QJsonObject>
#include <QStringList>
#include <cmath>
#include <optional>

// One paused simulation instant per session. Authored scene hours are
// distinct from a physical request at zero. Track time stays local to Ray.
struct SessionClock {
    std::optional<double> epoch;
    bool operator==(const SessionClock&) const = default;

    static bool valid(double seconds) { return std::isfinite(seconds) && std::abs(seconds) <= 1e12; }
    QJsonObject json() const {
        QJsonObject out{{"seconds",epoch.value_or(0)}, {"paused",true}};
        if (epoch) out["explicit"] = true;
        return out;
    }
    QString text() const {
        return epoch ? QString::number(*epoch,'g',17) + " s · paused · physical epoch"
                     : QString("0 s · paused · authored lighting");
    }
    QStringList arguments() const {
        return epoch ? QStringList{"--epoch=" + QString::number(*epoch,'g',17)} : QStringList{};
    }
    bool matches(const QJsonObject& sample) const {
        return epoch ? sample["epochSeconds"] == *epoch : !sample.contains("epochSeconds");
    }
};
