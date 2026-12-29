#include "orbits.h"
#include "plane_points.h"
#include "card.h"
#include "scope.h"
#include <QContextMenuEvent>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLineF>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSet>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace orbits {
const std::array<Side, 7> sides{{{"front", 0, 0}, {"back", pi, 0}, {"left", -pi / 2, 0}, {"right", pi / 2, 0}, {"top", 0, pi / 2}, {"bottom", 0, -pi / 2}, {"slanted", -pi / 6, pi / 6}}};

std::vector<Vec> around(const Vec& axis, double radius, double up, int pieces) {
    const auto u = unit(cross(axis, std::abs(axis[1]) < .9 ? Vec{0, 1, 0} : Vec{1, 0, 0})), v = cross(axis, u);
    std::vector<Vec> all;
    for (int k = 0; k <= pieces; ++k) all.push_back(axis * up + u * (radius * std::cos(2 * pi * k / pieces)) + v * (radius * std::sin(2 * pi * k / pieces)));
    return all;
}

Path pathOf(const QJsonObject& body) {
    Path path;
    path.eccentricity = std::clamp(body["eccentricity"].toObject()["value"].toDouble(), 0., .99);
    const double size = body["orbit"].toObject()["value"].toDouble();
    const auto list = [&](const char* name, Vec& to, double by) {
        const auto v = body[name].toObject()["value"].toArray();
        const Vec read{v[0].toDouble(), v[1].toDouble(), v[2].toDouble()};
        const bool good = v.size() == 3 && length(read) > 0 && by > 0;
        if (good) to = read * by;
        return good;
    };
    const bool lies = list("to-nearest", path.nearest, 1) && list("ahead", path.ahead, 1);
    if (!lies) path.nearest = {1, 0, 0}, path.ahead = {0, 0, -1};
    path.known = list("place", path.body, size > 0 ? 1 / size : 0) && lies;
    if (!path.known) path.body = path.at(0);
    list("axis", path.axis, 1);
    return path;
}

} // namespace orbits

using namespace orbits;

namespace {
double value(const QJsonObject& of, const char* name, double otherwise) {
    const QJsonValue v = of[name].toObject()["value"]; // not auto, which would point into an object that is gone
    return v.isDouble() ? v.toDouble() : otherwise;
}
QColor mixed(const QColor& a, const QColor& b, double share) { return QColor::fromRgbF(float(a.redF() * share + b.redF() * (1 - share)), float(a.greenF() * share + b.greenF() * (1 - share)), float(a.blueF() * share + b.blueF() * (1 - share))); }

// Colors and hatching by kind, as in the figure (figure/scope.py).
QColor colorOf(const QString& kind, bool light) {
    static const QHash<QString, std::pair<const char*, const char*>> all{{"star", {"#f2a600", "#d28e05"}}, {"rock", {"#f47230", "#e76624"}}, {"air", {"#008a17", "#0aac23"}}, {"ice", {"#257de0", "#338ced"}}, {"hull", {"#6a4ce2", "#9887ef"}}, {"giant", {"#d6508a", "#e24d8b"}}, {"none", {"#707070", "#8b939e"}}};
    const auto both = all.value(kind, all["none"]);
    return QColor(light ? both.first : both.second);
}
QString kindOf(const QJsonObject& b) {
    if (b["kind"] == "star") return "star";
    const auto is = b["class"].toObject()["value"].toString();
    if (is == "rock") return b["air"].toObject()["value"] == "can stay" ? "air" : "rock";
    return is == "ice and rock" ? "ice" : is == "hulled" ? "hull" : is == "giant" ? "giant" : "none";
}
// What of a line lies in a room, since a painter takes no line of a million pixels.
bool cut(QLineF& line, const QRectF& room) {
    double from = 0, to = 1;
    const auto side = [&](double way, double left) { // left: how far the first point is inside of this side
        if (way == 0) return left >= 0;
        const double t = left / way;
        way > 0 ? to = std::min(to, t) : from = std::max(from, t);
        return from <= to;
    };
    const auto a = line.p1(), way = line.p2() - a;
    if (!side(-way.x(), a.x() - room.left()) || !side(way.x(), room.right() - a.x()) || !side(-way.y(), a.y() - room.top()) || !side(way.y(), room.bottom() - a.y())) return false;
    return line = QLineF(a + way * from, a + way * to), true;
}
void slanted(QPainter& g, double r, int way, int step) {
    for (int c = -int(1.5 * r) / step * step; c <= 1.5 * r; c += step)
        if (const double half = r * r / 2 - c * c / 4.; half > 1) {
            const double h = std::sqrt(half);
            g.drawLine(QPointF(c / 2. - h, way * (c / 2. + h)), QPointF(c / 2. + h, way * (c / 2. - h)));
        }
}
// A band or a ring around an axis, `up` along it from the middle, as the eye sees it.
void circle(QPainter& g, const Vec& axis, const View& eye, double radius, double up, int side) {
    std::optional<QPointF> before;
    bool shown = false;
    for (const auto& p : around(axis, radius, up, std::clamp(int(6 * std::sqrt(radius)), 48, 720))) {
        const QPointF next(dot(p, eye.right()), -dot(p, eye.up()));
        const bool shows = dot(p, eye.toward()) * side >= -1e-6;
        // The piece across the edge belongs to the far half, or a ring has a gap there.
        if (before && (side < 0 ? shows || shown : shows && shown)) g.drawLine(*before, next);
        before = next, shown = shows;
    }
}
void marker(QPainter& g, QPointF at, double r, const QString& kind, bool air, bool pale, const Look& look, const Vec& axis, const View& eye) {
    const bool light = look.mode == "light";
    const auto color = pale ? QColor(look.faint) : colorOf(kind, light);
    g.save();
    g.translate(QPointF(std::round(at.x()), std::round(at.y())));
    g.setPen(color), g.setBrush(mixed(color, QColor(look.page), light ? .16 : .24));
    g.drawEllipse(QPointF(0, 0), r, r);
    g.setBrush(Qt::NoBrush);
    if (r >= 5 && !pale) {
        const int gap = r > 12 ? std::max(6, int(r / 13)) : 4; // no more lines on a large body than on a small one
        if (kind == "rock" || kind == "air") slanted(g, r - 1, 1, gap);
        if (kind == "ice") slanted(g, r - 1, 1, gap + 2), slanted(g, r - 1, -1, gap + 2);
        if (kind == "hull") g.drawEllipse(QPointF(0, 0), r * .6, r * .6), slanted(g, r * .6 - 1, 1, gap);
        if (kind == "giant") // bands, along the equator
            for (const double north : r > 12 ? std::vector{-.72, -.36, 0., .36, .72} : std::vector{-.6, 0., .6}) circle(g, axis, eye, r * std::sqrt(1 - north * north), r * north, 1);
        if (air) g.drawEllipse(QPointF(0, 0), r + 3, r + 3);
        if (kind == "star") {
            for (int v = -int(r) / gap * gap; v < r; v += gap)
                for (int u = -int(r) / gap * gap; u < r; u += gap)
                    if (const int w = u + (v / gap % 2 ? gap / 2 : 0); w * w + v * v <= (r - 3) * (r - 3)) g.drawPoint(w, v);
            for (int i = 0; i < 24; ++i) {
                const QPointF ray(std::cos(i * pi / 12), std::sin(i * pi / 12));
                g.drawLine(ray * (r + 3), ray * (r + 7));
            }
        }
    }
    g.restore();
}
} // namespace

OrbitsPane::OrbitsPane(Link& link, const Look& look) : link(link), look(look) {
    setMouseTracking(true), setMinimumHeight(160);
    send = [this](const QString& text) { this->link.send(text, "orbits"); };
    now.view.yaw = sides.back().yaw, now.view.pitch = sides.back().pitch;
    setFocusPolicy(Qt::ClickFocus);
    soon.setSingleShot(true), soon.setInterval(0);
    soon.callOnTimeout(this, [this] { follow(); });
    moving.setInterval(16);
    moving.callOnTimeout(this, [this] { step(); });
    link.listeners.push_back([this](const QJsonObject& o) {
        const auto key = o["changed"].toString();
        if (key == "seed") frameOnOpen.clear(), fresh = true, requestedLevel.reset(), moving.stop();
        if (key == "at" || key == "seed") highlight({});
        if (o.contains("now") || key == "at" || key == "bodies" || key == "debris" || key == "motion" || key == "seed" || key == "neighborhood" || key == "signs") soon.start();
        if (key == "plates" || key == "passing" || key == "settings" ||
            (key == "session" && !o["to"].toObject().contains("pose"))) update();
    });
}

void OrbitsPane::front(bool is) {
    seen = is;
    if (is) soon.start();
    else if (moving.isActive()) moving.stop(), now = to;
}

std::optional<OrbitsPane::Camera> OrbitsPane::camera() const {
    if (fresh || requestedLevel || at.isEmpty()) return {};
    return Camera{moving.isActive() ? to : now, at, stand, cloud, shows, fitted, lastLevel, plane};
}

void OrbitsPane::restore(const Camera& saved) {
    if (fresh) { read(); fresh = false; }
    moving.stop();
    requestedLevel.reset();
    plane = saved.plane;
    now = saved.state;
    at = saved.at;
    stand = saved.stand;
    cloud = saved.cloud;
    shows = saved.shows;
    fitted = saved.fitted;
    lastLevel = saved.level;
    update();
}

void OrbitsPane::read() {
    bodies.clear(), bodyOrder.clear(), index.clear(), steps.clear(), rings.clear(), belts.clear();
    QHash<QString, std::vector<size_t>> around;
    for (const auto& v : link.now["bodies"].toArray()) {
        const auto o = v.toObject();
        if (o["kind"] == "ring") {
            const auto from = value(o, "inner", 0), to = value(o, "outer", 0);
            if (from > 0 && to > from) rings[o["parent"].toString()].push_back({from / 6371, to / 6371, kindOf(o)});
            continue;
        }
        if (o["kind"] == "belt") {
            const Belt b{o["id"].toString(), o["parent"].toString(), kindOf(o), value(o, "inner", 0) / card::kilometers, value(o, "outer", 0) / card::kilometers, o, {}, {}};
            if (b.from > 0 && b.to > b.from && !o["room"].toObject()["value"].isNull()) belts.push_back(b);
            continue;
        }
        Body b{o["id"].toString(), o["parent"].toString(), kindOf(o), 1, 0, 0, 0, o, {}, false};
        if (b.kind == "none" && o["class"].toObject()["value"].isNull()) continue; // or it has no room
        b.radius = value(o, "radius", 1), b.air = o["air"].toObject()["value"] == "can stay";
        b.truly = b.au = value(o, "orbit", 0);
        if (!b.parent.isEmpty() && b.truly <= 0) continue;
        b.path = pathOf(o);
        if (!b.parent.isEmpty()) around[b.parent].push_back(bodies.size());
        index[b.id] = bodies.size(), bodies.push_back(b);
    }
    // Even: in equal steps, and the moons of a planet inside of its step.
    most = 0;
    for (const auto& b : bodies)
        if (index.contains(b.parent) && bodies[index[b.parent]].parent.isEmpty()) most = std::max(most, b.truly);
    const std::function<void(const QString&, double)> spread = [&](const QString& id, double room) {
        bodyOrder.push_back(index.value(id));
        auto all = around.value(id);
        std::sort(all.begin(), all.end(), [&](size_t a, size_t b) { return bodies[a].truly < bodies[b].truly; });
        const double first = all.size() > 1 ? .22 : .7, gap = all.size() > 1 ? (1 - first) / double(all.size() - 1) : .5;
        for (size_t k = 0; k < all.size(); ++k) bodies[all[k]].even = room * (first + gap * double(k)), spread(bodies[all[k]].id, room * gap * .4);
    };
    for (const auto& b : std::vector(bodies))
        if (b.parent.isEmpty()) spread(b.id, 1);
    if (most <= 0) most = 1;
    stars.clear();
    const auto field = link.now["neighborhood"].toObject();
    if (field["unit"] == "pc") {
        const double unit = scope::parsec / (most * card::kilometers * 1000);
        QSet<QString> signedHosts;
        const auto hosts = field["hosts"].toObject();
        for (const auto& sign : link.now["signs"].toArray()) {
            const auto id = sign.toObject()["id"].toString();
            if (sign.toObject()["kind"] == "star" && hosts.contains(id)) signedHosts.insert(id);
        }
        for (const auto& item : field["points"].toArray()) {
            if (stars.size() >= 4096) break;
            const auto v = item.toArray();
            if (v.size() != 4) continue;
            const auto id = v[0].toString();
            stars.push_back({id, Vec{v[1].toDouble(), v[2].toDouble(), v[3].toDouble()} * unit, signedHosts.contains(id)});
        }
    }
    for (auto& b : bodies) {
        b.truly /= most;
        if (b.even > 0) steps[b.parent].push_back({b.au, b.even});
    }
    for (auto& all : steps) std::sort(all.begin(), all.end());
    std::erase_if(belts, [&](const Belt& b) { return !index.contains(b.parent); });
    for (auto& b : belts) readMembers(b);
    if (!index.contains(held) && !beltAt(held)) held.clear();
}

