#pragma once
#include <QColor>
#include <QJsonObject>
#include <QPointF>
#include <optional>
#include <vector>

namespace globe {
struct Line { QString left, right; std::vector<QPointF> points; };
struct Region { QString letters, words; double share = 0; std::optional<double> warmth; QColor color; }; // warmth: from -1, the coldest there is, to 1. The sea has none

QColor regionColor(bool dark, const Region& region);

// What the program regions of splativerse/bodies says about a body.
struct Surface {
    std::vector<Line> coasts, borders, snow;
    std::vector<Region> regions;
    QStringList says;
    QString layer;
    bool known() const { return !regions.empty(); }
    static QJsonObject displayLayer(const QJsonObject& source);
    static Surface read(const QJsonObject& o, bool fine);
    QJsonObject raster(bool dark) const;
    QJsonObject mapCell(QPointF place) const;
    const Region* at(QPointF place) const; // nullptr if nothing is known there
    static constexpr int wide = 720, high = 360;
    std::vector<short> cells; // which region, by half degrees from the south pole up and from -180 on
};

} // namespace globe
