#include "reference.h"
#include "scope.h"
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include <numbers>

namespace {
constexpr double tau = 2 * std::numbers::pi;
QString idOf(const QJsonValue& item) { return item.toObject()["id"].toString(); }
QString role(const QJsonObject& item) {
    return item["component"].toString(item["morphology"].toString(item["kind"].toString())).replace('-', ' ');
}
QString across(double width) {
    return width > 0 ? scope::distance(width) + " across" : QString("Width unknown");
}
QPointF polar(double angle, double r) { return {r * std::cos(angle), r * std::sin(angle)}; }

// Schematic only. Each stroke represents one arm reported by the graph.
void spiral(QPainter& g, QPointF centre, double radius, int arms, QColor ink, QColor accent) {
    g.save();
    g.translate(centre);
    g.rotate(-19);
    g.scale(1., .74);
    for (int i = 0; i < arms; ++i) {
        for (int j = -7; j <= 7; ++j) {
            QPainterPath path;
            ink.setAlpha(142 - 16 * std::abs(j));
            g.setPen(QPen(ink, j ? 1. : 2.));
            for (int k = 0; k <= 96; ++k) {
                const double t = k / 96.;
                const auto p = polar(i*tau/arms + 3.9*t + .008*j, radius*(.24 + t*.74 + j*.011));
                if (k) path.lineTo(p);
                else path.moveTo(p);
            }
            g.drawPath(path);
        }
    }
    for (int j = 0; j < 10; ++j) {
        accent.setAlpha(180 - 17*j);
        g.setPen(accent);
        g.drawEllipse(QPointF(), (.21 + .008*j)*radius, (.03 + .009*j)*radius);
    }
    g.restore();
}
} // namespace

ReferencePane::ReferencePane(const Look& style, bool space) : look(style), spatial(space) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAccessibleName(space ? "Spatial relationships" : "System summary");
}

void ReferencePane::display(const QJsonObject& result) {
    snapshot = result;
    const auto path = result["path"].toArray();
    parentId = path.size() > 1 ? idOf(path.at(path.size() - 2)) : QString();
    selected.clear();
    targets.clear();
    view.scroll = 0;
    view.zoom = 1.;
    view.pan = {};
    update();
}
void ReferencePane::highlight(const QString& id) { selected = id; update(); }