// Parent-relative positions are measured in metres. Preserve their direction
// while applying the same radial mapping as the orbit labels in each scale.
void OrbitsPane::readMembers(Belt& belt) const {
    const auto sample = link.now["debris"].toObject().value(belt.id).toObject();
    const auto members = sample["members"].toArray();
    if (sample["frame"] != "parent" || !sample["seconds"].isDouble() || members.size() > 256 ||
        (sample.contains("parent") && sample["parent"] != belt.parent)) return;
    for (const auto& item : members) {
        const auto m = item.toObject();
        const auto p = m["positionM"].toArray();
        if (m["id"].toString().isEmpty() || p.size() != 3 || !p[0].isDouble() || !p[1].isDouble() || !p[2].isDouble()) continue;
        const Vec point{p[0].toDouble(), p[1].toDouble(), p[2].toDouble()};
        const double metres = length(point);
        if (!(metres > 0 && std::isfinite(metres))) continue;
        const double au = metres / (1000 * card::kilometers);
        belt.dots.push_back({point * (1 / metres), lengthOf(belt.parent, au, 0), au / most});
        if (belt.dots.size() == 1) belt.evidence["firstMember"] = QJsonObject{{"id", m["id"]}, {"positionM", p}};
    }
    for (const char* key : {"seconds", "opticalDepth", "method"}) belt.evidence[key] = sample[key];
}
const OrbitsPane::Belt* OrbitsPane::beltAt(const QString& id) const {
    const auto found = std::find_if(belts.begin(), belts.end(), [&](const Belt& b) { return b.id == id; });
    return found == belts.end() ? nullptr : &*found;
}

double OrbitsPane::sizeOf(const Body& b, double mix) const { return b.even > 0 && b.truly > 0 ? std::exp((1 - mix) * std::log(b.even) + mix * std::log(b.truly)) : 0; }

Vec OrbitsPane::placeOf(const QString& id, double mix) const {
    Vec p{};
    QString of = id;
    for (int k = 0; k < 8 && index.contains(of); ++k) {
        const auto& b = bodies[index[of]];
        if (b.parent.isEmpty()) break;
        p = p + b.path.body * sizeOf(b, mix), of = b.parent;
    }
    return p;
}

// Between two orbits an even length goes from the one to the other, evenly in
// the logarithm. Further in it shrinks with the distance, further out it goes on.
double OrbitsPane::lengthOf(const QString& parent, double au, double mix) const {
    const auto all = steps.value(parent);
    double even = au / most;
    if (!all.empty()) {
        const auto next = std::find_if(all.begin(), all.end(), [&](const auto& s) { return s.first >= au; });
        if (next == all.begin() || all.size() == 1) even = all[0].second * au / all[0].first;
        else {
            const auto& b = next == all.end() ? all.back() : *next;
            const auto& a = next == all.end() ? all[all.size() - 2] : *(next - 1);
            const double wide = std::log(b.first / a.first);
            even = wide > 0 ? a.second * std::pow(b.second / a.second, std::log(au / a.first) / wide) : b.second;
        }
    }
    return std::exp((1 - mix) * std::log(even) + mix * std::log(au / most));
}

// The main group: the orbits up to the one that holds 80 % of them, and further
// while the next is less than 3 times as far. One body very far out does not count.
namespace {
size_t lastOf(const std::vector<std::pair<double, double>>& sizes) {
    size_t last = size_t(std::ceil(.8 * double(sizes.size()))) - 1;
    while (last + 1 < sizes.size() && sizes[last + 1].first < 3 * sizes[last].first) ++last;
    return last;
}
constexpr double beyond = 1.3; // the room around the orbits, for the signs
} // namespace
std::vector<std::pair<double, double>> OrbitsPane::sizesOf(const QString& id, double mix) const {
    std::vector<std::pair<double, double>> sizes;
    for (const auto& b : bodies)
        if (b.parent == id) sizes.push_back({sizeOf(b, mix), sizeOf(b, mix) * (1 + b.path.eccentricity)});
    for (const auto& b : belts)
        if (b.parent == id) sizes.push_back({lengthOf(id, b.to, mix), lengthOf(id, b.to, mix) * (1 + value(b.data, "eccentricity", .07))});
    std::sort(sizes.begin(), sizes.end());
    return sizes;
}
double OrbitsPane::reachOf(const QString& id, double mix, bool all) const {
    const auto sizes = sizesOf(id, mix);
    if (sizes.empty()) return 0;
    const size_t last = all ? sizes.size() - 1 : lastOf(sizes);
    double reach = 0;
    for (size_t k = 0; k <= last; ++k) reach = std::max(reach, sizes[k].second);
    return reach;
}

// A body has its true size beside the orbits that are closest to it: its own, or the first one around it.
double OrbitsPane::ownSize(const Body& b, double mix) const {
    const double au = b.radius * 6371 / card::kilometers;
    if (steps.contains(b.id)) return lengthOf(b.id, au, mix);
    return b.au > 0 ? sizeOf(b, mix) * au / b.au : au / most;
}

// A little beyond the main group, but nearer to it than to a body that is very far out.
double OrbitsPane::postsAt(const QString& id, double mix) const {
    const auto sizes = sizesOf(id, mix);
    if (sizes.empty()) return 0;
    const auto last = lastOf(sizes);
    const double at = 1.12 * reachOf(id, mix, false);
    return last + 1 < sizes.size() ? std::min(at, std::sqrt(sizes[last].first * sizes[last + 1].first)) : at;
}

double OrbitsPane::scaleFor(double reach, double pitch, bool ball) const {
    // Orbits lie almost in one plane, so from the side they are not high.
    const double high = ball ? 1 : std::max(.3, std::abs(std::sin(pitch)));
    return .5 * std::max(100., std::min(width() - 40., (height() - strip() - foot() - 12 * letters::unit(look.small, look.scale)) / high)) / (reach > 0 ? reach : 1);
}
double OrbitsPane::fit(const State& s, const QString& id, Step step) const {
    if (step == Bounds && index.contains(id)) {
        // Contain the entire immediate system, even outliers omitted by
        // the initial overview. A leaf fits its own surface and rings.
        const auto& body = bodies[index[id]];
        double radius = ownSize(body,s.mix);
        for (const auto& ring : rings.value(id))
            radius = std::max(radius, ownSize(body,s.mix)*ring.to/body.radius);
        radius = std::max(radius,reachOf(id,s.mix,true));
        const double padding = 1.12;
        double scale = scaleFor(padding*radius,s.view.pitch,true);
        // Projected radius of a bounding sphere grows with perspective.
        const double depth = s.view.depth * 2*std::tan(pi/9) / std::max(1,height());
        return scale / std::hypot(1.,depth * scale * radius);
    }
    if (step == Alone && index.contains(id)) {
        const auto& b = bodies[index[id]];
        double wide = 1.15;
        for (const auto& one : rings.value(id)) wide = std::max(wide, one.to < 4 * b.radius ? 1.1 * one.to / b.radius : 0);
        return std::max(scaleFor(wide * ownSize(b, s.mix), s.view.pitch, true), extents(s));
    }
    if (const auto* belt = beltAt(cloud); step == Cloud && belt) return std::max(scaleFor(beyond * lengthOf(id, belt->to, s.mix), s.view.pitch), extents(s));
    double reach = beyond * reachOf(id, s.mix, step == All);
    if (reach <= 0 && index.contains(id)) reach = .55 * sizeOf(bodies[index[id]], s.mix); // nothing circles it, so its neighborhood
    return std::max(scaleFor(reach, s.view.pitch), extents(s));
}
double OrbitsPane::extents(const State& s) const {
    for (const auto& b : bodies)
        if (b.parent.isEmpty()) return scaleFor(beyond * reachOf(b.id, s.mix, true), s.view.pitch);
    return 100;
}

void OrbitsPane::follow() {
    if (!seen || !link.now.contains("bodies")) return;
    read();
    const auto next = link.now["at"].toString();
    if (std::exchange(fresh, false)) {
        moving.stop();
        plane = {};
        firstBody = 0;
        at = stand = next, now.away = {}, now.centred = true, shows = Main;
        if (const auto* belt = beltAt(next)) stand = belt->parent, cloud = next, shows = Cloud;
        now.view.scale = fit(now, stand, shows), fitted = true;
        if (requestedLevel) return focusScope(*requestedLevel);
        reportScope();
        return update();
    }
    if (!index.contains(stand)) stand = beltAt(next) ? beltAt(next)->parent : next;
    const bool same = std::exchange(at, next) == next;
    if (!same && std::exchange(frameOnOpen,{}) == next) return visit(at,Bounds);
    if (requestedLevel) return focusScope(*requestedLevel);
    if (same) return update();
    if (lastLevel != scope::local) {
        focusScope(scope::local);
        if (scopeChanged) scopeChanged(scope::local);
    } else visit(at);
}

// The view goes to a body, and shows so much of it. At a belt it is the star that stands in the middle.
void OrbitsPane::visit(const QString& to_, Step step) {
    const auto* belt = beltAt(to_);
    const auto id = belt ? belt->parent : to_;
    if (belt) cloud = to_, step = Cloud;
    // The same place, told from the body where the view will stand.
    const auto was = placeOf(stand, now.mix) + now.away;
    auto there = moving.isActive() ? to : now;
    if (stand != id) plane = {};
    stand = id, now.away = was - placeOf(stand, now.mix);
    there.away = {}, there.centred = true, there.view.scale = fit(there, stand, shows = step), fitted = true;
    // Short, and a little longer for a long way.
    glide(there, int(std::clamp(450 + 60 * std::abs(std::log(there.view.scale / now.view.scale)), 500., 1100.)));
}

