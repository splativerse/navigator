#include "card.h"
#include <QLocale>
#include <QMenu>
#include <algorithm>
#include <cmath>

namespace card {
static const QLocale& english() {
    static const QLocale one(QLocale::English, QLocale::UnitedStates); // with commas between thousands
    return one;
}
QString digits(double v) {
    const double size = std::abs(v);
    if (v == 0) return "0";
    if (size >= 1e6 || size < 1e-3) return QString::number(v, 'e', 2);
    return size >= 100 ? english().toString(v, 'f', 0) : QString::number(v, 'f', std::max(0, 2 - int(std::floor(std::log10(size)))));
}
QString rounded(double v) { return v >= 1 ? english().toString(v, 'f', 0) : QString::number(v, 'g', 3); }
QString distance(double au) { return au < .01 ? digits(au * kilometers) + " km" : digits(au) + " au"; }

// With the signs of the figure: * for drawn, = for what follows.
static QString said(const QJsonObject& of, const char* name, const std::function<QString(double)>& write = digits) {
    const auto o = of[name].toObject();
    const QJsonValue v = o["value"];
    if (v.isNull() || v.isUndefined()) return {};
    const auto from = o["origin"].toString();
    return (from == "drawn" ? "*" : from == "follows" ? "=" : "") + (v.isDouble() ? write(v.toDouble()) : v.toString()) + (o.contains("note") ? "?" : "");
}

std::vector<Way> destinations(const Link& link, const QString& id, const QString& spot) {
    std::vector<Way> ways;
    const auto places = link.now["worlds"].toObject()[id].toArray();
    const auto notes = link.now["placeNotes"].toObject()[id].toObject();
    const bool here = !spot.isEmpty() && (places.contains("coast") || places.contains("surface"));
    for (const auto& p : places) {
        const auto name = p.toString();
        if (name.isEmpty()) continue;
        const bool ground = name == "coast" || name == "surface";
        if (!spot.isEmpty() && (!here || (!ground && name != "orbit"))) continue;
        const bool flight = ground && here && link.now["canFly"].toBool() && link.now["shown"] == id &&
                            link.now["running"].toBool() && !link.now["loading"].toObject().contains("for");
        if (flight) ways.push_back({"Fly here", "go " + id + " " + spot + " fly", {}});
        QString label = ground ? (here ? (flight ? "Jump here" : "Travel here") : "Surface") : here ? "Orbit here" : name == "home" ? "Start" : name;
        label[0] = label[0].toUpper();
        if (!here && !notes[name].toString().isEmpty()) label += "  ·  " + notes[name].toString();
        const auto to = here && ground ? spot : here && name == "orbit" ? spot + " orbit" : name;
        ways.push_back({label, "go " + id + " " + to, {}});
    }
    return ways;
}

void fillTravel(QMenu& menu, Link& link, const QString& id) {
    for (const auto& way : destinations(link, id))
        menu.addAction(way.name, [&link, line = way.line] { link.send(line, "system"); });
}

bool partialSea(const Link& link, const QString& id) {
    for (const auto value : link.now["bodies"].toArray()) {
        const auto row = value.toObject();
        if (row["id"] != id) continue;
        const double sea = row["sea"].toObject()["value"].toDouble();
        return sea > 0 && sea < 1;
    }
    return false;
}

std::vector<Way> inspections(const Link& link, const QString& id, const QString& spot) {
    const auto command = "site " + id + " " + spot;
    std::vector<Way> ways{{"Inspect site", command, {}}};
    if (link.now["canSampleShore"].toBool() && partialSea(link, id))
        ways.push_back({"Sample 100 m radius", command + " within 100", {}});
    return ways;
}

std::vector<Way> waysOf(Link& link, const QString& id, Link::View from, const QString& spot) {
    std::vector<Way> ways;
    if (from == Link::View::Spatial) ways.push_back({"Zoom to", "at " + id, {}});
    else if (link.now["at"] != id) ways.push_back({"Open", "at " + id, {}});
    if (link.showView) {
        const bool spatial = from == Link::View::System;
        const auto to = spatial ? Link::View::Spatial : Link::View::System;
        ways.push_back({spatial ? "Spatial view" : "System view", {}, {},
                        [&link,id,to](QWidget*, QPoint) { link.showView(id, to); }});
    }
    if (!spot.isEmpty()) {
        for (auto& way : inspections(link, id, spot)) ways.push_back(std::move(way));
        for (auto& way : destinations(link, id, spot)) ways.push_back(std::move(way));
        return ways;
    }
    if (link.inspect) ways.push_back({"Inspect", {}, {}, [&link,id](QWidget*, QPoint) { link.inspect(id); }});
    if (!destinations(link,id).empty()) {
        ways.push_back({"Travel in Ray", {}, {}, [&link,id](QWidget* parent, QPoint at) {
            auto* menu = new QMenu(parent);
            menu->setAttribute(Qt::WA_DeleteOnClose);
            fillTravel(*menu, link, id);
            menu->popup(at);
        }, true});
    }
    return ways;
}

Drawn draw(QPainter& g, const Look& look, const QColor& accent, const QJsonObject& body, QPointF at, double size, const QRectF& room, std::vector<Way> ways, const std::vector<std::pair<QString, QString>>& more, const QImage& portrait) {
    g.setFont(letters::font(look.small, look.scale));
    const QFontMetrics letter(g.font());
    const auto u = [&](double figure) { return figure * letters::unit(look.small, look.scale); }; // all lengths follow the letters
    std::vector<std::pair<QString, QString>> rows;
    const auto row = [&](const QString& name, const QString& value) { if (!value.isEmpty()) rows.push_back({name, value}); };
    row(body["kind"].toString(), said(body, "class"));
    if (body["kind"] == "belt") {
        const auto au = [](double km) { return digits(km / kilometers) + " au"; };
        row("from", said(body, "inner", au)), row("to", said(body, "outer", au)), row("mass (Earth = 1)", said(body, "mass"));
        row("above 1 km", said(body, "bodies", [](double n) { return n < 1e6 ? digits(n) : digits(n / 1e6) + " million"; }));
    } else row("distance", said(body, "orbit", distance));
    if (ways.empty()) row("period", said(body, "period", [](double days) { return days < 2 ? digits(days * 24) + " h" : days < 1000 ? digits(days) + " d" : digits(days / 365.25) + " y"; }));
    row("radius", said(body, "radius", [](double earths) { return digits(std::round(earths * 6371)) + " km"; }));
    if (body["parent"].toString().isEmpty()) row("temperature", said(body, "temperature", [](double k) { return digits(k) + " K"; }));
    if (ways.empty()) row("flux (Earth = 1)", said(body, "light")), row("atmosphere", said(body, "air"));
    row("water", said(body, "water"));
    rows.insert(rows.end(), more.begin(), more.end());

    const auto parent = body["parent"].toString();
    const auto name = body["id"].toString() + (parent.isEmpty() ? QString() : "   /   " + parent);
    int left = 0, right = 0;
    double all = 0;
    for (const auto& [of, value] : rows) left = std::max(left, letter.horizontalAdvance(of)), right = std::max(right, letter.horizontalAdvance(value));
    // Browser actions stay together. Only the second row can move Ray.
    const auto travel = [](const Way& way) { return way.submenu || way.line.startsWith("go "); };
    const auto width = [&](const Way& way) { return letter.horizontalAdvance(way.name) + (way.submenu ? u(12) : 0); };
    double ray = 0;
    for (const auto& way : ways) (travel(way) ? ray : all) += width(way) + u(16);
    const double line = u(letters::line);
    const double side = portrait.isNull() ? 0 : std::min(4., double(rows.size()) + 1) * line;
    const double inset = side ? side + u(10) : 0;
    const double wide = std::max({inset + left + u(14) + right, std::max(ray, all) - u(16), inset + letter.horizontalAdvance(name)}) + u(20);
    const double high = line * (double(rows.size()) + 1 + 1.4 * ((all > 0) + (ray > 0))) + u(14);
    QRectF box(std::round(at.x() + size + u(12)), std::round(at.y() - u(20)), wide, high);
    if (box.right() > room.right()) box.moveRight(std::round(at.x() - size - u(12)));
    if (box.left() < room.left() || room.top() > at.y() + size) box.moveLeft(room.left());
    box.moveTop(std::clamp(box.top(), room.top(), std::max(room.top(), room.bottom() - high)));
    g.setPen(QColor(look.faint)), g.setBrush(QColor(look.page)), g.drawRect(box), g.setBrush(Qt::NoBrush);
    double y = box.top() + u(6) + letter.ascent();
    const double start = box.left() + u(10), x = start + inset;
    if (side) {
        g.save();
        g.setRenderHint(QPainter::SmoothPixmapTransform);
        g.drawImage(QRectF(start, box.top() + u(6), side, side), portrait);
        g.restore();
    }
    g.setPen(QColor(look.ink)), g.drawText(QPointF(x, y), name);
    for (const auto& [of, value] : rows) {
        y += line;
        g.setPen(QColor(look.thin)), g.drawText(QPointF(x, y), of);
        g.setPen(QColor(look.ink)), g.drawText(QPointF(x + left + u(14), y), value);
    }
    y += line * 1.4;
    double from = start;
    for (auto& way : ways) {
        if (travel(way) && all > 0) {
            from = start;
            y += line * 1.4;
            all = 0;
        }
        const double end = from + width(way);
        if (way.submenu) {
            g.setPen(Qt::NoPen);
            g.setBrush(accent);
            g.drawPolygon(QPolygonF{{end-u(8),y-u(5)}, {end,y-u(5)}, {end-u(4),y-u(1)}});
            g.setBrush(Qt::NoBrush);
        }
        g.setPen(QColor(look.ink)), g.drawText(QPointF(from, y), way.name);
        g.setPen(accent), g.drawLine(QPointF(from, y + u(4)), QPointF(end - 1, y + u(4)));
        way.box = QRectF(from - u(7), y - letter.ascent() - u(5), end - from + u(14), letter.height() + u(10));
        from = end + u(16);
    }
    return {box, std::move(ways)};
}
} // namespace card
