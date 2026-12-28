#include "reference.h"
#include "plane_points.h"
#include "scope.h"
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>

#include <QWheelEvent>
#include <numbers>

namespace {
constexpr double tau = 2 * std::numbers::pi;
QString idOf(const QJsonValue& item) { return item.toObject()["id"].toString(); }
QJsonArray placement(const QJsonObject& child, bool spatial) {
    // The provider chooses a common centre. Parent and peer insets
    // continue to use unshifted offsets in their enclosing frame.
    return child[spatial && child.contains("relative") ? "relative" : "offset"].toArray();
}
QString role(const QJsonObject& item) {
    return item["component"].toString(item["morphology"].toString(item["kind"].toString())).replace('-', ' ');
}
QString across(double width) {
    return width > 0 ? scope::distance(width) + " across" : QString("Width unknown");
}
QPointF polar(double angle, double r) { return {r * std::cos(angle), r * std::sin(angle)}; }

} // namespace

ReferencePane::ReferencePane(const Look& style, bool space) : look(style), spatial(space) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAccessibleName(space ? "Spatial relationships" : "System summary");
}

void ReferencePane::display(const QJsonObject& result) {
    snapshot = result;
    const auto focus = result["focus"].toObject();
    frameSpan = focus["span"].toDouble();
    // Include complete child bounds even if the authored span is too small.
    for (const auto& value : result["children"].toArray()) {
        const auto child = value.toObject();
        const auto p = placement(child,spatial);
        if (p.size() == 3)
            frameSpan = std::max(frameSpan, 2*std::hypot(p[0].toDouble(),p[1].toDouble(),p[2].toDouble()) +
                                 std::max(0.,child["span"].toDouble()));
    }
    tracers.clear();
    medianRadius = 0;
    const auto field = result["density"].toObject();
    if (field["unit"] == "m" && field["frame"] == focus["id"] && frameSpan > 0) {
        const auto names = field["components"].toArray();
        for (const auto& row : field["points"].toArray()) {
            const auto p = row.toArray();
            if (p.size()!=4 || !p[0].isDouble() || !p[1].isDouble() || !p[2].isDouble()) continue;
            tracers.push_back({{p[0].toDouble(),p[1].toDouble(),p[2].toDouble()},names.at(p[3].toInt()).toString()});
        }
        medianRadius = field["sampleMedianRadius"].toDouble();
    }
    const auto path = result["path"].toArray();
    parentId = path.size() > 1 ? idOf(path.at(path.size() - 2)) : QString();
    selected.clear();
    targets.clear();
    view.scroll = 0;
    view.zoom = 1.;
    view.pan = {};
    view.offset = {};
    view.plane = {};
    turning = false;
    update();
}
void ReferencePane::highlight(const QString& id) { selected = id; update(); }