QString OrbitsPane::inView(const Spot* spot) const {
    if (spot && spot->box.isNull()) return spot->id;
    if (fitted) return stand;
    QString found = stand;
    double least = std::hypot(width(), height()) / 4;
    for (const auto& s : spots)
        if (const double far = std::hypot(s.middle.x() - width() / 2., s.middle.y() - (height() + strip() - foot()) / 2.); s.box.isNull() && far < least) found = s.id, least = far;
    return found;
}

// One step further out from a body: itself, then what circles it, then what
// circles its parent, and so on. It asks for parents only, and not what they are.
void OrbitsPane::stepOut(const QString& body) {
    const auto& goal = moving.isActive() ? to : now;
    QString last;
    for (QString id = beltAt(body) ? beltAt(body)->parent : body; index.contains(id); last = id, id = bodies[index[id]].parent)
        for (const auto step : {Alone, Main, All})
            if ((step == Alone ? id == body && index.contains(body) : steps.contains(id)) && fit(goal, id, step) < .97 * goal.view.scale) return visit(id, step);
    if (!last.isEmpty()) visit(last, All); // there is nothing beyond, but it may have been moved
}

void OrbitsPane::glide(const State& there, int milliseconds) {
    from = now, to = there, lasts = milliseconds;
    to.view.yaw = from.view.yaw + std::remainder(to.view.yaw - from.view.yaw, 2 * pi); // the short way around
    clock.start(), moving.start();
    under.clear(); // it moves away from the pointer
}

void OrbitsPane::step() {
    const double part = std::min(1., double(clock.elapsed()) / lasts), t = part * part * (3 - 2 * part);
    const auto between = [t](double a, double b) { return a + (b - a) * t; };
    now.view.yaw = between(from.view.yaw, to.view.yaw), now.view.pitch = between(from.view.pitch, to.view.pitch), now.view.depth = between(from.view.depth, to.view.depth);
    now.mix = between(from.mix, to.mix);
    now.view.scale = from.view.scale * std::pow(to.view.scale / from.view.scale, t);
    // So that the goal moves straight to the middle of the picture, however far the view goes in.
    const double a = 1 / from.view.scale, b = 1 / to.view.scale, share = std::abs(a / b - 1) > 1e-6 ? (1 / now.view.scale - b) / (a - b) : 1 - t;
    now.away = to.away + (from.away - to.away) * share;
    if (part >= 1) {
        now = to;
        now.view.yaw = std::remainder(now.view.yaw, 2 * pi);
        moving.stop();
        reportScope();
    }
    update();
}

void OrbitsPane::act(const QString& word) {
    auto there = moving.isActive() ? to : now;
    if (word == "focus") {
        there.centred = !there.centred;
        if (there.centred) there.away = {};
        if (!moving.isActive() && now.away == there.away) {
            now = there;
            return update();
        }
        return glide(there, 280);
    }
    if (word == "reset Y") return plane.reset(), update();
    if (word == "true scale" && there.mix == 1 && now.view.scale < 8) return;
    if (word == "ortho" || word == "perspective") there.view.depth = word == "perspective";
    else if (word == "even scale" || word == "true scale") there.mix = word == "true scale", there.away = {}, there.centred = true, fitted = true;
    else
        for (const auto& side : sides)
            if (word == side.name) there.view.yaw = side.yaw, there.view.pitch = side.pitch;
    if (there.mix != now.mix) plane = {};
    if (fitted) there.view.scale = fit(there, stand, shows);
    if (now.view.scale < 8 && word == "even scale") {
        moving.stop();
        now = there;
        reportScope();
        return update();
    }
    glide(there, 300);
}

// From the moons of a planet toward the star, and from a star toward others.
std::vector<OrbitsPane::Sign> OrbitsPane::signsOf(const QString& id) const {
    if (!index.contains(id)) return {};
    const auto& b = bodies[index[id]];
    if (!b.parent.isEmpty()) return {{b.parent, card::distance(b.au * length(b.path.body)), index.contains(b.parent) ? bodies[index[b.parent]].kind : "none", b.path.body * -1, false, index.contains(b.parent) ? b.parent : QString()}};
    std::vector<Sign> all;
    const auto hosts = link.now["neighborhood"].toObject()["hosts"].toObject();
    for (const auto& v : link.now["signs"].toArray()) {
        const auto o = v.toObject();
        const auto to = o["toward"].toArray();
        const double years = o["distance"].toDouble() * 3.26156, ten = years >= 100 ? std::pow(10, std::floor(std::log10(years)) - 1) : .1; // light years, to two digits
        const auto id = o["id"].toString();
        if (!id.isEmpty() && id == nearby.previous) continue; // one return label, even when it was a bright star
        const auto host = hosts[id].toObject();
        const bool resolved = o["kind"] == "star" && host["seed"].isDouble() && !host["stated"].toObject().isEmpty();
        all.push_back({o["name"].toString(), QLocale(QLocale::English, QLocale::UnitedStates).toString(std::round(years / ten) * ten, 'f', years >= 100 ? 0 : 1) + " light years", o["kind"].toString(), {to[0].toDouble(), to[1].toDouble(), to[2].toDouble()}, true, resolved ? id : QString(), o["distance"].toDouble()});
    }
    return all;
}

// Compass signs surround the orbits. In true scale a resolved stellar
// sign moves onto the visible part of its connection as the orbits shrink.
QJsonArray OrbitsPane::drawSigns(QPainter& g, const std::vector<Sign>& signs) {
    const bool light = look.mode == "light";
    const QFontMetrics letter(g.font());
    const auto& view = now.view;
    const double big = letters::unit(look.small, look.scale);
    const double out = std::exp((1 - now.mix) * std::log(std::max(1e-12, postsAt(stand, 0))) + now.mix * std::log(std::max(1e-12, postsAt(stand, 1)))); // the main group may be another one in the other scale
    const bool outer = now.mix == 1 && view.scale < 8;
    const auto here = outer ? Vec{} : placeOf(stand, now.mix);
    const QRectF canvas(0, strip(), width(), height() - strip() - foot());
    const double margin = letter.height() + 5 * big;
    const auto room = canvas.adjusted(margin, margin, -margin, -margin);
    // Two that lead almost the same way stand a little apart. Where they stand is free, where they point is not.
    std::vector<double> round;
    for (const auto& s : signs) round.push_back(std::atan2(s.way[2], s.way[0]));
    constexpr double apart = 25 * pi / 180;
    for (int again = 0; again < 50; ++again)
        for (size_t a = 0; a < round.size(); ++a)
            for (size_t b = a + 1; b < round.size(); ++b)
                if (const double far = std::remainder(round[b] - round[a], 2 * pi); std::abs(far) < apart) {
                    const double by = (far < 0 ? -1 : 1) * (apart - std::abs(far)) / 2;
                    round[a] -= by, round[b] += by;
                }
    // The letters have their usual size in the slanted view of the main group.
    const double usual = scaleFor(beyond * reachOf(stand, now.mix, false), sides.back().pitch);
    QJsonArray posts;
    g.save();
    g.setRenderHint(QPainter::Antialiasing);
    auto font = g.font();
    font.setStyleStrategy(QFont::PreferAntialias), font.setHintingPreference(QFont::PreferNoHinting), g.setFont(font);
    for (size_t k = 0; k < signs.size(); ++k) {
        const auto& s = signs[k];
        if (!(length(s.way) > 0)) continue;
        const bool connected = now.mix == 1 && s.made && !s.target.isEmpty() && s.parsecs > 0;
        if (outer && !connected) continue;
        const Vec foot = here + Vec{std::cos(round[k]), 0, std::sin(round[k])} * out;
        auto spot = view.project(foot), beside = view.project(foot + view.right() * (1 / view.scale));
        if (!spot || !beside) continue;
        const auto way = unit(s.way);
        double across = dot(way, view.right()), down = -dot(way, view.up()), shown = std::hypot(across, down);
        const double near = QLineF(*spot, *beside).length() * view.scale / usual; // larger from close up, and in perspective
        double size = std::pow(near, .6) * (.7 + .3 * shown); // less than the drawing does, to be read from afar and not to fill the view from close up
        const auto rises = [](double x, double from, double to) { x = std::clamp((x - from) / (to - from), 0., 1.); return x * x * (3 - 2 * x); };
        double there = rises(near, .15, .35), along = rises(shown, .1, .35); // along: it lies across the view, and does not point at the viewer
        const auto color = s.kind == "galaxy" ? QColor(look.ink) : colorOf(s.kind, light);
        const double wide = std::max(letter.horizontalAdvance(s.name), letter.horizontalAdvance(s.far)), end = 8 * big + wide + 8 * big;
        std::optional<QPointF> destination;
        if (connected) {
            const double blend = outer ? 1. : 1. - rises(near, .3, 1.);
            size = std::max(1., size);
            there = 1.;
            if (blend > 0.) {
                const auto start = view.project(here);
                const auto star = way * (s.parsecs * scope::parsec / (most * card::kilometers * 1000));
                if (!start || !room.isValid() ||
                    (outer && now.radiusPc && length(star - view.target) * most * card::kilometers * 1000 > radiusMetres())) continue;
                destination = view.project(star);
                // A star behind the eye still has a bearing toward the edge.
                const auto toward = destination ? destination : view.project(here + way * (1 / view.scale));
                if (!toward) continue;
                QLineF segment(*start, *toward);
                if (!destination && !segment.isNull()) segment.setLength(segment.length() + 2 * (width() + height()));
                if (!cut(segment, room)) continue;
                const double spare = segment.length() - end * size - 2 * margin;
                if (spare < 0.) continue;
                const auto axis = (segment.p2() - segment.p1()) / segment.length();
                const auto anchor = segment.p1() + axis * (margin + spare * .6);
                *spot += (anchor - *spot) * blend;
                across += (axis.x() - across) * blend;
                down += (axis.y() - down) * blend;
                along += (1. - along) * blend;
                if (blend == 1.) {
                    g.save();
                    g.setOpacity(nearby.selected == s.target ? .85 : .35);
                    g.setPen(nearby.selected == s.target ? QColor(look.accent) : color);
                    g.drawLine(segment.p1(), *spot);
                    g.restore();
                }
            }
        }
        if (there <= 0) continue;
        // Words are read from left to right, so they turn over where the arrow passes the upright, and only a little behind it.
        bool& back = turned[s.name];
        if (back ? across > .1 * shown : across < -.1 * shown) back = !back;
        g.save();
        g.translate(*spot), g.scale(size, size);
        g.setBrush(Qt::NoBrush);
        if (along < 1) { // as physics draws it: the point of the arrow, or its feathers
            g.setOpacity(there * (1 - along)), g.setPen(QPen(color, 1 / size));
            g.drawEllipse(QPointF(), 4 * big, 4 * big);
            const double c = 4 * big * std::sqrt(.5);
            if (dot(way, view.toward()) > 0) g.drawEllipse(QPointF(), .5 * big, .5 * big);
            else g.drawLine(QPointF(-c, -c), QPointF(c, c)), g.drawLine(QPointF(-c, c), QPointF(c, -c));
        }
        const double angle = std::atan2(down, across) * 180 / pi;
        if (along > 0) {
            g.setOpacity(there * along), g.setPen(QPen(color, 1 / size)), g.rotate(angle);
            g.drawEllipse(QPointF(), 1.5 * big, 1.5 * big), g.drawLine(QPointF(), QPointF(end, 0));
            g.drawLine(QPointF(end, 0), QPointF(end - 6 * big, 3.5 * big)), g.drawLine(QPointF(end, 0), QPointF(end - 6 * big, -3.5 * big));
            // Use the painted transform before reversing upside-down text.
            // The arrow and both lines are a single target.
            const bool chosen = !s.target.isEmpty() && s.target == (s.made ? nearby.selected : held);
            if (!s.target.isEmpty() && there * along > .2) {
                const double h = letter.height() + 3 * big;
                const QRectF area(-3 * big, -h, end + 6 * big, 2 * h);
                signHits.push_back({g.transform().map(QPolygonF(area)), s.target, s.made});
                if (chosen) {
                    g.setPen(QPen(QColor(look.accent), 1 / size));
                    g.drawRoundedRect(area, 3 * big, 3 * big);
                }
            }
            if (back) g.rotate(180);
            const auto at = [&](const QString& text) { return back ? -8 * big - letter.horizontalAdvance(text) : 8 * big; };
            g.setPen(QColor(look.thin));
            g.drawText(QPointF(at(s.name), -letter.descent()), s.name), g.drawText(QPointF(at(s.far), letter.ascent() + big), s.far);
        }
        g.restore();
        const double turn = angle * pi / 180;
        const QPointF tip = *spot + QPointF(std::cos(turn), std::sin(turn)) * end * size;
        if (s.made && !s.target.isEmpty()) {
            QLineF extension(tip, destination.value_or(tip + (tip - *spot) * ((width() + height()) / (end * size))));
            if (cut(extension, QRectF(0, strip(), width(), height() - strip() - this->foot()))) {
                g.save();
                g.setOpacity(there * along * (nearby.selected == s.target ? .85 : .35));
                g.setPen(nearby.selected == s.target ? QColor(look.accent) : color);
                g.drawLine(extension);
                g.restore();
            }
        }
        if (link.tell) {
            const auto screen = mapToGlobal((*spot + tip) / 2);
            posts << QJsonObject{{"target",s.target}, {"screen",QJsonArray{screen.x(),screen.y()}},
                                {"selected",!s.target.isEmpty() && s.target == (s.made ? nearby.selected : held)},
                                {"name", s.name}, {"far", s.far}, {"foot", QJsonArray{spot->x(), spot->y()}}, {"way", QJsonArray{across, down}}, {"tip", QJsonArray{tip.x(), tip.y()}}, {"size", size}, {"seen", there * along}, {"back", back}};
        }
    }
    g.restore();
    return posts;
}

