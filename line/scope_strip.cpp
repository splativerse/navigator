#include "scope_strip.h"
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>
#include <QWheelEvent>

ScopeAxis::ScopeAxis(Link& source, const Look& style) : link(source), look(style) {
    setAccessibleName("Scopes and powers of ten in metres");
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    link.listeners.push_back([this](const QJsonObject& event) {
        const auto key = event["changed"].toString();
        if (event.contains("now") || key == "at" || key == "bodies" || key == "seed")
            follow(key == "seed" || event.contains("now"));
    });
    follow(true);
}

void ScopeAxis::follow(bool reset) {
    if (browsing) return;
    current = link.now["at"].toString();
    QHash<QString, QJsonObject> bodies;
    for (const auto& item : link.now["bodies"].toArray()) {
        const auto body = item.toObject();
        bodies.insert(body["id"].toString(), body);
    }
    // Keep the visited branch when moving up so the return trip is one click.
    const auto path = [&](QString id) {
        QStringList route;
        while (bodies.contains(id) && !route.contains(id)) {
            route << id;
            id = bodies.value(id)["parent"].toString();
        }
        return route;
    };
    if (reset || branch.isEmpty()) branch = path(current);
    else {
        branch = path(branch.first());
        if (!branch.contains(current)) branch = path(current);
    }
    marks.clear();
    hovered = -1;
    for (int n = scope::first; n <= scope::reality; ++n) {
        QString name;
        for (const auto& stop : scope::levels)
            if (stop.power == n) name = stop.name;
        marks.push_back({n, name, n == scope::local && !branch.isEmpty() ? branch.last() : QString(), {}, {}});
    }
    for (int i = 0; i + 1 < branch.size(); ++i) {
        const auto& id = branch[i];
        const auto radius = bodies.value(id)["radius"].toObject();
        const auto diameter = radius["unit"] == "earth" ? radius["value"].toDouble() * 12742000. : 0.;
        if (diameter <= 0) continue;
        const int n = std::clamp(int(std::round(std::log10(diameter))), scope::first, scope::local - 1);
        auto m = std::find_if(marks.begin(), marks.end(), [n](const Mark& mark) { return mark.power == n; });
        if (m->object.isEmpty()) m->object = m->name = id;
        else marks.insert(m + 1, Mark{n, id, id, {}, {}});
    }
    refresh();
}

void ScopeAxis::frame(const QJsonObject& snapshot) {
    browsing = !snapshot.isEmpty();
    if (!browsing) {
        route = spans = {};
        follow(false);
        return;
    }
    const auto path = snapshot["path"].toArray();
    current = snapshot["focus"].toObject()["id"].toString();
    if (snapshot["reason"] == "nearest" || path.size() > route.size() || route.at(path.size()-1) != path.last()) {
        route = path;
        spans = snapshot["spans"].toArray();
    }
    marks.clear();
    hovered = -1;
    for (int n = scope::first; n <= scope::reality; ++n) {
        QString name;
        for (const auto& stop : scope::levels)
            if (stop.power == n) name = stop.name;
        marks.push_back({n, name, {}, {}, {}});
    }
    for (int i = 0; i < route.size(); ++i) {
        const auto node = route.at(i).toObject();
        const auto id = node["id"].toString();
        const auto span = spans.at(i).toDouble();
        if (span <= 0) continue;
        const int n = std::clamp(int(std::round(std::log10(span))), scope::first, scope::reality);
        const auto m = std::find_if(marks.begin(), marks.end(), [n](const Mark& a) { return a.power == n; });
        const auto name = i == 0 ? QString("Reality") : id;
        if (m->object.isEmpty()) m->object = id, m->name = name;
        else marks.insert(m+1, Mark{n, name, id, {}, {}});
    }
    refresh();
    mark(scope::local, false);
}

void ScopeAxis::refresh() {
    setFont(letters::font(look.small, look.scale));
    setFixedHeight(std::lround(46 * letters::unit(look.small, look.scale)));
    arrange();
    update();
}

void ScopeAxis::arrange() {
    const double u = letters::unit(look.small, look.scale);
    const auto fm = fontMetrics();
    const auto size = [&](const Mark& m) { return std::max(15. * u, fm.horizontalAdvance(m.name) + 12.*u); };
    double need = 72*u;
    for (const auto& m : marks) need += size(m);
    setMinimumWidth(int(std::ceil(need)));
    const double extra = std::max(0., width() - need) / marks.size();
    double x = 60*u;
    for (auto& m : marks) {
        const double dx = size(m) + extra;
        m.label = {x, 0, dx, 22*u};
        m.tick = {x, 22*u, dx, 24*u};
        x += dx;
    }
}

bool ScopeAxis::active(const Mark& m) const {
    if (browsing) return m.object == current;
    if (!measured && power == scope::local)
        return current.isEmpty() ? m.power == scope::local : m.object == current;
    return m.power == power;
}

void ScopeAxis::mark(int exponent, bool comparison) {
    power = exponent;
    measured = comparison;
    for (const auto& m : marks)
        if (active(m) && reveal) { reveal(int(m.tick.center().x())); break; }
    update();
}