void ReferencePane::paintEvent(QPaintEvent*) {
    targets.clear();
    field = reset = {};
    heights.clear();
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
    const double span = frameSpan;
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
    const auto reference = spatial ? idOf(snapshot["reference"]) : QString();
    const auto origin = reference.isEmpty() ? idOf(focus) : reference;
    text({16,44,split-28,22}, across(span) + (snapshot["reason"] == "nearest" ? "   ·   nearest" : "")
        + (reference.isEmpty() ? QString() : "   ·   zero at " + reference), blue);
    const int count = snapshot["childrenCount"].toInt();
    text({split+10,44,w-split-20,22}, QString("Children  %1    Peers  %2").arg(count).arg(snapshot["siblingsCount"].toInt()), thin);
    g.setPen(faint);
    g.drawLine(QPointF(14,73), QPointF(w-14,73));
    if (h < 134 || w < 260) return;
    const double base = h - 40;
    const double r = std::max(16., std::min(split*.414, (base-110)*.45));
    centre = QPointF(split*.50, (84+base)/2);
    const double st = std::sin(view.tilt);
    const double factor = span > 0 ? 2*r*view.zoom/span : 1.;
    projection = {-view.yaw, view.tilt, view.offset, factor, 0, centre.x()*2, centre.y()*2};
    const auto screen = [&](orbits::Vec point) { return *projection.project(point) + view.pan; };
    const QPointF c = screen({});
    // The atlas authors its disc in the first two axes, with the third
    // pointing north. Rotate into the shared Y-up display frame once.
    const auto axes = [](const QJsonArray& a) -> orbits::Vec {
        return {a.at(0).toDouble(), a.at(2).toDouble(), -a.at(1).toDouble()};
    };
    const auto project = [&](const QJsonArray& pos, double scale) {
        const auto v = axes(pos);
        return scale * QPointF(orbits::dot(v,projection.right()),-orbits::dot(v,projection.up()));
    };
    const auto dot = [&](QPointF p, const QString& id, double size, QColor color) {
        if (selected == id) color = accent;
        g.setPen(QPen(color, 1.4));
        g.setBrush(page);
        g.drawEllipse(p, size, size);
        g.setBrush(Qt::NoBrush);
        if (size > 5.) g.drawEllipse(p, 2., 2.);
        const double pick = std::max(10.,size);
        target({p.x()-pick,p.y()-pick,2*pick,2*pick}, id);
        targets.back().radius = pick*u;
    };
    g.save();
    g.setClipRect(QRectF(0,76,split,base-76));
    QPolygonF feet;
    if (spatial && span > 0) {
        radius = span / 2;
        field = QRectF(0, 76*u, split*u, (base-100)*u);
        const auto raised = screen({0,view.plane.y,0});
        g.setClipRect(QRectF(0,76,split,base-100));
        g.setPen(QPen(faint, 1.));
        for (int k = 1; k <= 4; ++k) g.drawEllipse(raised, k*r*view.zoom/4, k*r*view.zoom*std::abs(st)/4);
        for (int i = 0; i < 12; ++i) {
            const double a = tau*i/12+view.yaw;
            g.drawLine(raised, raised + r*view.zoom*QPointF(std::cos(a), std::sin(a)*st));
        }
        g.setPen(thin);
        g.drawLine(c-QPointF(5,0), c+QPointF(5,0));
        g.drawLine(c-QPointF(0,5), c+QPointF(0,5));
        if (field.contains(c*u)) heights.emplace_back(origin, 0);
        if (view.plane.aligned == origin) g.setPen(accent), g.drawEllipse(c, 9., 9.);
        if (view.plane.y) g.drawLine(c,raised);
        feet << raised;
    } else if (!spatial && tracers.empty()) {
        g.setPen(faint);
        for (int i = 1; i <= 3; ++i) g.drawEllipse(c, r*i*.32, r*i*.32);
        text({c.x()-r*.57,c.y()-14,r*1.14,28}, idOf(focus), ink, false, true);
    } else if (spatial) text({12,c.y()-14,split-24,28}, "No measured frame", thin, false, true);
    if (!tracers.empty()) {
        // The two views project one provider sample. A tracer is a hint
        // about a distribution, never an invented star or travel target.
        std::array<QPolygonF,3> batches;
        for (const auto& t : tracers) {
            const auto& a = t.offset;
            const auto p = spatial ? screen({a[0],a[2],-a[1]}) : c + factor*QPointF(a[0],-a[1]);
            const int group = t.component.isEmpty() ? 0 : t.component == selected ? 2 : 1;
            batches[group].push_back(p);
            if (group && (!spatial || field.contains(p*u))) target({p.x()-3,p.y()-3,6,6}, t.component);
        }
        const std::array<QColor,3> colours{thin,blue,accent};
        for (int i=0;i<3;++i) {
            auto color = colours[i];
            color.setAlpha(i==0 ? 115 : i==1 ? 175 : 255);
            g.setPen(QPen(color,i==2 ? 2.4 : 1.6,Qt::SolidLine,Qt::RoundCap));
            g.drawPoints(batches[i]);
        }
    }
    const int shown = std::min(10, int(children.size()));
    const QFontMetrics labels(letters::font(look.small,look.scale));
    for (int i = 0; i < children.size(); ++i) {
        const auto item = children[i].toObject();
        const auto offset = placement(item,spatial);
        QPointF p;
        double radius = 4.;
        if (spatial) {
            if (span <= 0 || offset.size() != 3) continue;
            const auto point = axes(offset);
            p = screen(point);
            if (!field.contains(p*u)) continue;
            if (idOf(item) != origin && std::hypot(point[0],point[2]) <= span/2)
                heights.emplace_back(idOf(item),point[1]);
            const auto foot = screen({point[0],view.plane.y,point[2]});
            g.setPen(thin);
            g.drawLine(p, foot);
            feet << foot;
            if (tracers.empty()) radius = std::clamp(item["span"].toDouble()*factor*.5, 3.5, r);
        } else {
            if (i >= shown) continue;
            if (!tracers.empty()) {
                if (offset.size() != 3) continue;
                p = c + factor*QPointF(offset[0].toDouble(),-offset[1].toDouble());
            } else {
                p = c + polar(-tau*.25+tau*i/shown,r*.78);
                g.setPen(faint);
                g.drawLine(c+(p-c)*.38,p);
            }
        }
        const auto id = idOf(item);
        dot(p,id,radius,blue);
        if (spatial && view.plane.aligned == id) g.setPen(accent), g.drawEllipse(p,radius+4,radius+4);
        if (i < 10 || id == selected) {
            const double below = p.y() + std::max(9.,radius+5);
            const double top = spatial && below + 20 > base-24 ? p.y()-radius-25 : below;
            // Short names near a common origin need only their own background.
            const double width = std::clamp(labels.horizontalAdvance(id)/u+4., 20., 104.);
            QRectF label(std::clamp(p.x()-width/2, 4., split-width-4), top, width, 20);
            g.fillRect(label, QColor::fromRgb(page.red(),page.green(),page.blue(),165));
            text(label, id, id == selected ? accent : ink, false, true);
            target(label, id);
        }
    }
    orbits::planePoints(g, feet, ink);
    if (spatial && view.plane.mark) {
        const auto mark = *view.plane.mark;
        const auto p = screen(mark);
        g.setPen(QPen(accent, 1, Qt::DashLine));
        g.drawLine(p,screen({mark[0],0,mark[2]}));
        g.setPen(QPen(accent,1.5));
        g.drawEllipse(p,5.,5.);
        g.drawLine(p-QPointF(11,0),p+QPointF(11,0));
        g.drawLine(p-QPointF(0,11),p+QPointF(0,11));
    }
    g.restore();
    if (spatial && span > 0 && (view.plane.mark || view.plane.y || !view.plane.aligned.isEmpty())) {
        reset = QRectF(10*u,(base-24)*u,62*u,24*u);
        text({12,base-23,60,22}, "reset Y", thin);
        const auto measure = [](double v) {
            if (v == 0) return QString("0");
            return (v < 0 ? "−" : "") + scope::distance(std::abs(v));
        };
        auto label = "Y " + measure(view.plane.y) + "  " + view.plane.aligned;
        if (view.plane.mark) label += "   X " + measure((*view.plane.mark)[0]) + "   Z " + measure((*view.plane.mark)[2]);
        text({80,base-23,split-85,22}, label, accent);
    } else if (spatial && span > 0)
        text({12,base-23,split-22,22}, "Grid diameter   " + scope::distance(span), thin);
    else if (!tracers.empty())
        text({12,base-23,split-22,22}, QString("Model sample   /   %1 tracers").arg(tracers.size()),thin);
    else if (!spatial)
        text({12,base-23,split-22,22}, "Schematic   /   " + role(focus), thin);
    double y = 86;
    const double x = split+10, right = w-x-12;
    if (!spatial) {
        QStringList facts;
        for (const auto key : {"morphology", "component", "asset", "phase"})
            if (focus.contains(key)) facts << focus[key].toString();
        if (focus.contains("ageGyr")) facts << QString::number(focus["ageGyr"].toDouble(), 'g', 4) + " Gyr";
        if (medianRadius > 0) facts << "Half the sample within " + scope::distance(medianRadius);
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
        const auto info = !spatial || (id == reference && !row.contains("span")) ? role(row)
                         : row.contains("offset") ? across(row["span"].toDouble()) : "Unplaced";
        text({x+right*.45,y,right*.55,28}, info, on ? ink : thin);
        target(box,id);
        y += 29;
    }
    g.setPen(faint);
    g.drawLine(QPointF(14,base), QPointF(w-14,base));
    text({14,base+5,w-28,29}, spatial ? "Drag to turn   /   Ctrl+drag X/Z   /   Shift+wheel Y   /   Wheel on a marker to enter" :
        "Select to highlight   /   Double-click to enter   /   Esc clears selection", thin);
}