// History chooses the host. Only a position in the current translated
// catalogue can locate it. Keep this one cue independent of the radius filter.
void OrbitsPane::drawReturn(QPainter& g, QJsonArray& posts, bool outer) {
    if (nearby.previous.isEmpty()) return;
    const auto it = std::find_if(stars.begin(), stars.end(), [&](const auto& star) { return star.id == nearby.previous; });
    if (it == stars.end() || !length(it->position)) return;
    const auto& view = now.view;
    const auto origin = outer ? Vec{} : placeOf(stand, now.mix);
    const auto from = view.project(origin);
    if (!from) return;
    const auto& id = it->id;
    const double metres = length(it->position) * most * card::kilometers * 1000;
    const auto name = "From · " + (id == "home" ? QString("Home") : id);
    const auto distance = scope::distance(metres);
    const auto label = name + "   " + distance;
    const QRectF field(8, strip() + 5, width() - 16, height() - strip() - foot() - 10);
    const QSizeF size(g.fontMetrics().horizontalAdvance(label) + 12, g.fontMetrics().height() + 6);
    if (field.width() < size.width() || field.height() < size.height()) return;

    // A compass bearing at orbital scale becomes an exact projected
    // segment at stellar scale. If the star is behind the eye, clip
    // along the projection of the visible end of the same segment.
    const auto host = outer ? view.project(it->position) : std::nullopt;
    const auto toward = host ? host : view.project(origin + unit(it->position) * (1 / view.scale));
    if (!toward) return;
    QLineF line(*from, *toward);
    if (!host && !line.isNull()) line.setLength(width() + height());
    if (!cut(line,field)) return;
    const auto end = line.p2();
    const bool visible = host && field.contains(*host);
    const double x = end.x() < field.center().x() ? end.x() + 10 : end.x() - size.width() - 10;
    const double y = end.y() < field.center().y() ? end.y() + 9 : end.y() - size.height() - 9;
    QRectF box(QPointF(std::clamp(x, field.left(), field.right() - size.width()),
                       std::clamp(y, field.top(), field.bottom() - size.height())), size);
    // Distant systems can share a screen pixel. Keep both names readable.
    const QRectF current(*from - QPointF(9, size.height() + 7),
                         QSizeF(g.fontMetrics().horizontalAdvance("Current system") + 23, size.height() + 16));
    if (outer && current.intersects(box)) {
        if (current.bottom() + size.height() < field.bottom()) box.moveTop(current.bottom());
        else if (current.top() - size.height() > field.top()) box.moveBottom(current.top());
    }
    const QColor accent(look.accent), page(look.page);
    g.save();
    g.setPen(mixed(accent,page,.58));
    g.drawLine(line);
    g.setPen(accent);
    g.setBrush(page);
    if (visible) g.drawEllipse(end, 4, 4);
    else if (!line.isNull()) {
        const auto along = (end - line.p1()) / line.length();
        const QPointF side(-along.y(),along.x());
        for (const int i : {-1,1}) g.drawLine(end, end - along * 7 + side * (i * 3));
    }
    if (nearby.selected == id) g.drawRoundedRect(box,3,3);
    else g.fillRect(box,page);
    g.drawText(box,Qt::AlignCenter,label);
    g.restore();
    signHits.push_back({QPolygonF(box),id,true});
    if (link.tell) {
        const auto screen = mapToGlobal(box.center());
        posts << QJsonObject{{"target",id},{"return",true},{"seen",1},{"name",name},{"far",distance},
                             {"screen",QJsonArray{screen.x(),screen.y()}},{"tip",QJsonArray{end.x(),end.y()}},
                             {"selected",nearby.selected == id},{"atHost",visible}};
    }
}

// The physical width at the camera target. The ordinary orbits use the
// outermost semi-major axis as one unit, independent of camera orientation.
double OrbitsPane::metresAcross() const {
    return std::max(1, width()) * most * card::kilometers * 1000 / now.view.scale;
}

void OrbitsPane::focusScope(int level) {
    if (!seen || fresh) {
        requestedLevel = level;
        return;
    }
    requestedLevel.reset();
    moving.stop();
    plane = {};
    // A deferred fit can run after System has already selected a body.
    under.clear();
    now.away = {};
    now.centred = true;
    if (level == scope::local) {
        stand = beltAt(at) ? beltAt(at)->parent : at;
        shows = Main;
        now.view.scale = fit(now, stand, shows);
        fitted = true;
    } else {
        for (const auto& b : bodies)
            if (b.parent.isEmpty()) { stand = b.id; break; }
        now.mix = 1;
        now.view.scale = std::max(1, width()) * most * card::kilometers * 1000 / std::pow(10., level);
        fitted = false;
    }
    lastLevel = scope::level(std::pow(10., level));
    update();
}

void OrbitsPane::reportScope() {
    const int level = now.mix == 1 ? scope::level(metresAcross()) : scope::local;
    if (std::exchange(lastLevel, level) != level && scopeChanged) scopeChanged(level);
}

// At stellar distances the loaded system is a single point. No orbit paths,
// body cards, belts or planet geometry are visited by this drawing pass.
void OrbitsPane::outerView(QPainter& g, double span) {
    const auto& view = now.view;
    const double metres = most * card::kilometers * 1000;
    const QColor thin(look.thin), faint(look.faint), ink(look.ink), accent(look.accent);
    const QRectF field(0, strip(), width(), height() - strip() - foot());
    g.save();
    g.setClipRect(field);
    // Aim for a handful of cells across the viewport, including near a decade boundary.
    const double rough = span / 7;
    const double decade = std::pow(10., std::floor(std::log10(rough)));
    const double cell = decade * (rough < 2*decade ? 1 : rough < 5*decade ? 2 : 5);
    const double step = cell / metres;
    const double x = std::round(view.target[0] / step) * step, z = std::round(view.target[2] / step) * step;
    grid = {{}, {x, plane.y, z}, step, 32 * step, {}};
    g.setPen(faint);
    const auto segment = [&](Vec a, Vec b) {
        const auto p = view.project(a), q = view.project(b);
        if (!p || !q) return;
        QLineF edge(*p, *q);
        if (cut(edge, field)) g.drawLine(edge);
    };
    // Keep the working plane visible while measuring, subdued while browsing.
    const bool measuring = plane.mark || plane.y || !plane.aligned.isEmpty();
    g.save();
    g.setOpacity(measuring ? .65 : .19);
    // Subdivide grid lines for perspective clipping at the near plane.
    for (int i = -32; i <= 32; ++i) {
        for (int k = -32; k < 32; k += 4) {
            segment({x + i * step, plane.y, z + k * step}, {x + i * step, plane.y, z + (k + 4) * step});
            segment({x + k * step, plane.y, z + i * step}, {x + (k + 4) * step, plane.y, z + i * step});
        }
    }
    g.restore();
    QJsonArray posts;
    if (span < 1e21) {
        for (const auto& b : bodies)
            if (b.parent.isEmpty()) { posts = drawSigns(g, signsOf(b.id)); break; }
    }
    const double radius = radiusMetres();
    QPolygonF feet;
    int visible = 0;
    if (span < 1e21) {
        const QColor page(look.page), blue(look.mode == "light" ? "#125997" : "#74bbf5");
        g.setPen(blue);
        for (const auto& [id,star,signedHost] : stars) {
            const double fraction = length(star - view.target) * metres / radius;
            if (fraction > 1. && id != nearby.previous) continue;
            if (signedHost && id != nearby.previous && std::none_of(signHits.begin(), signHits.end(),
                    [&](const SignHit& hit) { return hit.id == id; })) {
                g.setPen(id == nearby.selected ? accent : mixed(blue, page, .38));
                segment({}, star);
            }
            const auto p = view.project(star);
            if (!p || !field.contains(*p)) continue;
            nearby.dots.push_back({*p,id,length(star)*metres});
            if (fraction > 1.) continue; // the return marker is separate from the radius count
            if (grid.contains(star)) grid.heights.emplace_back(id, star[1]);
            ++visible;
            if ((measuring && visible <= 8) || star[1] == plane.y)
                if (const auto foot = view.project({star[0], plane.y, star[2]})) feet << *foot;
            if (measuring && visible <= 8) {
                g.setPen(faint);
                segment(star, {star[0], plane.y, star[2]});
                g.setPen(blue);
                g.drawEllipse(*p, 2, 2);
            } else {
                g.setPen(mixed(blue, page, 1. - .55 * fraction * fraction));
                g.drawPoint(*p);
            }
        }
    }
    for (const auto& sign : link.now["signs"].toArray()) {
        const auto o = sign.toObject();
        if (o["kind"] != "galaxy" || o["unit"] != "pc") continue;
        const auto v = o["toward"].toArray();
        const Vec center = Vec{v[0].toDouble(), v[1].toDouble(), v[2].toDouble()} * (o["distance"].toDouble() * scope::parsec / metres);
        const auto p = view.project(center);
        if (!p || !field.contains(*p) || length(center) * view.scale < 60) continue;
        g.setPen(thin);
        if (grid.contains(center)) grid.heights.emplace_back("Galaxy centre", center[1]);
        segment({}, center);
        if (plane.y == center[1]) feet << *p;
        g.drawEllipse(*p, 5, 5);
        if (plane.aligned == "Galaxy centre") g.setPen(accent), g.drawEllipse(*p, 10, 10), g.setPen(thin);
        g.drawText(*p + QPointF(8, -6), "Galaxy centre");
    }
    if (const auto p = view.project({}); p && field.contains(*p)) {
        g.setPen(accent);
        grid.heights.emplace_back("Current system", 0);
        if (!plane.y) feet << *p;
        nearby.dots.push_back({*p,link.now["neighborhood"].toObject()["current"].toString("home"),0});
        g.drawEllipse(*p, 6, 6);
        g.drawPoint(*p);
        g.drawText(*p + QPointF(10, -8), "Current system");
    }
    orbits::planePoints(g, feet, ink);
    drawPlaneTools(g);
    nearby.paint(g,accent);
    if (span < 1e21) drawReturn(g, posts, true);
    g.restore();
    controls(g);
    const int bottom = height() - bookmarkHeight();
    g.setPen(ink);
    const auto widthText = scope::distance(span) + " across";
    g.drawText(QPointF(18, bottom - 10), widthText);
    const QString countLabel = span >= 1e21 ? "No larger structures loaded" : stars.empty() ? "No neighbourhood loaded" :
        QString("%1 of %2 sampled stars in view").arg(visible).arg(stars.size());
    if (width() > g.fontMetrics().horizontalAdvance(widthText + countLabel) + 55) {
        g.setPen(thin);
        g.drawText(QPointF(width() - 18 - g.fontMetrics().horizontalAdvance(countLabel), bottom - 10), countLabel);
    }
    drawBookmarks(g);
    if (!link.tell) return;
    const auto text = QJsonDocument(QJsonObject{{"orbits", at}, {"widthMetres", span}, {"sample", int(stars.size())},
        {"stands", stand}, {"centred", now.centred}, {"places", reportedPlaces()}, {"posts", posts},
        {"visibleStars", visible}, {"radiusMetres", radius}, {"true", now.mix}, {"yaw", view.yaw}, {"pitch", view.pitch}}).toJson(QJsonDocument::Compact);
    if (std::exchange(told, QString::fromUtf8(text)) != QString::fromUtf8(text)) link.tell(told);
}

