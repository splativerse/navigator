#include "globe.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <cmath>
#include <utility>

namespace globe {
namespace {
constexpr double pi = 3.14159265358979323846, degree = pi / 180;
// B. Savric, T. Patterson and B. Jenny, The Equal Earth map projection, 2018.
constexpr double a1 = 1.340264, a2 = -.081106, a3 = .000893, a4 = .003796;
double rise(double t) { const double s = t * t, p = s * s * s; return t * (a1 + a2 * s + p * (a3 + a4 * s)); }
double slope(double t) { const double s = t * t, p = s * s * s; return a1 + 3 * a2 * s + p * (7 * a3 + 9 * a4 * s); }
const double root = std::sqrt(3.), half = 2 * root * pi / (3 * a1); // half the width at the equator
double around(double east) { return std::remainder(east, 360.); }
} // namespace

// Four separate strokes keep the exact feature under the centre visible.
void crosshair(QPainter& g, QPointF at, QColor page, QColor ink, double line, double reach) {
    g.save();
    g.translate(at);
    g.setRenderHint(QPainter::Antialiasing, false);
    for (const auto& pen : {QPen(page, 3*line), QPen(ink, line)}) {
        g.setPen(pen);
        for (const auto axis : {QPointF(1,0), QPointF(0,1)})
            for (const double sign : {-1., 1.})
                g.drawLine(axis*(sign*3*line), axis*(sign*reach));
    }
    g.restore();
}

QPointF flat(QPointF place, double middle) {
    const double t = std::asin(root / 2 * std::sin(place.y() * degree));
    return {2 * root * around(place.x() - middle) * degree * std::cos(t) / (3 * slope(t)) / half, rise(t) / half};
}

std::optional<QPointF> unflat(QPointF at, double middle) {
    if (std::abs(at.y()) > height) return {};
    double t = at.y() * half / a1;
    for (int k = 0; k < 8; ++k) t -= (rise(t) - at.y() * half) / slope(t);
    const double north = std::asin(std::clamp(2 * std::sin(t) / root, -1., 1.)) / degree, east = at.x() * half * 3 * slope(t) / (2 * root * std::cos(t)) / degree;
    if (std::abs(east) > 180) return {};
    return QPointF(around(east + middle), north);
}

std::array<double, 3> View::seen(QPointF p) const {
    const double e = (p.x() - at.x()) * degree, n = p.y() * degree, m = at.y() * degree, l = lean * degree;
    const double x = std::cos(n) * std::sin(e), y = std::cos(m) * std::sin(n) - std::sin(m) * std::cos(n) * std::cos(e);
    return {x * std::cos(l) + y * std::sin(l), y * std::cos(l) - x * std::sin(l), std::sin(m) * std::sin(n) + std::cos(m) * std::cos(n) * std::cos(e)};
}

std::optional<QPointF> View::place(QPointF p) const {
    const double r = p.x() * p.x() + p.y() * p.y(), l = lean * degree, m = at.y() * degree;
    if (r > 1) return {};
    const double x = p.x() * std::cos(l) - p.y() * std::sin(l), y = p.y() * std::cos(l) + p.x() * std::sin(l), z = std::sqrt(1 - r);
    return QPointF(around(at.x() + std::atan2(x, z * std::cos(m) - y * std::sin(m)) / degree), std::asin(std::clamp(y * std::cos(m) + z * std::sin(m), -1., 1.)) / degree);
}

void View::turn(QPointF from, QPointF to) {
    // Roll the entire frame along the shortest arc under the hand. Beyond
    // the limb keep turning at one radian per additional radius of travel.
    using V = std::array<double,3>;
    const auto lift = [](QPointF p) -> V {
        const double r = std::hypot(p.x(),p.y());
        if (r <= 1) return {p.x(),p.y(),std::sqrt(1-r*r)};
        const double scale = std::cos(r-1)/r;
        return {scale*p.x(),scale*p.y(),-std::sin(r-1)};
    };
    const auto cross = [](V a, V b) -> V {
        return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
    };
    const auto a = lift(from), b = lift(to), axis = cross(a,b);
    const double d = 1+a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
    if (d < 1e-8) {
        const auto mid = (from+to)*.5;
        turn(from,mid);
        return turn(mid,to);
    }
    const auto rotate = [&](V v) {
        const auto s = cross(axis,v), t = cross(axis,s);
        for (int j=0; j<3; ++j) v[j] += s[j]+t[j]/d;
        return v;
    };
    // Recover the centre from the rotated axes and the roll from local
    // east. At a pole longitude is arbitrary, so keep the last meridian.
    const auto x = rotate(seen({90,0})), y = rotate(seen({0,90})), z = rotate(seen({0,0}));
    const double h = std::hypot(x[2],z[2]);
    const double lon = h < 1e-12 ? at.x()*degree : std::atan2(x[2],z[2]);
    at = {lon/degree,std::atan2(y[2],h)/degree};
    const auto east = [&](int j) { return x[j]*std::cos(lon)-z[j]*std::sin(lon); };
    lean = std::atan2(-east(1),east(0))/degree;
}

QString written(QPointF p) {
    const auto one = [](double v, char plus, char minus) { return QString::number(std::abs(v), 'f', 1) + " " + (v < 0 ? minus : plus); };
    return one(p.y(), 'N', 'S') + ", " + one(p.x(), 'E', 'W');
}

// ---- Drawing

namespace {
QColor mixed(const QColor& a, const QColor& b, double part) {
    const auto one = [part](int x, int y) { return int(std::lround(x + part * (y - x))); };
    return QColor(one(a.red(), b.red()), one(a.green(), b.green()), one(a.blue(), b.blue()));
}

// Both projections look up the same geographic sample. Stripes are one
// physical pixel wide in each image, regardless of the tilt of the globe.
struct SurfacePaint {
    const Globe& globe;
    const Colors& colors;
    QRgb plain;
    int gap;
    std::vector<QRgb> palette;

