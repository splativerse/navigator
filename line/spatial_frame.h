#pragma once
#include <QPointF>
#include <QString>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

// Orbits in space, and an eye that looks at them. Axes as in Ray: x to the right, y up,
// z toward the viewer. The plane of reference is y = 0.
namespace orbits {
constexpr double pi = 3.14159265358979323846;
using Vec = std::array<double, 3>;
inline Vec operator+(const Vec& a, const Vec& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
inline Vec operator-(const Vec& a, const Vec& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline Vec operator*(const Vec& a, double s) { return {a[0] * s, a[1] * s, a[2] * s}; }
inline double dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline Vec cross(const Vec& a, const Vec& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
inline double length(const Vec& a) { return std::sqrt(dot(a, a)); }
inline Vec unit(const Vec& a) { return a * (1 / length(a)); }

struct View {
    double yaw = 0, pitch = 0; // of the eye around the target
    Vec target{};
    double scale = 100;        // pixels for a length of 1 at the target
    double depth = 0;          // 0 without perspective, 1 with it
    double width = 1, height = 1, above = 0, below = 0; // above, below: pixels that are not for the drawing
    Vec right() const, up() const, toward() const;
    std::optional<QPointF> project(const Vec& p) const; // nothing for what lies behind the eye
    std::optional<Vec> onPlane(QPointF at, double level) const;
    View from(const Vec& p) const;                      // how the eye sees a small thing at this place
    void spin(double x, double y);                 // by a move of the mouse in pixels, as all of these
    void zoom(double by, QPointF at);              // what lies at this point of the picture stays there
    void slide(double x, double y);                // in the plane of the picture
    void push(double x, double y);                 // to the side, and away or closer, along the plane of reference
};
// All offsets are relative to the scope origin, in the current display scale.
struct Plane {
    double y = 0, requested = 0;
    std::optional<Vec> mark;
    QString aligned;
    using Heights = std::vector<std::pair<QString, double>>;
    void scroll(double turns, double cell, double scale, const Heights& heights);
    void move(double by, double tolerance, const Heights& heights);
    void reset() { y = requested = 0; aligned.clear(); if (mark) (*mark)[1] = 0; }
};
} // namespace orbits