bool OrbitsPane::Grid::contains(Vec p) const {
    return std::abs(p[0] - middle[0]) <= extent && std::abs(p[2] - middle[2]) <= extent;
}

void OrbitsPane::markPlane(QPointF at) {
    if (at.y() <= strip() || at.y() >= height() - foot() || link.now["asks"] == "body" || !grid.cell) return;
    const auto p = now.view.onPlane(at, grid.middle[1]);
    if (!p || !grid.contains(*p)) {
        QToolTip::showText(mapToGlobal(at.toPoint()), "Click the visible grid or tilt the view", this);
        return;
    }
    plane.mark = *p - grid.origin;
    (*plane.mark)[1] = plane.y;
    update();
}

void OrbitsPane::drawPlaneTools(QPainter& g) {
    g.save();
    const QRectF field(0, strip(), width(), height() - strip() - foot());
    g.setClipRect(field);
    const QColor accent(look.accent);
    g.setBrush(Qt::NoBrush);
    g.setPen(QPen(accent, 2));
    if (!plane.aligned.isEmpty()) {
        for (const auto& s : spots)
            if (s.box.isNull() && s.id == plane.aligned) g.drawEllipse(s.middle, s.size + 5, s.size + 5);
        for (const auto& dot : nearby.dots)
            if (dot.id == plane.aligned || (!dot.metres && plane.aligned == "Current system")) g.drawEllipse(dot.at, 10, 10);
    }
    if (plane.mark) {
        const auto point = grid.origin + *plane.mark;
        if (const auto p = now.view.project(point); p && field.contains(*p)) {
            if (const auto base = now.view.project({point[0], grid.origin[1], point[2]}); base && plane.y) {
                QLineF line(*p, *base);
                g.setPen(QPen(accent, 1, Qt::DashLine));
                if (cut(line, field)) g.drawLine(line);
            }
            g.setPen(QPen(accent, 1.5));
            g.drawEllipse(*p, 5, 5);
            g.drawLine(*p - QPointF(11,0), *p + QPointF(11,0));
            g.drawLine(*p - QPointF(0,11), *p + QPointF(0,11));
        }
    }
    g.restore();
}

double OrbitsPane::radiusMetres() const {
    return now.radiusPc ? now.radiusPc * scope::parsec : metresAcross() * .5;
}

// Keep a stable pick target for each sphere even when its orbit projects to
// a single pixel. Use the same order in both scales and both projections.
int OrbitsPane::bookmarkHeight() const {
    const double unit = letters::unit(look.small, look.scale);
    return bodyOrder.empty() || width() < 110 * unit || height() < strip() + 180 * unit ? 0 : qRound(58 * unit);
}

void OrbitsPane::scrollBodies(int by) {
    firstBody = std::clamp(firstBody + by, 0, std::max(0, int(bodyOrder.size()) - visibleBodies));
    update();
}

void OrbitsPane::drawBookmarks(QPainter& g) {
    const int h = bookmarkHeight();
    if (!h) return;
    const int y = height() - h, count = int(bodyOrder.size());
    const double u = letters::unit(look.small, look.scale);
    const QColor ink(look.ink), thin(look.thin), accent(awake ? look.accent : look.thin);
    const QFontMetrics letter(g.font());
    const int minimum = std::max(qRound(46 * u), letter.horizontalAdvance("p12.m1") + 8);
    const int arrow = count * minimum > width() ? qRound(30 * u) : 0;
    visibleBodies = std::clamp((width() - 2 * arrow) / minimum, 1, count);
    firstBody = std::clamp(firstBody, 0, count - visibleBodies);
    const int step = std::min(qRound(72 * u), (width() - 2 * arrow) / visibleBodies);
    const int start = (width() - step * visibleBodies) / 2;
    g.fillRect(0, y, width(), h, QColor(look.page));
    g.setPen(QColor(look.faint));
    g.drawLine(0, y, width(), y);
    const auto page = [&](int x, bool forward) {
        const QRectF box(x, y, arrow, h);
        g.setPen(ink);
        g.drawText(box, Qt::AlignCenter, forward ? ">" : "<");
        spots.push_back({{}, forward ? "More bodies" : "Previous bodies", {}, {}, 0, box,
                         [this, forward](QWidget*, QPoint) { scrollBodies(forward ? visibleBodies : -visibleBodies); }});
    };
    if (firstBody > 0) page(0, false);
    if (firstBody + visibleBodies < count) page(width() - arrow, true);
    for (int i = 0; i < visibleBodies; ++i) {
        const auto& b = bodies[bodyOrder[firstBody + i]];
        const QRectF box(start + i * step, y, step, h);
        const bool selected = b.id == held, focused = b.id == stand;
        if (selected) g.fillRect(box, mixed(accent, QColor(look.page), .14));
        const QPointF centre(box.center().x(), y + 19 * u);
        const double r = u * (b.kind == "star" ? 9 : std::clamp(8 * std::pow(std::max(0., b.radius), .28), 5., 13.));
        marker(g, centre, r, b.kind, b.air, false, look, b.path.axis, View{});
        g.setPen(selected ? accent : focused ? ink : thin);
        g.drawText(box.adjusted(2, 34 * u, -2, -3 * u), Qt::AlignCenter, letter.elidedText(b.id, Qt::ElideMiddle, step - 4));
        if (focused) {
            g.setPen(accent);
            g.drawLine(QPointF(box.left() + 4, height() - 2), QPointF(box.right() - 4, height() - 2));
        }
        spots.push_back({b.id, "bookmark", {}, {}, 0, box});
    }
}

void OrbitsPane::controls(QPainter& g) {
    const QColor page(look.page), ink(look.ink), thin(look.thin), faint(look.faint), accent(awake ? look.accent : look.thin);
    const QFontMetrics letter(g.font());
    const double big = letters::unit(look.small, look.scale);
    // Words to click, on a strip of their own, so that no orbit runs through them.
    // The ones that hold are underlined, as in the figure.
    g.fillRect(QRect(0, 0, width(), strip()), page);
    const auto write = [&](double x, double y, const QString& text, const QString& id, const QString& word, bool on) {
        const QRectF box(x, y - letter.ascent(), letter.horizontalAdvance(text), letter.height());
        g.fillRect(box.adjusted(-3, -1, 3, 3), page);
        g.setPen(on ? ink : thin), g.drawText(QPointF(x, y), text);
        if (on) g.setPen(accent), g.drawLine(QPointF(x, y + 3 + std::round(2 * big)), QPointF(x + box.width() - 1, y + 3 + std::round(2 * big)));
        spots.push_back({id, word, {}, {}, 0, box.adjusted(-6, -5, 6, 7)});
        return box.right();
    };
    double x = 24;
    const auto& goal = moving.isActive() ? to : now;
    const double top = 7 + std::round(17 * big);
    const auto room = width() - letter.horizontalAdvance("ortho perspective even scale true scale") - 100 * big;
    const auto label = (goal.centred ? "Locked on " : "Refocus ") + stand;
    if (!stand.isEmpty() && x + letter.horizontalAdvance(label) < room) {
        const auto edge = write(x, top, label, {}, "focus", goal.centred);
        if (now.mix == 1 && now.view.scale < 8 && metresAcross() < 1e21 && !stars.empty()) {
            const QString radius = now.radiusPc ? QString("Radius  %1 pc ▾").arg(now.radiusPc)
                                               : "Radius  auto  " + scope::distance(radiusMetres()) + " ▾";
            if (edge + 24 + letter.horizontalAdvance(radius) < room) {
                write(edge + 24, top, radius, {}, "radius", false);
                spots.back().local = [this](QWidget* w, QPoint at) {
                    QMenu menu(w);
                    menu.addSection("Show sampled stars within");
                    for (const int pc : {0, 5, 10, 25, 50, 100, 250, 500}) {
                        auto* choice = menu.addAction(pc ? QString("%1 pc").arg(pc) : "Auto · half the view width");
                        choice->setCheckable(true);
                        choice->setChecked(now.radiusPc == pc);
                        connect(choice, &QAction::triggered, this, [this,pc] {
                            now.radiusPc = to.radiusPc = pc;
                            update();
                        });
                    }
                    menu.exec(at);
                };
            }
        }
    }
    for (const auto& side : sides) {
        const bool on = std::abs(std::remainder(goal.view.yaw - side.yaw, 2 * pi)) < 1e-6 && std::abs(goal.view.pitch - side.pitch) < 1e-6;
        x = write(x, 7 + std::round(41 * big), side.name, {}, side.name, on) + std::round(16 * big);
    }
    const double row = 7 + std::round(41 * big);
    if (plane.y || plane.mark || !plane.aligned.isEmpty()) {
        x = write(x + 8, row, "reset Y", {}, "reset Y", false) + 16;
        const auto value = [&](double v) {
            if (v == 0) return QString("0");
            if (now.mix != 1) return QString::number(v / grid.cell, 'g', 3) + " cells";
            return (v < 0 ? "−" : "") + scope::distance(std::abs(v) * most * card::kilometers * 1000);
        };
        QString label = "Y " + value(plane.y);
        if (!plane.aligned.isEmpty()) label += "  ·  " + plane.aligned;
        if (plane.mark) label += "    X " + value((*plane.mark)[0]) + "    Z " + value((*plane.mark)[2]);
        g.setPen(QColor(look.accent));
        g.drawText(QPointF(x, row), letter.elidedText(label, Qt::ElideRight, std::max(0., width() - x - 12)));
    } else {
        const QString hint = "Ctrl+drag X/Z    Shift+wheel Y";
        if (x + letter.horizontalAdvance(hint) + 32 < width()) {
            g.setPen(thin);
            g.drawText(QPointF(x + 12, row), hint);
        }
    }
    double right = width() - 24;
    for (const auto& [word, on] : {std::pair{"true scale", goal.mix > .5}, {"even scale", goal.mix < .5}, {"perspective", goal.view.depth > .5}, {"ortho", goal.view.depth < .5}}) {
        right -= letter.horizontalAdvance(word);
        write(right, 7 + std::round(17 * big), word, {}, word, on), right -= (QString(word) == "even scale" ? 32 : 16) * big;
    }
}