void ScopeAxis::paintEvent(QPaintEvent*) {
    QPainter g(this);
    const double u = letters::unit(look.small, look.scale);
    const QColor accent(look.accent), faint(look.faint), thin(look.thin), ink(look.ink);
    g.fillRect(rect(), QColor(look.page));
    const bool atlas = link.now.value("graph").toObject()["profile"] == "atlas";
    g.setPen(atlas || browsing ? accent : thin);
    g.drawText(QRectF(3*u, 0, 54*u, height()), Qt::AlignCenter, browsing ? "Local" : atlas ? "Atlas" : "10^n m");
    g.setPen(faint);
    g.drawLine(QPointF(60*u, 24*u), QPointF(width()-12*u, 24*u));
    for (int i = 0; i < int(marks.size()); ++i) {
        const auto& m = marks[i];
        const bool on = active(m);
        const double x = std::round(m.tick.center().x());
        g.setPen(on ? accent : browsing && m.object.isEmpty() ? faint : hovered == i || !m.object.isEmpty() ? ink : thin);
        g.drawText(m.label, Qt::AlignCenter, m.name);
        if (!m.name.isEmpty() || on || hovered == i || (m.power % 3 == 0 && m.tick.width() > 21*u))
            g.drawText(m.tick.translated(0, 3*u), Qt::AlignCenter, QString::number(m.power));
        if (on) g.fillRect(QRectF(x-3*u, 21*u, 6*u, 6*u), accent);
        else g.drawLine(QPointF(x, (m.name.isEmpty() ? 22 : 20)*u), QPointF(x, 27*u));
    }
}

int ScopeAxis::hit(QPointF at) const {
    for (int i = 0; i < int(marks.size()); ++i)
        if (marks[i].tick.contains(at) || marks[i].label.contains(at)) return i;
    return -1;
}
void ScopeAxis::mouseMoveEvent(QMouseEvent* e) {
    const int i = hit(e->position());
    if (hovered != i) hovered = i, update();
    if (i < 0) return setToolTip(browsing ? "Return to local system" :
        link.now.value("graph").toObject()["profile"] == "atlas" ? "Nearest atlas frame at the origin" : "Powers of ten in metres");
    if (browsing && marks[i].object.isEmpty()) return setToolTip("Outside the selected path");
    const auto& m = marks[i];
    const QString tip = !m.object.isEmpty() && m.label.contains(e->position()) ? "Focus " + m.object :
        QString("10^%1 m  /  %2 across").arg(m.power).arg(scope::distance(std::pow(10., m.power)));
    if (tip != toolTip()) setToolTip(tip);
}
void ScopeAxis::leaveEvent(QEvent*) { hovered = -1; update(); }
void ScopeAxis::mousePressEvent(QMouseEvent* e) {
    const int i = hit(e->position());
    if (e->button() != Qt::LeftButton) return e->ignore();
    if (i < 0) {
        if (e->position().x() >= 60*letters::unit(look.small, look.scale)) return;
        if (browsing && local) return local();
        if (link.now.value("graph").toObject()["profile"] == "atlas") link.send("graph near any 0 0 0", "system");
        return;
    }
    if (browsing) {
        if (browse && !marks[i].object.isEmpty()) browse(marks[i].object);
        return;
    }
    const auto& m = marks[i];
    if (m.label.contains(e->position()) && !m.object.isEmpty()) {
        if (m.object != current) link.send("at " + m.object, "system");
        if (select) select(scope::local);
    } else if (m.power >= scope::region && select) select(m.power);
    else if (reference) reference(m.power);
}
void ScopeAxis::wheelEvent(QWheelEvent* e) {
    wheel += e->angleDelta().y();
    if (browsing) {
        for (int i = 0; i < route.size() && wheel / 120; ++i) {
            if (route.at(i).toObject()["id"] != current) continue;
            const auto id = route.at(i - wheel / 120).toObject()["id"].toString();
            if (!id.isEmpty() && browse) browse(id);
        }
        wheel %= 120;
        return;
    }
    int n = power;
    for (const auto& m : marks)
        if (active(m)) { n = m.power; break; }
    if (reference && wheel / 120) reference(std::clamp(n + wheel / 120, scope::first, scope::reality));
    wheel %= 120;
    e->accept();
}

ScopeStrip::ScopeStrip(Link& link, QWidget* view, const Look& style)
    : look(style), trail(new GraphTrail(link)), rail(new QScrollArea), axis(new ScopeAxis(link, style)) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    rail->setFrameShape(QFrame::NoFrame);
    rail->setWidgetResizable(true);
    rail->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    rail->setWidget(axis);
    axis->reveal = [this](int x) { rail->ensureVisible(x, 0, 36, 0); };
    layout->addWidget(rail);
    layout->addWidget(trail);
    layout->addWidget(view, 1);
    setFocusProxy(view);
    refresh();
}
void ScopeStrip::refresh() {
    axis->refresh();
    rail->setFixedHeight(axis->height() + (axis->minimumWidth() > width() ? style()->pixelMetric(QStyle::PM_ScrollBarExtent) : 0));
    const int gap = std::max(2, int(letters::unit(look.small, look.scale) * 6));
    trail->setStyleSheet(QString("QToolBar {background:%1; border:0; border-bottom:1px solid %2; padding:2px %4px; spacing:%4px;}"
                                  "QToolButton {color:%3; background:%1; border:0; padding:%4px;}"
                                  "QToolButton:hover {color:%5; background:%2;} QMenu::item:disabled {color:%5;}")
                         .arg(look.page, look.faint, look.thin, QString::number(gap), look.ink));
    trail->setFont(axis->font());
    for (auto* button : trail->findChildren<QToolButton*>()) button->setFont(axis->font());
}