void ReferencePane::paintEvent(QPaintEvent*) {
    targets.clear();
    const QColor ink(look.ink), thin(look.thin), faint(look.faint), accent(look.accent), page(look.page);
    const QColor blue(look.mode == "light" ? "#145d85" : "#81bddc");
    QPainter g(this);
    g.setRenderHint(QPainter::Antialiasing);
    g.fillRect(rect(), page);
    const double u = letters::unit(look.small, look.scale);
    g.scale(u, u);
    const double w = width()/u, h = height()/u;
    const auto focus = snapshot["focus"].toObject();
    const auto children = snapshot["children"].toArray(), siblings = snapshot["siblings"].toArray();
    const double span = focus["span"].toDouble();
    const auto text = [&](QRectF box, const QString& label, QColor color, bool big = false, bool centre = false) {
        g.save();
        g.scale(1/u, 1/u);
        g.setFont(letters::font(big ? look.large : look.small, look.scale));
        g.setPen(color);
        g.drawText(QRectF(box.topLeft()*u, box.size()*u), Qt::AlignVCenter | (centre ? Qt::AlignHCenter : Qt::AlignLeft),
                   g.fontMetrics().elidedText(label, Qt::ElideRight, int(box.width()*u)));
        g.restore();
    };
    const auto target = [&](QRectF box, const QString& id) {
        targets.push_back({QRectF(box.topLeft()*u, box.size()*u), id});
    };
    const double split = w > 570 ? w - std::clamp(.33*w, 244., 350.) : w*.56;
    text({16,8,split-28,35}, idOf(focus) + "  /  " + focus["kind"].toString(), ink, true);
    text({16,44,split-28,22}, across(span) + (snapshot["reason"] == "nearest" ? "   ·   nearest" : ""), blue);
    if (!parentId.isEmpty()) {
        QRectF up(split+10,10,w-split-20,30);
        text(up, "Up   /   " + parentId, selected == parentId ? accent : ink);
        target(up, parentId);
    }
    const int count = snapshot["childrenCount"].toInt();
    text({split+10,44,w-split-20,22}, QString("Children  %1    Peers  %2").arg(count).arg(snapshot["siblingsCount"].toInt()), thin);
    g.setPen(faint);
    g.drawLine(QPointF(14,73), QPointF(w-14,73));
    if (h < 134 || w < 260) return;
    const double base = h - 40;
    const double r = std::max(16., std::min(split*.414, (base-110)*.45));
    centre = QPointF(split*.50, (84+base)/2);
    const QPointF c = centre + view.pan;
    const double co = std::cos(view.yaw), si = std::sin(view.yaw), ct = std::cos(view.tilt), st = std::sin(view.tilt);
    const auto project = [&](const QJsonArray& pos, double factor) {
        const double x = pos.at(0).toDouble(), y = pos.at(1).toDouble(), z = pos.at(2).toDouble();
        return factor * QPointF(co*x-si*y, -(si*x+co*y)*st-ct*z);
    };
    const auto dot = [&](QPointF p, const QString& id, double size, QColor color) {
        if (selected == id) color = accent;
        g.setPen(QPen(color, 1.4));
        g.setBrush(page);
        g.drawEllipse(p, size, size);
        g.setBrush(Qt::NoBrush);
        if (size > 5.) g.drawEllipse(p, 2., 2.);
        target({p.x()-10,p.y()-10,20,20}, id);
    };
    g.save();
    g.setClipRect(QRectF(0,76,split,base-76));
    int arms = 0;
    for (const auto& child : children) if (child.toObject()["component"] == "arm") ++arms;
    const bool barred = !spatial && focus["morphology"] == "barred spiral";
    if (barred) spiral(g, c, r*.95, arms, blue, accent);
    else if (!spatial && focus["morphology"] == "diffuse") {
        // A texture in the schematic, never a source of selectable stars.
        for (int i = 1; i <= 1500; ++i) {
            auto spot = polar(i*2.399963, r*i/1500.);
            spot.setY(spot.y()*.72);
            g.setPen(i % 5 == 0 ? blue : faint);
            g.drawPoint(c + spot);
        }
    }
    else if (spatial && span > 0) {
        g.setPen(QPen(faint, 1.));
        for (int k = 1; k <= 4; ++k) g.drawEllipse(c, k*r*view.zoom/4, k*r*view.zoom*std::abs(st)/4);
        for (int i = 0; i < 12; ++i) {
            const double a = tau*i/12+view.yaw;
            g.drawLine(c, c + r*view.zoom*QPointF(std::cos(a), std::sin(a)*st));
        }
        g.setPen(thin);
        g.drawLine(c-QPointF(5,0), c+QPointF(5,0));
        g.drawLine(c-QPointF(0,5), c+QPointF(0,5));
    } else if (!spatial) {
        g.setPen(faint);
        for (int i = 1; i <= 3; ++i) g.drawEllipse(c, r*i*.32, r*i*.32);
        text({c.x()-r*.57,c.y()-14,r*1.14,28}, idOf(focus), ink, false, true);
    } else text({12,c.y()-14,split-24,28}, "No measured frame", thin, false, true);
    const int shown = std::min(10, int(children.size()));
    int arm = 0;
    for (int i = 0; i < children.size(); ++i) {
        const auto item = children[i].toObject();
        const auto offset = item["offset"].toArray();
        QPointF p;
        double radius = 4.;
        if (spatial) {
            if (span <= 0 || offset.size() != 3) continue;
            const double factor = 2*r*view.zoom/span;
            p = c + project(offset, factor);
            if (p.x() < 0 || p.x() > split || p.y() < 84 || p.y() > base) continue;
            const auto foot = c + project({offset.at(0), offset.at(1), 0}, factor);
            g.setPen(thin);
            g.drawLine(p, foot);
            radius = std::clamp(item["span"].toDouble()*factor*.5, 3.5, r);
        } else {
            if (i >= shown) continue;
            p = c + polar(-tau*.25+tau*i/shown,r*.78);
            if (barred && item["component"] == "core") p = c;
            else if (barred && item["component"] == "arm") {
                auto v = polar(tau*arm++/arms + 2.75, .71*r);
                v.setY(v.y()*.74);
                p = c + QTransform().rotate(-19).map(v);
            } else if (!barred) {
                g.setPen(faint);
                g.drawLine(c+(p-c)*.38,p);
            }
        }
        const auto id = idOf(item);
        dot(p,id,radius,blue);
        if (i < 10 || id == selected) {
            QRectF label(std::clamp(p.x()-52, 4., split-108), p.y()+9, 104, 20);
            g.fillRect(label, QColor::fromRgb(page.red(),page.green(),page.blue(),165));
            text(label, id, id == selected ? accent : ink, false, true);
            target(label, id);
        }
    }
    g.restore();
    if (spatial && span > 0)
        text({12,base-23,split-22,22}, "Grid diameter   " + scope::distance(span/view.zoom), thin);
    else if (!spatial)
        text({12,base-23,split-22,22}, "Schematic   /   " + role(focus), thin);
    double y = 86;
    const double x = split+10, right = w-x-12;
    if (!spatial) {
        QStringList facts;
        for (const auto key : {"morphology", "component", "asset", "phase"})
            if (focus.contains(key)) facts << focus[key].toString();
        if (focus.contains("ageGyr")) facts << QString::number(focus["ageGyr"].toDouble(), 'g', 4) + " Gyr";
        if (focus.contains("orbits")) facts << "Orbits " + focus["orbits"].toString();
        for (const auto& fact : facts) {
            if (y+56 >= base) break;
            text({x,y,right,24}, fact, blue);
            y += 25;
        }
    } else {
        const auto widths = snapshot["spans"].toArray();
        const double parent = widths.at(widths.size()-2).toDouble();
        if (parent > 0 && y+155 < base && focus["offset"].isArray()) {
            text({x,y,right,22}, parentId + "   /   " + across(parent), thin);
            const QPointF mid(x+right*.5,y+81);
            g.setPen(faint);
            g.drawEllipse(mid, 53., 53.*std::abs(st));
            for (const auto& value : siblings) {
                const auto peer = value.toObject();
                if (peer["offset"].isArray()) dot(mid + project(peer["offset"].toArray(),106/parent), idOf(peer),3.,blue);
            }
            dot(mid + project(focus["offset"].toArray(),106/parent),idOf(focus),4.,accent);
            y += 144;
        }
    }
    auto rows = children;
    for (const auto& peer : siblings) rows.append(peer);
    const int capacity = std::max(1, int((base-y-25)/29));
    listStart = split*u;
    canScroll = rows.size() > capacity;
    view.scroll = std::clamp(view.scroll, 0, std::max(0,int(rows.size())-capacity));
    if (canScroll) {
        text({x,y,right,22}, QString("Rows %1–%2 of %3").arg(view.scroll+1).arg(view.scroll+capacity).arg(rows.size()), thin);
    } else text({x,y,right,22}, "Children (+)   /   Peers (=)", thin);
    y += 23;
    for (int i = view.scroll; i < std::min(int(rows.size()), view.scroll+capacity); ++i) {
        const auto row = rows[i].toObject();
        const auto id = idOf(row);
        const bool on = id == selected;
        QRectF box(x,y,right,28);
        if (on) g.fillRect(box, faint);
        text({x+3,y,right*.43,28}, (i < children.size() ? "+ " : "= ") + id, on ? accent : ink);
        const auto info = spatial ? (row.contains("offset") ? across(row["span"].toDouble()) : "Unplaced") : role(row);
        text({x+right*.45,y,right*.55,28}, info, on ? ink : thin);
        target(box,id);
        y += 29;
    }
    g.setPen(faint);
    g.drawLine(QPointF(14,base), QPointF(w-14,base));
    text({14,base+5,w-28,29}, spatial ? "Drag to turn   /   Wheel on a marker to enter   /   Esc clears selection" :
        "Select to highlight   /   Double-click to enter   /   Esc clears selection", thin);
}