void OrbitsPane::paintEvent(QPaintEvent*) {
    QPainter g(this);
    const bool light = look.mode == "light";
    const QColor page(look.page), ink(look.ink), thin(look.thin), faint(look.faint), accent(awake ? look.accent : look.thin), quiet = mixed(faint, page, plane.y || plane.mark ? .55 : std::clamp(now.view.scale / 600., .15, .42));
    g.fillRect(rect(), page);
    g.setRenderHint(QPainter::Antialiasing, light); // the dark figure is made of whole pixels
    g.setFont(letters::font(look.small, look.scale));
    const QFontMetrics letter(g.font());
    const double big = letters::unit(look.small, look.scale);
    spots.clear();
    nearby.dots.clear();
    signHits.clear();
    auto& view = now.view;
    view.width = width(), view.height = height(), view.above = strip(), view.below = foot(), view.target = placeOf(stand, now.mix) + now.away;

    if (now.mix == 1 && view.scale < 8) return outerView(g, metresAcross());
    // A line in space, broken where it goes behind the eye.
    const auto trace = [&](int pieces, const std::function<Vec(double)>& where, const std::function<QColor(const Vec&)>& color, bool dashed = false) {
        std::optional<QPointF> before;
        for (int k = 0; k <= pieces; ++k) {
            const auto p = where(double(k) / pieces);
            const auto next = view.project(p);
            const QRectF room = QRectF(rect()).adjusted(-4e3, -4e3, 4e3, 4e3);
            const auto bare = before && next ? QRectF(*before, *next).normalized().adjusted(0, 0, 1, 1) : QRectF();
            if (before && next && !(dashed && k % 2) && bare.intersects(rect()) && room.contains(*before) && room.contains(*next)) g.setPen(color(p)), g.drawLine(*before, *next);
            before = next;
        }
    };

    // An orbit, of so many pixels. From close up it is a long way, of which little shows, so it is cut
    // into pieces where it shows, until each is as good as straight.
    const auto curve = [&](double pixels, const std::function<Vec(double)>& where, const std::function<QColor(const Vec&)>& color) {
        const QRectF room = QRectF(rect()).adjusted(-20, -20, 20, 20);
        const std::function<void(double, double, const Vec&, const Vec&, int)> piece = [&](double t0, double t1, const Vec& p0, const Vec& p1, int deep) {
            const auto a = view.project(p0), b = view.project(p1);
            const double turn = 2 * pi * (t1 - t0), bent = pixels * turn * turn / 8 * (view.depth > 0 ? 3 : 1);
            if (a && b) {
                if (!QRectF(*a, *b).normalized().adjusted(-bent - 1, -bent - 1, bent + 1, bent + 1).intersects(room)) return;
                if (bent < .15 || deep > 40) {
                    auto line = QLineF(*a, *b);
                    if (cut(line, room)) g.setPen(color(p1)), g.drawLine(line);
                    return;
                }
            } else if (deep > 8) return; // behind the eye
            const double t = (t0 + t1) / 2;
            const auto p = where(t);
            piece(t0, t, p0, p, deep + 1), piece(t, t1, p, p1, deep + 1);
        };
        for (int k = 0; k < 90; ++k) piece(k / 90., (k + 1) / 90., where(k / 90.), where((k + 1) / 90.), 0);
    };

    // The plane of reference of what one looks at, in steps of 1, 2 or 5.
    const auto scope = index.contains(stand) ? bodies[index[stand]] : Body{};
    const bool center = std::any_of(bodies.begin(), bodies.end(), [&](const Body& b) { return b.parent == stand; });
    const auto origin = placeOf(stand, now.mix);
    const double level = origin[1] + plane.y;
    // Its cells are round in au, or in km around a planet, as long as the scale is the true one.
    const bool planet = center ? !scope.parent.isEmpty() : index.contains(scope.parent) && !bodies[index[scope.parent]].parent.isEmpty();
    const double unit = planet ? 1 / (most * card::kilometers) : 1 / most; // a length of one km or au
    const double rough = 1.2 * std::max(width(), height()) / view.scale / 12 / unit, ten = std::pow(10, std::floor(std::log10(rough)));
    const double real = ten * (rough / ten < 2 ? 2 : rough / ten < 5 ? 5 : 10), cell = real * unit;
    const QString around = center ? stand : scope.parent;
    const double x0 = origin[0] + std::round((view.target[0] - origin[0]) / cell) * cell;
    const double z0 = origin[2] + std::round((view.target[2] - origin[2]) / cell) * cell;
    grid = {origin, {x0, level, z0}, cell, 20 * cell, {}};
    for (int k = -20; k <= 20; ++k)
        for (const bool along : {true, false})
            trace(40, [&](double t) { const double s = (2 * t - 1) * 20 * cell; return along ? Vec{x0 + s, level, z0 + k * cell} : Vec{x0 + k * cell, level, z0 + s}; }, [&](const Vec&) { return now.mix > .99 ? quiet : mixed(faint, page, .3); });
    // In the even scale distances are bent, so rings say how far it is.
    struct Label { QPointF at; QString text; };
    std::vector<Label> labels;
    QJsonObject marked;
    if (const auto all = steps.value(around); now.mix < .99 && !all.empty()) {
        const double one = planet ? 1 / card::kilometers : 1, from = .6 * all.front().first / one, up = 1.25 * all.back().first / one;
        std::vector<double> marks;
        for (const bool fine : {false, true}) {
            if (marks.size() > 2) break;
            marks.clear();
            for (double d = std::pow(10, std::floor(std::log10(from))); d <= up; d *= 10)
                for (const double by : {1., 2., 5.})
                    if ((fine || by == 1) && d * by >= from && d * by <= up) marks.push_back(d * by);
        }
        const auto middle = placeOf(around, now.mix);
        for (const double d : marks) {
            const double r = lengthOf(around, d * one, now.mix);
            trace(std::clamp(int(r * view.scale * .5), 180, 4000), [&](double t) { return middle + Vec{r * std::cos(2 * pi * t), 0, r * std::sin(2 * pi * t)}; }, [&](const Vec&) { return mixed(thin, page, .6 * (1 - now.mix)); }, true);
            // Its name stands where the ring is near to the viewer, to the right.
            const Vec side = view.right() * .8 + Vec{std::sin(view.yaw), 0, std::cos(view.yaw)} * .6;
            if (const auto spot = view.project(middle + side * r); spot && std::abs(std::sin(view.pitch)) > .15) labels.push_back({*spot, card::rounded(d) + (planet ? " km" : " au")});
            marked[card::rounded(d)] = r;
        }
    }

    // Below the orbits and the bodies, which have to stay clear.
    const auto signs = signsOf(stand);
    auto posts = center ? drawSigns(g, signs) : QJsonArray();

    const auto passing = link.now["passing"];
    const auto pale = [&](const QString& id) { return passing.isArray() && id != at && !passing.toArray().contains(id); };
    // Moons show once there is room for them, or when one looks at their planet.
    constexpr double least = 30;  // pixels to the outermost moon
    QHash<QString, double> room; // and to the innermost
    QHash<QString, double> reach;
    for (const auto& b : bodies) {
        const double r = sizeOf(b, now.mix) * view.scale;
        room[b.parent] = room.contains(b.parent) ? std::min(room[b.parent], r) : r, reach[b.parent] = std::max(reach.value(b.parent), r);
    }
    // A belt is a cloud of dots, a sample of its bodies, behind all else.
    QJsonArray clouds;
    for (auto& b : belts) {
        const auto middle = placeOf(b.parent, now.mix);
        const bool chosen = b.id == at || b.id == under || b.id == held;
        const auto strong = pale(b.id) ? faint : chosen ? colorOf(b.kind, light) : mixed(colorOf(b.kind, light), page, .9), weak = mixed(strong, page, .6);
        const double wide = std::round(big * std::clamp(std::min(double(width()), 1.6 * height()) / 1000, 1.5, 2.5)); // with the letters and with the pane, or they vanish on a large screen
        double least = 1e9, most_ = 0;
        // Show the catalogue extent even if no member positions are available.
        if (b.dots.empty()) {
            least = lengthOf(b.parent, b.from, now.mix);
            most_ = lengthOf(b.parent, b.to, now.mix);
            for (double r : {least, most_})
                trace(180, [&](double t) { return middle + Vec{r * std::cos(2 * pi * t), 0, r * std::sin(2 * pi * t)}; },
                      [&](const Vec&) { return weak; }, true);
        }
        b.drawn.clear();
        for (const auto& d : b.dots) {
            const auto off = d.way * std::exp((1 - now.mix) * std::log(d.even) + now.mix * std::log(d.truly));
            least = std::min(least, length(off)), most_ = std::max(most_, length(off));
            const auto spot = view.project(middle + off);
            if (!spot || !rect().contains(spot->toPoint())) continue;
            b.drawn.push_back(*spot), g.fillRect(QRectF(std::round(spot->x()), std::round(spot->y()), wide, wide), off[1] < 0 ? weak : strong);
        }
        // Its name stands where it is near to the viewer, to the left, away from the names of the rings.
        const Vec side = view.right() * -.8 + Vec{std::sin(view.yaw), 0, std::cos(view.yaw)} * .6;
        if (const auto spot = view.project(middle + side * lengthOf(b.parent, std::sqrt(b.from * b.to), now.mix))) {
            if (b.dots.empty() || b.drawn.size() > 20) labels.push_back({*spot, b.id});
            spots.push_back({b.id, {}, {}, *spot, 0, {}});
        }
        if (link.tell) {
            QJsonObject info{{"belt", b.id}, {"dots", int(b.drawn.size())},
                {"innerKm", b.from * card::kilometers}, {"outerKm", b.to * card::kilometers},
                {"population", b.data["bodies"]}, {"samples", int(b.dots.size())},
                {"from", least}, {"to", most_}, {"first", b.drawn.empty() ? QJsonArray() : QJsonArray{b.drawn[0].x(), b.drawn[0].y()}}};
            for (auto it = b.evidence.constBegin(); it != b.evidence.constEnd(); ++it) info[it.key()] = it.value();
            clouds << info;
        }
    }

    struct Shown { const Body* body; Vec place; QPointF at; double depth, size; };
    std::vector<Shown> all;
    QPolygonF feet;
    for (const auto& b : bodies) {
        if (!b.parent.isEmpty() && index.contains(b.parent) && !bodies[index[b.parent]].parent.isEmpty() && reach[b.parent] < least) continue;
        const auto middle = b.parent.isEmpty() ? Vec{} : placeOf(b.parent, now.mix);
        const double size = sizeOf(b, now.mix);
        const auto place = placeOf(b.id, now.mix);
        if (size > 0) {
            const auto over = b.id == at ? accent : pale(b.id) ? faint : thin;
            // What lies below the plane is fainter.
            curve(size * view.scale, [&](double t) { return middle + b.path.at(2 * pi * t) * size; }, [&](const Vec& p) { return p[1] < level ? mixed(over, page, .55) : over; });
        }
        if (const auto foot = view.project({place[0], level, place[2]})) feet << *foot;
        if (place[1] != level)
            trace(1, [&](double t) { return Vec{place[0], place[1] + t * (level - place[1]), place[2]}; }, [&](const Vec&) { return faint; });
        const auto spot = view.project(place);
        if (!spot) continue;
        double r = std::clamp(5 * std::pow(b.radius, .4), 4., 22.);
        if (room.contains(b.id) && (b.parent.isEmpty() || reach[b.id] >= least)) r = std::min(r, std::max(3., .45 * room[b.id])); // it leaves room for what shows around it
        if (size > 0) r = std::min(r, std::max(3., .3 * size * view.scale));
        r = std::max(r, ownSize(b, now.mix) * view.scale); // a sign for it, until it is large enough itself
        if ((b.parent.isEmpty() || b.path.known) && grid.contains(place) &&
            QRectF(0, strip(), width(), height() - strip() - foot()).contains(*spot))
            grid.heights.emplace_back(b.id, place[1] - origin[1]);
        all.push_back({&b, place, *spot, dot(place - view.target, view.toward()), r});
    }
    std::stable_sort(all.begin(), all.end(), [](const Shown& a, const Shown& b) { return a.depth < b.depth; });
    // The one below the pointer comes to the front, so that another cannot hide it.
    std::stable_partition(all.begin(), all.end(), [&](const Shown& s) { return s.body->id != under && s.body->id != held && s.body->id != stand; });
    for (const auto& s : all) {
        spots.push_back({s.body->id, {}, {}, s.at, s.size, {}});
        if (!QRectF(rect()).intersects(QRectF(s.at.x() - 5 * s.size, s.at.y() - 5 * s.size, 10 * s.size, 10 * s.size))) continue;
        // A ring lies above the equator: half of it behind the body, and half before it.
        const auto axis = s.body->path.axis;
        const auto ring = [&](int side) {
            for (const auto& one : rings.value(s.body->id)) {
                g.save(), g.translate(QPointF(std::round(s.at.x()), std::round(s.at.y())));
                g.setPen(pale(s.body->id) ? faint : colorOf(one.kind, light));
                if (one.to < 4 * s.body->radius) // one that reaches further is not drawn, as in the figure
                    for (const double edge : {one.from, one.to}) circle(g, axis, view.from(s.place), s.size * edge / s.body->radius, 0, side);
                g.restore();
            }
        };
        ring(-1);
        marker(g, s.at, s.size, s.body->kind, s.body->air, pale(s.body->id), look, axis, view.from(s.place));
        ring(1);
    }
    // Names, those nearer to the eye first. One without room is left out.
    std::vector<QRectF> taken;
    QJsonArray names; // where they are, for the test
    std::stable_sort(all.begin(), all.end(), [&](const Shown& a, const Shown& b) { return (a.body->id == at) + (a.body->id == under) != (b.body->id == at) + (b.body->id == under) ? (a.body->id == at) + (a.body->id == under) > (b.body->id == at) + (b.body->id == under) : a.depth > b.depth; });
    for (const auto& s : all) {
        const auto name = s.body->parent.isEmpty() || !s.body->id.startsWith(s.body->parent + ".") ? s.body->id : s.body->id.mid(s.body->parent.size() + 1);
        if (s.body->id == held || (held.isEmpty() && s.body->id == under)) continue; // its card says it
        double gap = s.size + (s.body->kind == "star" ? 10 : 6);
        for (const auto& one : rings.value(s.body->id)) // the name stands beside the ring, as far as that reaches to the side
            if (one.to < 4 * s.body->radius)
                for (const auto& p : orbits::around(s.body->path.axis, s.size * one.to / s.body->radius, 0)) gap = std::max(gap, dot(p, view.right()) + 5);
        // To the right of it, or to another side if somebody is there. In a crowd it is left out, and the pointer says it.
        QRectF box(s.at.x() + gap, s.at.y() - letter.height() / 2., letter.horizontalAdvance(name), letter.height());
        const auto full = [&] {
            const auto wide = box.adjusted(-2, 0, 2, 0);
            return std::any_of(taken.begin(), taken.end(), [&](const QRectF& t) { return t.intersects(wide); }) || std::any_of(all.begin(), all.end(), [&](const Shown& o) { return o.body != s.body && wide.intersects(QRectF(o.at.x() - o.size, o.at.y() - o.size, 2 * o.size, 2 * o.size)); });
        };
        if (full()) box.moveRight(s.at.x() - gap);
        if (full()) box.moveCenter(s.at - QPointF(0, gap + letter.height() / 2.));
        if (full()) box.moveCenter(s.at + QPointF(0, gap + letter.height() / 2.));
        if (full()) continue;
        taken.push_back(box);
        if (link.tell) names << QJsonArray{box.x(), box.y(), box.width(), box.height()};
        g.setPen(s.body->id == at || s.body->id == under ? ink : pale(s.body->id) ? faint : thin);
        g.drawText(QPointF(std::round(box.left()), std::round(box.top()) + letter.ascent()), name);
    }

    for (const auto& l : labels) {
        const QRectF box(l.at.x() - letter.horizontalAdvance(l.text) / 2., l.at.y() - letter.height() / 2., letter.horizontalAdvance(l.text), letter.height());
        if (std::any_of(taken.begin(), taken.end(), [&](const QRectF& t) { return t.intersects(box); })) continue;
        taken.push_back(box), g.fillRect(box.adjusted(-2, 0, 2, 0), page);
        if (link.tell) names << QJsonArray{box.x(), box.y(), box.width(), box.height()};
        g.setPen(mixed(thin, page, .8)), g.drawText(QPointF(std::round(box.left()), std::round(box.top()) + letter.ascent()), l.text);
    }
    orbits::planePoints(g, feet, ink);
    drawPlaneTools(g);
    drawReturn(g, posts, false);
    controls(g);
    const int bottom = height() - bookmarkHeight();
    const bool stars = std::any_of(signs.begin(), signs.end(), [](const Sign& s) { return s.made; });
    const bool known = std::all_of(bodies.begin(), bodies.end(), [](const Body& b) { return b.parent.isEmpty() || b.path.known; });
    const auto time = link.now["session"].toObject().value("clock").toObject();
    QString made = !known ? "Some orbits lack positions or orientations" :
        QString("Generated positions and orientations") + (stars ? "  /  sampled neighbours" : "");
    if (!time["paused"].toBool(true)) {
        const auto label = QString("Playing  %1 s  /  speed %2").arg(time["seconds"].toDouble(),0,'g',10)
                                                           .arg(time["speed"].toDouble(),0,'g',8);
        made = !known ? label + "  /  " + made : label;
    }
    g.setPen(thin), g.drawText(QPointF(24, bottom - 16), made);
    const auto measure = now.mix > .99 ? scope::distance(metresAcross()) + " across  /  cell " + card::rounded(real) + (planet ? " km" : " au") : QString();
    const double from_ = width() - 20 - 90. * big - letter.horizontalAdvance(measure);
    const QPointF cell_(from_, bottom - 16 - (from_ < 44 + letter.horizontalAdvance(made) ? std::round(17 * big) : 0));
    g.drawText(cell_, measure);
    // The axes, as they lie in the picture.
    const QPointF corner(std::round(width() - 12 - 40 * big), std::round(bottom - 6 - 40 * big));
    const std::pair<const char*, Vec> axes[] = {{"x", {1, 0, 0}}, {"y", {0, 1, 0}}, {"z", {0, 0, 1}}};
    for (const auto& [name, axis] : axes) {
        const QPointF tip(26 * dot(axis, view.right()), -26 * dot(axis, view.up()));
        const bool away = dot(axis, view.toward()) < -.02;
        g.setPen(away ? faint : ink), g.drawLine(corner, corner + tip);
        if (std::hypot(tip.x(), tip.y()) > 8) g.drawText(corner + tip * 1.4 + QPointF(-3, 4), name);
    }
    // The reticle closes around the body below the pointer, and its card stands beside it.
    for (const auto& s : all) {
        const bool stays = s.body->id == held;
        if (s.body->id != under && !stays) continue;
        const double part = stays && s.body->id != under ? 1 : std::min(1., double(closing.elapsed()) / 130), r = std::max(9., s.size + 5) + 14 * (1 - part) * (1 - part);
        g.setPen(accent);
        for (const double x_ : {-1., 1.})
            for (const double y_ : {-1., 1.}) {
                const QPointF corner_(std::round(s.at.x() + x_ * r), std::round(s.at.y() + y_ * r));
                g.drawLine(corner_, corner_ - QPointF(x_ * 5, 0)), g.drawLine(corner_, corner_ - QPointF(0, y_ * 5));
            }
        if (part < 1) QTimer::singleShot(16, this, [this] { update(); });
        if (!stays && !held.isEmpty()) continue;
        const auto drawn = card::draw(g, look, accent, s.body->data, s.at, r, QRectF(8, strip() + 2, width() - 16, height() - strip() - foot() - 4), stays ? card::waysOf(link, s.body->id, Link::View::Spatial) : std::vector<card::Way>(), {}, stays ? link.portrait(s.body->id) : QImage{});
        if (!stays) continue;
        spots.push_back({{}, {}, {}, {}, 0, drawn.box}); // nobody clicks through it
        for (const auto& way : drawn.ways) spots.push_back({{}, way.name, way.line, {}, 0, way.box, way.local});
    }
    for (const auto& b : belts) {
        const auto spot = std::find_if(spots.begin(), spots.end(), [&](const Spot& s) { return s.id == b.id && s.box.isNull(); });
        const bool stays = b.id == held;
        if (spot == spots.end() || (b.id != under && !stays) || (!stays && !held.isEmpty())) continue;
        const auto drawn = card::draw(g, look, accent, b.data, spot->middle, 9, QRectF(8, strip() + 2, width() - 16, height() - strip() - foot() - 4), stays ? card::waysOf(link, b.id, Link::View::Spatial) : std::vector<card::Way>(), {}, stays ? link.portrait(b.id) : QImage{});
        if (!stays) continue;
        spots.push_back({{}, {}, {}, {}, 0, drawn.box});
        for (const auto& way : drawn.ways) spots.push_back({{}, way.name, way.line, {}, 0, way.box, way.local});
        break;
    }
    drawBookmarks(g);
    if (!link.tell) return;
    const auto text = QJsonDocument(QJsonObject{{"orbits", at}, {"stands", stand}, {"moving", moving.isActive()}, {"yaw", view.yaw}, {"pitch", view.pitch}, {"depth", view.depth}, {"scale", view.scale}, {"true", now.mix}, {"mode", look.mode}, {"held", held}, {"under", under}, {"rings", marked}, {"cell", measure}, {"extents", extents(now)}, {"posts", posts}, {"belts", clouds}, {"names", names}, {"centred", now.centred}, {"places", reportedPlaces()}}).toJson(QJsonDocument::Compact);
    if (std::exchange(told, QString::fromUtf8(text)) != QString::fromUtf8(text)) link.tell(told);
}