QString ReferencePane::hit(QPointF at) const {
    for (auto i = targets.rbegin(); i != targets.rend(); ++i)
        if (i->box.contains(at) && (!i->radius || QLineF(at,i->box.center()).length() <= i->radius)) return i->id;
    return {};
}
void ReferencePane::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    pressed = last = e->position();
    turning = dragged = false;
    if (reset.contains(last)) return view.plane.reset(), update();
    const auto id = hit(last);
    turning = field.contains(last) && (id.isEmpty() || (e->modifiers() & Qt::ControlModifier));
    if (!turning && select) select(id);
}
void ReferencePane::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || !std::exchange(turning,false) || dragged || e->modifiers()) return;
    if (!field.contains(e->position()) || !hit(e->position()).isEmpty()) return;
    const auto at = e->position()/letters::unit(look.small,look.scale) - view.pan;
    const auto mark = projection.onPlane(at,view.plane.y);
    if (mark && std::hypot((*mark)[0],(*mark)[2]) <= radius) {
        view.plane.mark = *mark;
        (*view.plane.mark)[1] = view.plane.y;
        update();
    }
    if (select) select({});
}
void ReferencePane::mouseMoveEvent(QMouseEvent* e) {
    if (turning && (e->buttons() & Qt::LeftButton)) {
        if (!dragged && (e->position()-pressed).manhattanLength() <= 4) return;
        dragged = true;
        const auto d = (e->position() - last)/letters::unit(look.small,look.scale);
        if (e->modifiers() & Qt::ControlModifier) {
            projection.target = view.offset;
            projection.push(d.x(),d.y());
            view.offset = projection.target;
        } else {
            view.yaw += d.x()*.008;
            view.tilt = std::clamp(view.tilt - d.y()*.008, -1.57, 1.57);
        }
        last = e->position();
        update();
    }
    const auto id = hit(e->position());
    setCursor(!id.isEmpty() || reset.contains(e->position()) ? Qt::PointingHandCursor : spatial ? Qt::OpenHandCursor : Qt::ArrowCursor);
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
    menu.addAction("Return to local system", this, [this] { back(); });
    menu.exec(e->globalPos());
}
void ReferencePane::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Escape && selected.isEmpty() && view.plane.mark)
        return view.plane.mark.reset(), update();
    if (e->key() == Qt::Key_Escape && select) return select({});
    if (e->key() == Qt::Key_Backspace && !parentId.isEmpty() && browse) return browse(parentId);
    if (e->key() == Qt::Key_Return && !selected.isEmpty() && browse) return browse(selected);
    QWidget::keyPressEvent(e);
}
void ReferencePane::wheelEvent(QWheelEvent* e) {
    if (field.contains(e->position()) && (e->modifiers() & Qt::ShiftModifier)) {
        const auto d = e->angleDelta();
        if (!d.isNull()) view.plane.scroll((d.y() ? d.y() : d.x())/120.,radius/4,projection.scale,heights);
        return update();
    }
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