    SurfacePaint(const Globe& globe, const Colors& c, QRgb plain, double fine)
        : globe(globe), colors(c), plain(plain), gap(std::max(4,int(std::round(7*fine)))) {
        for (const auto& r : globe.surface.regions) palette.push_back(globe.paint(c, r).rgb());
    }

    QRgb pixel(QPointF place, int x, int y) const {
        const auto& surface = globe.surface;
        const auto* region = surface.at(place);
        auto color = region ? palette[size_t(region - surface.regions.data())] : plain;
        for (size_t i = 0; i < globe.stars.size(); ++i) {
            // Opposite slopes distinguish a pair of stars.
            const int rise = (i%2 ? -1 : 1)*(1+int(i/2));
            if ((x + rise*y + int(i)) % gap == 0 && globe.stars[i].below(place)) {
                // The dark theme's text is nearly invisible on bright ice.
                const auto base = QColor::fromRgb(color);
                const auto contrast = [&](const QColor& a) { return std::abs(a.lightness() - base.lightness()); };
                color = mixed(base, contrast(colors.ink) >= contrast(colors.page) ? colors.ink : colors.page, .42).rgb();
            }
        }
        return color;
    }
};

// The lines of latitude and longitude, at steps that leave room between them.
int stepFor(double radius) {
    for (const int s : {1, 2, 5, 10, 15})
        if (radius * s * degree >= 34) return s;
    return 30;
}
std::vector<std::vector<QPointF>> parallels(int step) {
    std::vector<std::vector<QPointF>> out;
    for (int north = -90 + step; north < 90; north += step) {
        out.emplace_back();
        for (int e = -180; e <= 180; e += 3) out.back().push_back({double(e), double(north)});
    }
    return out;
}
std::vector<std::vector<QPointF>> grid(int step, bool bands) { // bands take the place of the circles of latitude
    auto out = bands ? std::vector<std::vector<QPointF>>() : parallels(step);
    for (int east = -180; east < 180; east += step) {
        out.emplace_back();
        // Near the poles only each 90 degrees go on, or they run together.
        const int most = east % 90 ? 90 - std::max(step, 10) : 90;
        for (int n = -most; n <= most; n += 2) out.back().push_back({double(east), double(n)});
    }
    return out;
}
} // namespace

QColor Globe::tint(const Colors& c, const Region* r) const {
    const bool dark = c.page.lightness() < 128;
    if (!r) return mixed(c.page, c.body, dark ? .2 : .14);
    return regionColor(dark,*r);
}

std::optional<QPointF> Globe::onBall(QPointF p, QPointF middle, double radius) const { return view.place({(p.x() - middle.x()) / radius, (middle.y() - p.y()) / radius}); }
std::optional<QPointF> Globe::onMap(QPointF p, const QRectF& in) const {
    const double wide = in.width() / 2;
    return unflat({(p.x() - in.center().x()) / wide, (in.center().y() - p.y()) / wide});
}

std::optional<std::pair<const Ring*, double>> Globe::onRing(QPointF p, QPointF middle, double radius) const {
    const double x = (p.x() - middle.x()) / radius, y = (middle.y() - p.y()) / radius;
    const auto north = view.seen({0, 90});
    if (std::abs(north[2]) < 1e-3) return {}; // from the side it is a line
    const double z = -(north[0] * x + north[1] * y) / north[2], far = std::sqrt(x * x + y * y + z * z), flat = x * x + y * y;
    if (flat < 1 && z < std::sqrt(1 - flat)) return {};
    for (const auto& r : rings)
        if (far >= r.inner && far <= r.outer) return std::pair{&r, far};
    return {};
}

void Globe::half(QPainter& g, const Colors& c, QPointF middle, double radius, double line, bool front) const {
    const auto to = [&](const std::array<double, 3>& p, double size) { return middle + QPointF(p[0], -p[1]) * size * radius; };
    const auto north = view.seen({0, 90});
    for (const double end : {1., -1.}) {
        const double long_ = std::hypot(north[0], north[1]);
        if ((north[2] * end >= 0) != front || long_ < .05) continue;
        const QPointF up = QPointF(north[0], -north[1]) / long_ * end, along(-up.y(), up.x()), from = middle + up * radius * long_;
        g.setPen(QPen(c.ink, line)), g.drawLine(from, from + up * (end > 0 ? 22 : 12) * line);
        if (end < 0 || !turns) continue;
        const QPointF at = from + up * 16 * line;
        g.drawLine(at - along * 7 * line, at + along * 8 * line);
        g.drawPolyline(QPolygonF{at + along * 5 * line + up * 3 * line, at + along * 8 * line, at + along * 5 * line - up * 3 * line});
    }
    for (const auto& r : rings) {
        const auto arc = [&](double size) {
            QPolygonF out;
            for (int e = -90; e <= 90; e += 3) out << to(view.seen({view.at.x() + e + (front ? 0 : 180), 0}), size);
            return out;
        };
        QPolygonF all = arc(r.outer), inside = arc(r.inner);
        std::reverse(inside.begin(), inside.end());
        g.setPen(Qt::NoPen), g.setBrush(mixed(c.page, r.color, c.page.lightness() < 128 ? .3 : .2)), g.drawPolygon(all + inside), g.setBrush(Qt::NoBrush);
        const int parts = std::max(1, int((r.outer - r.inner) * radius / (6 * line)));
        for (int k = 0; k <= parts; ++k) {
            g.setPen(QPen(k % parts ? mixed(c.page, r.color, .6) : r.color, line));
            g.drawPolyline(arc(r.inner + (r.outer - r.inner) * k / parts));
        }
    }
}

void Globe::draw(QPainter& g, const Colors& c, QPointF middle, double radius, double line, bool smooth) {
    g.save();
    g.setRenderHint(QPainter::Antialiasing, smooth);
    half(g, c, middle, radius, line, false);
    const double fine = g.device()->devicePixelRatioF();
    const int side = int(std::ceil(2 * radius * fine));
    QImage ball(side, side, QImage::Format_ARGB32_Premultiplied);
    const SurfacePaint paint(*this, c, tint(c, nullptr).rgb(), fine);
    const bool uniform = surface.cells.empty() && stars.empty();
    for (int y = 0; y < side; ++y) {
        auto* row = reinterpret_cast<QRgb*>(ball.scanLine(y));
        for (int x = 0; x < side; ++x) {
            const QPointF p((x + .5) * 2 / side - 1, 1 - (y + .5) * 2 / side);
            if (p.x() * p.x() + p.y() * p.y() > 1) { row[x] = 0; continue; }
            row[x] = uniform ? paint.plain : paint.pixel(*view.place(p), x, y);
        }
    }
    ball.setDevicePixelRatio(fine);
    g.drawImage(middle - QPointF(radius, radius), ball);
    // Only the part of a line before the edge of the ball shows.
    const auto path = [&](const std::vector<QPointF>& points) {
        QPolygonF run;
        std::array<double, 3> last{};
        const auto put = [&](double x, double y) { run << middle + QPointF(x, -y) * radius; };
        const auto done = [&] { if (run.size() > 1) g.drawPolyline(run); run.clear(); };
        for (size_t k = 0; k < points.size(); ++k) {
            const auto now = view.seen(points[k]);
            if (k && (now[2] >= 0) != (last[2] >= 0)) {
                const double t = last[2] / (last[2] - now[2]), x = last[0] + t * (now[0] - last[0]), y = last[1] + t * (now[1] - last[1]), r = std::max(1e-9, std::hypot(x, y));
                put(x / r, y / r);
                if (now[2] < 0) done();
            }
            if (now[2] >= 0) put(now[0], now[1]);
            last = now;
        }
        done();
    };
    g.setBrush(Qt::NoBrush);
    if (bands) {
        g.setPen(QPen(mixed(c.page, c.body, .85), line));
        for (const auto& l : parallels(15)) path(l);
    }
    const auto lines = grid(stepFor(radius), bands);
    g.setPen(QPen(mixed(c.page, c.thin, bands ? .35 : .45), line));
    for (const auto& l : lines) path(l);
    g.setPen(QPen(mixed(tint(c, nullptr), QColor("#58b4ff"), .9), line));
    for (const auto& l : surface.snow) path(l.points);
    g.setPen(QPen(c.thin, line));
    for (const auto& l : surface.borders) path(l.points);
    g.setPen(QPen(c.ink, line));
    for (const auto& l : surface.coasts) path(l.points);
    g.setPen(QPen(c.body, line)), g.drawEllipse(middle, radius, radius);
    if (air) g.drawEllipse(middle, radius + 4 * line, radius + 4 * line);
    if (locked) {
        const QPointF tip = middle - QPointF(radius + 12 * line, 0);
        g.setPen(Qt::NoPen), g.setBrush(c.ink), g.drawPolygon(QPolygonF{tip, tip + QPointF(5, -5) * line, tip + QPointF(5, 5) * line}), g.setBrush(Qt::NoBrush);
    }
    half(g, c, middle, radius, line, true);
    if (pointed)
        if (const auto p = view.seen(*pointed); p[2] >= 0) {
            const auto at = middle + QPointF(p[0], -p[1]) * radius;
            crosshair(g, at, c.page, c.accent, line, 7*line);
        }
    g.restore();
}

bool Globe::Light::below(QPointF p) const {
    const double lon = p.x()*degree, lat = p.y()*degree;
    return std::cos(lat)*(x*std::sin(lon) + z*std::cos(lon)) + y*std::sin(lat) < -1e-12;
}

void Globe::illumination(const QJsonArray& sources) {
    const auto key = QJsonDocument(sources).toJson(QJsonDocument::Compact);
    if (key == sourcesKey) return;
    sourcesKey = key;
    made.clear();
    stars.clear();
    for (const auto& source : sources) {
        const auto o = source.toObject();
        const auto d = o["toward"].toArray();
        if (d.size() == 3 && d[0].isDouble() && d[1].isDouble() && d[2].isDouble())
            stars.push_back({o["id"].toString(),d[0].toDouble(),d[1].toDouble(),d[2].toDouble()});
    }
}

void Globe::map(QPainter& g, const Colors& c, const QRectF& in, double line, bool smooth) {
    g.save();
    g.setRenderHint(QPainter::Antialiasing, smooth);
    const double wide = in.width() / 2;
    const auto to = [&](QPointF p) { return in.center() + QPointF(p.x(), -p.y()) * wide; };
    QPolygonF edge;
    for (int n = -90; n <= 90; n += 2) edge << to(flat({179.9999, double(n)}));
    for (int n = 90; n >= -90; n -= 2) edge << to(flat({-179.9999, double(n)}));
    const double fine = g.device()->devicePixelRatioF();
    const auto key = QString("%1 %2 %3 %4 %5 %6").arg(in.width()).arg(fine).arg(c.page.name(), c.body.name()).arg(quintptr(surface.cells.data())).arg(line);
    if (std::exchange(made, key) != key) { // the colors below the lines
    QImage all(int(std::ceil(in.width() * fine)), int(std::ceil(in.width() * height * fine)), QImage::Format_ARGB32_Premultiplied);
    const SurfacePaint paint(*this, c, tint(c, nullptr).rgb(), fine);
    for (int y = 0; y < all.height(); ++y) {
        auto* row = reinterpret_cast<QRgb*>(all.scanLine(y));
        for (int x = 0; x < all.width(); ++x) {
            const auto p = unflat({(x + .5) * 2 / all.width() - 1, height * (1 - (y + .5) * 2 / all.height())});
            row[x] = p ? paint.pixel(*p, x, y) : 0;
        }
    }
    all.setDevicePixelRatio(fine), atlas = all;
    }
    g.drawImage(in.center() - QPointF(wide, wide * height), atlas);
    const auto path = [&](const std::vector<QPointF>& points) {
        QPolygonF run;
        for (size_t k = 0; k < points.size(); ++k) {
            // A point at 180 degrees lies on both sides of the map: on that of its neighbor.
            const double beside = points[k ? k - 1 : std::min<size_t>(1, points.size() - 1)].x();
            const QPointF p(std::abs(points[k].x()) > 179.9999 ? std::copysign(179.9999, beside) : points[k].x(), points[k].y());
            run << to(flat(p));
        }
        g.drawPolyline(run);
    };
    g.setBrush(Qt::NoBrush);
    g.setPen(QPen(mixed(c.page, c.thin, .45), line));
    for (const auto& l : grid(30, bands)) path(l);
    if (bands) {
        g.setPen(QPen(mixed(c.page, c.body, .85), line));
        for (const auto& l : parallels(15)) path(l);
    }
    g.setPen(QPen(mixed(tint(c, nullptr), QColor("#58b4ff"), .9), line));
    for (const auto& l : surface.snow) path(l.points);
    g.setPen(QPen(c.thin, line));
    for (const auto& l : surface.borders) path(l.points);
    g.setPen(QPen(c.ink, line));
    for (const auto& l : surface.coasts) path(l.points);
    g.setPen(QPen(c.body, line)), g.drawPolygon(edge);
    // What the ball shows ends at this line.
    g.setPen(QPen(c.accent, line));
    QPolygonF run;
    QPointF last;
    for (int k = 0; k <= 360; ++k) {
        const auto p = view.place(QPointF(std::cos(k * degree), std::sin(k * degree)) * .99999);
        if (k && std::abs(p->x() - last.x()) > 90 && std::abs(p->y()) < 89) g.drawPolyline(run), run.clear();
        run << to(flat(*p)), last = *p;
    }
    g.drawPolyline(run);
    if (pointed) crosshair(g, to(flat(*pointed)), c.page, c.ink, line, 7*line);
    g.restore();
}
} // namespace globe