QJsonArray OrbitsPane::reportedPlaces() const {
    QJsonArray places;
    for (const auto& s : spots) {
        const auto point = s.box.isNull() ? s.middle : s.box.center();
        const auto screen = mapToGlobal(point);
        QJsonObject place{{"x", point.x()}, {"y", point.y()}, {"screen", QJsonArray{screen.x(),screen.y()}}};
        if (s.box.isNull()) place["body"] = s.id, place["size"] = s.size;
        else if (s.word == "bookmark") place["bookmark"] = s.id;
        else if (s.word.isEmpty()) place["path"] = s.id;
        else place["word"] = s.word;
        places << place;
    }
    return places;
}

// A word where there is one, the last one drawn first. Or else the nearest body.
const OrbitsPane::Spot* OrbitsPane::hit(QPointF p) const {
    for (auto s = spots.rbegin(); s != spots.rend(); ++s)
        if (!s->box.isNull() && s->box.contains(p)) return &*s;
    if (p.y() >= height() - bookmarkHeight()) return nullptr;
    // The return label is above bodies and belt samples, below active cards.
    if (const auto* sign = signAt(p); sign && sign->peer && sign->id == nearby.previous) return nullptr;
    const Spot* found = nullptr;
    double least = 1e9;
    for (const auto& s : spots) {
        const double far = std::hypot(p.x() - s.middle.x(), p.y() - s.middle.y());
        if (s.box.isNull() && s.middle.y() > strip() && far <= std::max(16., s.size + 10) && far <= least) found = &s, least = far;
    }
    // Or a dot of a belt.
    for (const auto& b : belts)
        if (!found && p.y() > strip() && std::any_of(b.drawn.begin(), b.drawn.end(), [&](QPointF dot) { return std::hypot(p.x() - dot.x(), p.y() - dot.y()) < 8; }))
            for (const auto& s : spots)
                if (s.id == b.id && s.box.isNull()) found = &s;
    return found;
}