QString ReferencePane::hit(QPointF at) const {
    for (auto i = targets.rbegin(); i != targets.rend(); ++i)
        if (i->box.contains(at)) return i->id;
    return {};
}
void ReferencePane::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    last = e->position();
    const auto id = hit(last);
    if (!parentId.isEmpty() && id == parentId && browse) return browse(id);
    turning = spatial && id.isEmpty();
    if (select) select(id);
}
void ReferencePane::mouseMoveEvent(QMouseEvent* e) {
    if (turning && (e->buttons() & Qt::LeftButton)) {
        const auto d = e->position() - last;
        view.yaw += d.x()*.008;
        view.tilt = std::clamp(view.tilt - d.y()*.008, -1.57, 1.57);
        last = e->position();
        update();
    }
    const auto id = hit(e->position());
    setCursor(!id.isEmpty() ? Qt::PointingHandCursor : spatial ? Qt::OpenHandCursor : Qt::ArrowCursor);
    if (toolTip() != id) setToolTip(id);
}
void ReferencePane::mouseDoubleClickEvent(QMouseEvent* e) {
    const auto id = hit(e->position());
    if (e->button() == Qt::LeftButton && !id.isEmpty() && browse) browse(id);
}
void ReferencePane::contextMenuEvent(QContextMenuEvent* e) {
    const auto id = hit(e->pos());
    QMenu menu;
    if (!id.isEmpty()) menu.addAction("Open " + id, this, [this,id] { browse(id); });
    if (!parentId.isEmpty()) menu.addAction("Up to " + parentId, this, [this] { browse(parentId); });
    menu.addAction("Return to local system", this, [this] { back(); });
    menu.exec(e->globalPos());
}
void ReferencePane::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Escape && select) return select({});
    if (e->key() == Qt::Key_Backspace && !parentId.isEmpty() && browse) return browse(parentId);
    if (e->key() == Qt::Key_Return && !selected.isEmpty() && browse) return browse(selected);
    QWidget::keyPressEvent(e);
}
void ReferencePane::wheelEvent(QWheelEvent* e) {
    const int dy = e->angleDelta().y();
    if (!dy) return;
    const auto id = hit(e->position());
    if (e->position().x() >= listStart && canScroll) {
        view.scroll += dy < 0 ? 1 : -1;
    } else if (spatial) {
        if (dy > 0 && !id.isEmpty() && browse) return browse(id);
        if (dy < 0 && view.zoom <= 1. && !parentId.isEmpty() && browse) return browse(parentId);
        const auto next = std::clamp(view.zoom * std::pow(1.25, dy/120.), 1., 32.);
        const auto pointer = e->position()/letters::unit(look.small, look.scale) - centre;
        view.pan = next == 1. ? QPointF() : pointer - (pointer - view.pan) * (next / view.zoom);
        view.zoom = next;
    } else view.scroll += dy < 0 ? 1 : -1;
    update();
}
