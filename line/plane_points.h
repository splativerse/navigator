#pragma once
#include <QPainter>

// A plane contact and the foot of a height line are the same projection.
// Paint after the object symbols so even a zero-length line leaves a point.
namespace orbits {
inline void planePoints(QPainter& g, const QPolygonF& feet, const QColor& ink) {
    if (feet.isEmpty()) return;
    g.save();
    g.setRenderHint(QPainter::Antialiasing, false);
    g.setPen(QPen(ink.lightness() > 128 ? Qt::white : Qt::black, 1));
    g.drawPoints(feet);
    g.restore();
}
}