const OrbitsPane::SignHit* OrbitsPane::signAt(QPointF p) const {
    if (p.y() <= strip() || p.y() >= height() - foot() || link.now["asks"] == "body") return nullptr;
    for (auto i = signHits.rbegin(); i != signHits.rend(); ++i)
        if (i->area.containsPoint(p, Qt::OddEvenFill)) return &*i;
    return nullptr;
}

void OrbitsPane::chooseSign(SignHit sign, bool open) {
    // Callbacks can rebuild the view, so keep the target by value.
    if (sign.peer) {
        if (nearby.choose) nearby.choose(sign.id, open);
    } else if (open) send("at " + sign.id);
    else pick(sign.id);
}

void OrbitsPane::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Escape && plane.mark && held.isEmpty() && nearby.selected.isEmpty())
        return plane.mark.reset(), update();
    if (e->key() == Qt::Key_Escape && now.mix == 1 && now.view.scale < 8) {
        focusScope(scope::local);
        if (scopeChanged) scopeChanged(scope::local);
        return;
    }
    if (e->key() == Qt::Key_Escape && !nearby.selected.isEmpty() && nearby.choose)
        return nearby.choose({},false);
    if (e->key() != Qt::Key_Escape || held.isEmpty()) return e->ignore();
    pick({}); // also where the pointer still is, until it moves
}

void OrbitsPane::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton) pressed = last = e->position(), dragging = false;
}
void OrbitsPane::mouseMoveEvent(QMouseEvent* e) {
    if (!pressed) {
        const auto* spot = hit(e->position());
        const auto id = spot && spot->box.isNull() ? spot->id : QString();
        const auto* sign = spot ? nullptr : signAt(e->position());
        if (!spot && !sign && !nearby.dots.empty() && e->position().y() > strip() && e->position().y() < height() - foot()) return nearby.hover(this,e);
        if (spot && spot->word == "bookmark")
            QToolTip::showText(e->globalPosition().toPoint(), spot->id + "  ·  Double-click to centre and fit", this);
        else if (spot && spot->word == "focus")
            QToolTip::showText(e->globalPosition().toPoint(), now.centred ? "Release focus to zoom at the pointer" : "Centre and lock on " + stand, this);
        else if (sign && sign->peer && sign->id == nearby.previous)
            QToolTip::showText(e->globalPosition().toPoint(), "Double-click to return to the previous view", this);
        else if (sign) QToolTip::showText(e->globalPosition().toPoint(), sign->id +
            (sign->peer ? "  ·  Double-click to open system" : "  ·  Double-click to open parent"), this);
        else QToolTip::hideText();
        setCursor(sign || (spot && !(spot->id.isEmpty() && spot->word.isEmpty())) ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (std::exchange(under, id) != id) closing.start(), update();
        return;
    }
    const auto far = e->position() - *pressed;
    if (!dragging && std::hypot(far.x(), far.y()) <= 4) return;
    if (!dragging) dragging = true, moving.stop(), setCursor(Qt::ClosedHandCursor);
    const auto by = e->position() - *last;
    last = e->position();
    const auto stood = now.view.target = placeOf(stand, now.mix) + now.away;
    if (e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) {
        fitted = false;
        now.centred = false;
    } else if (now.centred) now.away = {};
    if (e->modifiers() & Qt::ShiftModifier) now.view.slide(by.x(), by.y());
    else if (e->modifiers() & Qt::ControlModifier) now.view.push(by.x(), by.y());
    else now.view.spin(by.x(), by.y());
    now.away = now.away + (now.view.target - stood);
    update();
}
void OrbitsPane::mouseDoubleClickEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || e->modifiers() || link.now["asks"] == "body") return;
    const auto* spot = hit(e->position());
    if (const auto* sign = signAt(e->position()); !spot && sign) return chooseSign(*sign,true);
    if (spot && spot->word == "bookmark") return openFramed(spot->id);
    if (!spot && nearby.pick(e->position(),true)) return;
    if (!spot || !spot->box.isNull() || spot->id != held || held.isEmpty()) return;
    openFramed(held);
}

void OrbitsPane::openFramed(const QString& id) {
    if (id == at) return visit(id, Bounds);
    // Let navigation save the departure camera before the focus changes.
    frameOnOpen = id;
    send("at " + id);
}

void OrbitsPane::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || !std::exchange(pressed, {})) return;
    setCursor(Qt::ArrowCursor);
    if (std::exchange(dragging, false)) return;
    const auto* spot = hit(e->position());
    if (!spot && !e->modifiers())
        if (const auto* sign = signAt(e->position())) return chooseSign(*sign,false);
    if (now.mix == 1 && now.view.scale < 8 && (!spot || spot->word.isEmpty())) {
        if (!(e->modifiers() & Qt::ControlModifier) && nearby.pick(e->position(),false)) return;
        if (!spot && !e->modifiers()) markPlane(e->position());
        if (!spot && nearby.choose) nearby.choose({},false);
        if (spot || (e->modifiers() & Qt::ControlModifier)) {
            focusScope(scope::local);
            if (scopeChanged) scopeChanged(scope::local);
        }
        return;
    }
    if (e->position().y() >= height() - bookmarkHeight()) {
        if (!spot || e->modifiers()) return;
    }
    if (e->modifiers() & Qt::ShiftModifier) return pick({}), stepOut(QString(inView(spot)));
    if (e->modifiers() & Qt::ControlModifier) {
        if (!spot || !spot->box.isNull()) return;
        // With what circles it, and then itself.
        const auto id = spot->id;
        const bool near = fitted && stand == id && shows != All;
        return pick({}), visit(id, near || !steps.contains(id) ? Alone : Main);
    }
    if (!spot) {
        if (!e->modifiers()) markPlane(e->position());
        return pick({});
    }
    const auto one = *spot; // sending may draw anew
    if (one.box.isNull() || one.word == "bookmark") {
        if (link.now["asks"].toString() == "body") {
            send(one.id);
            if (link.typing) link.typing(); // the next answer may be a word to type
            return;
        }
        return pick(one.id);
    }
    // The line says nothing if it is there already, but the view may be somewhere else.
    if (one.local) return one.local(this, mapToGlobal(one.box.bottomLeft().toPoint()));
    if (one.line == "at " + at || (one.word.isEmpty() && one.id == at)) pick({}), visit(at, Bounds);
    else if (!one.line.isEmpty()) {
        if (one.line.startsWith("at ")) {
            highlight({});
            return openFramed(one.line.mid(3));
        }
        pick({});
        send(one.line);
    }
    else if (!one.word.isEmpty()) act(one.word);
    else if (!one.id.isEmpty()) send("at " + one.id);
}
void OrbitsPane::wheelEvent(QWheelEvent* e) {
    if (e->position().y() >= height() - bookmarkHeight()) {
        const auto delta = e->angleDelta();
        const int turn = delta.y() ? delta.y() : delta.x();
        if (turn) scrollBodies(turn < 0 ? 1 : -1);
        return;
    }
    if (e->modifiers() & Qt::ShiftModifier) {
        const auto delta = e->angleDelta();
        const double turns = (delta.y() ? delta.y() : delta.x()) / 120.;
        if (!turns || !grid.cell || (moving.isActive() && now.mix != to.mix)) return e->ignore();
        plane.scroll(turns, grid.cell, now.view.scale, grid.heights);
        return update();
    }
    const double notches = e->angleDelta().y() / 120.;
    if (!notches) return e->ignore();
    // A wheel gesture may arrive before a double-click fit finishes.
    if (moving.isActive() && (now.mix != to.mix || to.centred)) now = to;
    moving.stop();
    fitted = false;
    const double factor = std::pow(e->modifiers() & Qt::ControlModifier ? 10. : 1.2, std::clamp(notches, -40., 40.));
    auto& view = now.view;
    double next = view.scale * factor;
    if (notches > 0 && (now.mix != 1 || next >= 8)) {
        const double limit = std::max(extents(now), fit(now, stand, Alone)) * 16;
        next = std::clamp(next, view.scale, std::max(view.scale, limit));
    } else if (notches < 0) {
        const double floor = now.mix == 1 ? width() * most * card::kilometers * 1000 / 1e27 : extents(now);
        next = std::max(floor, next);
        if (now.mix != 1 && next == floor) now.centred = true;
    }
    if (now.centred) {
        // Preserve even a subpixel moon offset across a trip to stellar scales.
        now.away = {};
        view.scale = next;
    } else {
        view.target = placeOf(stand, now.mix) + now.away;
        view.zoom(next / view.scale, e->position());
        now.away = view.target - placeOf(stand, now.mix);
    }
    view.target = placeOf(stand, now.mix) + now.away;
    reportScope();
    update();
}
void OrbitsPane::leaveEvent(QEvent*) {
    if (!std::exchange(under, {}).isEmpty()) update();
}
void OrbitsPane::resizeEvent(QResizeEvent* e) {
    if (fresh || e->oldSize().height() <= 0) return;
    if (moving.isActive()) now = to, moving.stop();
    if (fitted) now.view.scale = fit(now, stand, shows);
}
void OrbitsPane::contextMenuEvent(QContextMenuEvent* e) {
    QMenu menu(this);
    const auto* spot = hit(e->pos());
    if (!spot && !signAt(e->pos())) nearby.menu(menu,e->pos());
    if (spot && !spot->id.isEmpty()) link.menu(menu, spot->id, Link::View::Spatial), menu.addSeparator();
    else if (const auto* sign = signAt(e->pos()); !spot && sign) {
        menu.addSection(sign->id);
        menu.addAction(!sign->peer ? "Open parent" : sign->id == nearby.previous ? "Return to previous view" : "Open system", &menu,
                       [this, target=*sign] { chooseSign(target,true); });
        menu.addSeparator();
    }
    if (more) more(menu);
    menu.exec(e->globalPos());
}
