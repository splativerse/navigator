#include "spatial_frame.h"
#include <algorithm>

namespace orbits {
Vec View::toward() const { return {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)}; }
Vec View::right() const { return {std::cos(yaw), 0, -std::sin(yaw)}; }
Vec View::up() const { return {-std::sin(pitch) * std::sin(yaw), std::cos(pitch), -std::sin(pitch) * std::cos(yaw)}; }

// With perspective the eye looks at a body beside the middle from another side.
View View::from(const Vec& p) const {
    if (depth <= 0) return *this;
    const auto way = toward() * (height / scale / (2 * std::tan(pi / 9)) / depth) - (p - target);
    View one = *this;
    one.yaw = std::atan2(way[0], way[2]), one.pitch = std::asin(way[1] / std::sqrt(dot(way, way)));
    return one;
}

std::optional<QPointF> View::project(const Vec& p) const {
    const auto q = p - target;
    // The eye sees 40 degrees from top to bottom.
    const double far = height / scale / (2 * std::tan(pi / 9)), less = 1 - depth * dot(q, toward()) / far;
    if (less < .05) return {};
    return QPointF(width / 2 + scale * dot(q, right()) / less, (height + above - below) / 2 - scale * dot(q, up()) / less);
}
std::optional<Vec> View::onPlane(QPointF at, double level) const {
    const Vec offset = right() * ((at.x() - width / 2) / scale)
                     + up() * (((height + above - below) / 2 - at.y()) / scale);
    // Invert project along this pixel's ray, including intermediate projections.
    const double k = depth * 2 * std::tan(pi / 9) * scale / height;
    const Vec direction = toward() - offset * k;
    if (std::abs(direction[1]) < 1e-10) return {};
    const double distance = (level - target[1] - offset[1]) / direction[1];
    if (1 - k * distance < .05) return {};
    return target + offset + direction * distance;
}

void Plane::scroll(double turns, double cell, double scale, const Heights& heights) {
    // Keep large grid cells from skipping small inclinations.
    const double step = std::min(cell / 5, 9. / scale);
    move(turns * step, step * .55, heights);
}

void Plane::move(double by, double tolerance, const Heights& heights) {
    // Integrate unsnapped motion so even a fine trackpad scroll can leave a stop.
    requested += by;
    aligned.clear();
    y = requested;
    double best = tolerance;
    for (const auto& [id, height] : heights) {
        const double gap = std::abs(height - requested);
        if (gap > best) continue;
        y = height;
        aligned = id;
        best = gap;
    }
    if (std::abs(requested) <= best && y != 0) y = 0, aligned.clear();
    if (mark) (*mark)[1] = y;
}

void View::spin(double x, double y) { yaw = std::remainder(yaw - x * .008, 2 * pi), pitch = std::clamp(pitch + y * .008, -pi / 2, pi / 2); }
void View::zoom(double by, QPointF at) {
    const double x = at.x() - width / 2, y = (height + above - below) / 2 - at.y(), change = 1 / scale - 1 / (scale * by);
    target = target + right() * (x * change) + up() * (y * change);
    scale *= by;
}
void View::slide(double x, double y) { target = target - right() * (x / scale) + up() * (y / scale); }
void View::push(double x, double y) { target = target - right() * (x / scale) + Vec{-std::sin(yaw), 0, -std::cos(yaw)} * (y / scale); }
} // namespace orbits
