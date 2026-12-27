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
    if (!picked.isEmpty() && picked != current && path(picked).contains(current)) branch = path(picked);
    else if (reset || branch.isEmpty()) branch = path(current);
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

void ScopeAxis::frame(const QJsonObject& snapshot, const QString& selection) {
    picked = selection;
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
    auto shown = route, widths = spans;
    for (const auto& child : snapshot["children"].toArray()) {
        if (picked.isEmpty() || child.toObject()["id"] != picked) continue;
        shown = path;
        widths = snapshot["spans"].toArray();
        shown.append(child);
        widths.append(child.toObject()["span"]);
        break;
    }
    for (int i = 0; i < shown.size(); ++i) {
        const auto node = shown.at(i).toObject();
        const auto id = node["id"].toString();
        const auto span = widths.at(i).toDouble();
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
    if (measured) return m.power == power;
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
    g.setPen(thin);
    g.drawText(QRectF(3*u, 0, 54*u, height()), Qt::AlignCenter, "10^n m");
    g.setPen(faint);
    g.drawLine(QPointF(60*u, 24*u), QPointF(width()-12*u, 24*u));
    for (int i = 0; i < int(marks.size()); ++i) {
        const auto& m = marks[i];
        const bool on = active(m);
        const double x = std::round(m.tick.center().x());
        const bool selected = !measured && !picked.isEmpty() && picked == m.object;
        g.setPen(on || selected ? accent : !enabled(m) ? faint : hovered == i || !m.object.isEmpty() ? ink : thin);
        g.drawText(m.label, Qt::AlignCenter, m.name);
        if (!m.name.isEmpty() || on || hovered == i || (m.power % 3 == 0 && m.tick.width() > 21*u))
            g.drawText(m.tick.translated(0, 3*u), Qt::AlignCenter, QString::number(m.power));
        if (on) g.fillRect(QRectF(x-3*u, 21*u, 6*u, 6*u), accent);
        else if (selected) g.drawEllipse(QPointF(x, 24*u), 3*u, 3*u);
        else g.drawLine(QPointF(x, (m.name.isEmpty() ? 22 : 20)*u), QPointF(x, 27*u));
    }
}

int ScopeAxis::hit(QPointF at) const {
    for (int i = 0; i < int(marks.size()); ++i)
        if (marks[i].tick.contains(at) || marks[i].label.contains(at)) return i;
    return -1;
}
bool ScopeAxis::enabled(const Mark& m) const {
    return measured || !m.object.isEmpty() || (!browsing && (m.power == scope::region || m.power == scope::reality));
}

void ScopeAxis::open(const Mark& m) {
    if (!enabled(m)) return;
    if (measured) {
        if (reference) reference(m.power);
    } else if (browsing) {
        if (browse && current != m.object) browse(m.object);
    } else if (!m.object.isEmpty()) {
        if (activate) activate(m.object);
    } else if (select) select(m.power);
}

void ScopeAxis::mouseMoveEvent(QMouseEvent* e) {
    const int i = hit(e->position());
    if (hovered != i) hovered = i, update();
    setCursor(i >= 0 && enabled(marks[i]) ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (i < 0) return setToolTip("Powers of ten in metres");
    const auto& m = marks[i];
    if (!enabled(m)) return setToolTip("No object on this path. Choose Compare to explore widths.");
    setToolTip(measured ? scope::distance(std::pow(10., m.power)) + " across" :
        "Open " + (m.object.isEmpty() ? m.name : m.object));
}
void ScopeAxis::leaveEvent(QEvent*) { hovered = -1; update(); }
void ScopeAxis::mousePressEvent(QMouseEvent* e) {
    const int i = hit(e->position());
    if (e->button() != Qt::LeftButton || i < 0) return e->ignore();
    open(marks[i]);
}
void ScopeAxis::wheelEvent(QWheelEvent* e) {
    wheel += e->angleDelta().y();
    const int steps = wheel / 120;
    wheel %= 120;
    if (!steps) return;
    if (measured && reference) return reference(std::clamp(power + steps, scope::first, scope::reality));
    auto here = std::find_if(marks.begin(), marks.end(), [this](const Mark& m) { return active(m); });
    if (here == marks.end()) return;
    const int delta = steps > 0 ? 1 : -1;
    for (int i = int(here - marks.begin()) + delta; i >= 0 && i < int(marks.size()); i += delta)
        if (enabled(marks[i])) return open(marks[i]);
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
    controls = new QToolBar;
    controls->setMovable(false);
    controls->setAccessibleName("Navigation");
    layout->addWidget(controls);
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
    controls->setStyleSheet(trail->styleSheet() + QString("QToolButton:disabled {color:%1;} QToolButton:checked {color:%2;}").arg(look.faint, look.accent));
    controls->setFont(axis->font());
    trail->setFont(axis->font());
    for (auto* button : trail->findChildren<QToolButton*>()) button->setFont(axis->font());
}
