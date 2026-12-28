#include "reality.h"
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpressionValidator>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
using periodic::Point;
constexpr double tau = 2 * std::numbers::pi;
constexpr int traceMs = 2800, holdMs = 650, fadeMs = 1050;
Point along(Point p, Point step, double t) {
    for (int i = 0; i < 3; ++i) p[i] += t * step[i];
    return p;
}
Point tube(double a, double b, double r = .144) {
    const double ring = .31 + r * std::cos(b);
    return {ring * std::cos(a), ring * std::sin(a), r * std::sin(b)};
}
// The same wireframe appears while the graph is being resolved and at Reality.
void grid(QPainter& g, const auto& surface, QColor faint, QColor thin, QColor blue) {
    g.setRenderHint(QPainter::Antialiasing);
    for (int k = 0; k < 48; ++k) {
        QPolygonF line;
        for (int i = 0; i <= 48; ++i) line << surface(tau*k/48, tau*i/48);
        g.setPen(QPen(k % 3 ? faint : thin, 0));
        g.drawPolyline(line);
    }
    for (int k = 0; k < 16; ++k) {
        QPolygonF line;
        for (int i = 0; i <= 96; ++i) line << surface(tau*i/96, tau*k/16);
        g.setPen(QPen(k % 4 ? faint : blue, 0));
        g.drawPolyline(line);
    }
}
} // namespace

void periodic::activity(QPainter& g, const Look& look, QPointF center, double span, double seconds) {
    g.save();
    g.translate(center);
    g.rotate(-14);
    const auto surface = [span](double a, double b) {
        const auto p = tube(a, b);
        return span * QPointF(p[0], .55 * p[1] - .835 * p[2]);
    };
    const QColor blue(look.mode == "dark" ? "#76c7ff" : "#07578b");
    grid(g, surface, QColor(look.faint), QColor(look.thin), blue);
    // A closed (2, 3) path leaves a short, fading wake.
    const auto point = [&](double t) { return surface(2 * tau * t, 3 * tau * t); };
    const double phase = seconds / 6.;
    for (int i = 60; i > 0; --i) {
        QColor color(look.accent);
        color.setAlphaF(1. - i / 61.);
        g.setPen(QPen(color, 2, Qt::SolidLine, Qt::RoundCap));
        g.drawLine(point(phase - i * .002), point(phase - (i - 1) * .002));
    }
    g.setPen(Qt::NoPen);
    g.setBrush(QColor(look.accent));
    g.drawEllipse(point(phase), 4, 4);
    g.restore();
}

std::vector<periodic::Segment> periodic::split(Point start, Point turns) {
    std::vector<double> times{0, 1};
    for (int i = 0; i < 3; ++i) {
        if (!turns[i]) continue;
        const double end = start[i] + turns[i];
        for (double f = std::floor(std::min(start[i], end)) + 1; f < std::max(start[i], end); ++f)
            times.push_back((f - start[i]) / turns[i]);
    }
    std::sort(times.begin(), times.end());
    std::vector<Segment> result;
    for (size_t i = 1; i < times.size(); ++i) {
        const double a = times[i - 1], b = times[i];
        if (b - a < 1e-12) continue;
        auto cell = along(start, turns, (a + b) / 2);
        auto p = along(start, turns, a), q = along(start, turns, b);
        for (int k = 0; k < 3; ++k) {
            p[k] -= std::floor(cell[k]);
            q[k] -= std::floor(cell[k]);
        }
        result.push_back({p, q, a, b});
    }
    return result;
}

RealityPane::RealityPane(const Link& source, const Look& style, bool rotate, QWidget* parent)
    : QWidget(parent), link(source), look(style), spatial(rotate), seed(new QLineEdit(this)), shuffle(new QPushButton("Shuffle", this)) {
    setFocusPolicy(Qt::ClickFocus);
    setCursor(spatial ? Qt::OpenHandCursor : Qt::CrossCursor);
    seed->setAccessibleName("Universe seed preview");
    seed->setPlaceholderText("Try a seed");
    seed->setValidator(new QRegularExpressionValidator(QRegularExpression("[0-9]{0,15}"), seed));
    seed->setToolTip("Changes only the illustrative points inside the torus");
    shuffle->setCursor(Qt::PointingHandCursor);
    shuffle->setFocusPolicy(Qt::NoFocus);
    connect(shuffle, &QPushButton::clicked, this, [this] { seed->setText(QString::number(QRandomGenerator::global()->generate())); });
    connect(seed, &QLineEdit::textChanged, this, [this](const QString& text) {
        preview(text);
        if (previewChanged) previewChanged(text);
    });
    connect(seed, &QLineEdit::returnPressed, this, [this] { setFocus(); });
    timer.setInterval(16);
    timer.callOnTimeout(this, [this] {
        if (clock.elapsed() >= traceMs + holdMs + fadeMs) timer.stop();
        update();
    });
    preview({});
    refresh();
}

void RealityPane::preview(const QString& text) {
    const QSignalBlocker quiet(seed);
    seed->setText(text);
    const auto value = text.isEmpty() ? quint64(1) : text.toULongLong();
    const quint32 words[]{quint32(value), quint32(value >> 32)};
    QRandomGenerator rng(words);
    matter.clear();
    for (int i = 0; i < 2400; ++i) {
        const double a = tau * rng.generateDouble(), b = tau * rng.generateDouble();
        matter.push_back(tube(a, b, .14 * std::sqrt(rng.generateDouble())));
    }
    update();
}

void RealityPane::refresh() {
    const double u = letters::unit(look.small, look.scale);
    const int bar = std::lround(26 * u), left = std::lround(18 * u);
    const int wide = std::min(int(144 * u), std::max(64, width() - 2 * left - int(88 * u)));
    for (QWidget* w : {static_cast<QWidget*>(seed), static_cast<QWidget*>(shuffle)}) {
        w->setFont(letters::font(look.small, look.scale));
        w->setStyleSheet(QString("QLineEdit, QPushButton {background:%1; color:%2; border:1px solid %3; padding:2px;}"
                                  "QLineEdit:focus, QPushButton:hover {border-color:%4;}")
                             .arg(look.page, look.ink, look.faint, look.accent));
    }
    const int x = width() - left - wide - int(83 * u);
    seed->setGeometry(x, int(12 * u), wide, bar);
    shuffle->setGeometry(x + wide + int(6 * u), int(12 * u), int(77 * u), bar);
    update();
}
void RealityPane::resizeEvent(QResizeEvent*) { refresh(); }
void RealityPane::hideEvent(QHideEvent*) {
    timer.stop();
    turning = drawing = false;
    setCursor(spatial ? Qt::OpenHandCursor : Qt::CrossCursor);
}
void RealityPane::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape && back) return back();
    QWidget::keyPressEvent(event);
}
void RealityPane::wheelEvent(QWheelEvent* event) {
    if (zoom) return zoom(event);
    event->ignore();
}
void RealityPane::aim(QPointF at) {
    const auto delta = at - origin;
    const double step = std::max(25., std::min(width() / 12., height() / 7.));
    const auto turnsFor = [step](double d) { return std::clamp(std::round(d / step), -4., 4.); };
    turns = {turnsFor(delta.x()), turnsFor(-delta.y()), 1};
    if (!turns[0] && !turns[1]) turns = {2, 1, 1};
    pieces = periodic::split(start, turns);
    update();
}
void RealityPane::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return event->ignore();
    origin = last = event->position();
    turning = spatial && !(event->modifiers() & Qt::ShiftModifier);
    drawing = !turning;
    if (turning) setCursor(Qt::ClosedHandCursor);
    else timer.stop(), aim(origin);
}
void RealityPane::mouseMoveEvent(QMouseEvent* event) {
    const auto delta = event->position() - last;
    last = event->position();
    if (turning) {
        yaw = std::remainder(yaw + delta.x() * .009, tau);
        tilt = std::remainder(tilt + delta.y() * .009, tau);
        update();
    } else if (drawing) aim(last);
}
void RealityPane::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    if (turning) setCursor(Qt::OpenHandCursor);
    if (drawing) {
        aim(event->position());
        clock.start();
        timer.start();
    }
    drawing = turning = false;
    update();
}

void RealityPane::paintEvent(QPaintEvent*) {
    const double u = letters::unit(look.small, look.scale), w = width() / u, h = height() / u;
    const QColor ink(look.ink), thin(look.thin), faint(look.faint), hot(look.accent);
    const bool dark = look.mode == "dark";
    const QColor blue(dark ? "#76c7ff" : "#07578b"), bright(dark ? "#ffdf78" : "#ac3500");
    QPainter g(this);
    g.fillRect(rect(), QColor(look.page));
    g.scale(u, u);
    const auto text = [&](double x, double y, const QString& label, QColor color, bool center = false, bool large = false) {
        g.save();
        g.scale(1/u, 1/u);
        g.setFont(letters::font(large ? look.large : look.small, look.scale));
        g.setPen(color);
        const double offset = center ? g.fontMetrics().horizontalAdvance(label) * .5 : 0;
        g.drawText(QPointF(std::round(x*u - offset), std::round(y*u)), label);
        g.restore();
    };
    const double controls = seed->x() / u;
    if (controls > 160) text(18, 32, "Reality", ink, false, true);
    if (controls > 355) text(controls - 164, 29, "Universe seed preview", thin);
    g.setPen(faint);
    g.drawLine(QPointF(18, 48), QPointF(w - 18, 48));
    if (w > 470) {
        text(18, 69, "Periodic space  /  2^90 m per axis", thin);
        QString number;
        const auto root = link.now["bodies"].toArray().at(0).toObject();
        if (root["seed"].isDouble()) number = QString::number(root["seed"].toInteger());
        if (!number.isEmpty()) text(w - 195, 69, "System seed  " + number, ink);
    }
    if (w > 485) text(18, h - 10, "Seed preview changes the dots only. They illustrate matter.", thin);
    if (h < 150) return;
    const bool pair = !spatial && w > 510 && h > 260;
    const double top = w > 470 ? 82 : 52, bottom = h - (h > 260 ? 103 : 39);
    const double span = std::min((pair ? w * .51 : w - 40), std::max(60., bottom - top) * (spatial ? 1.04 : 1.18));
    const QPointF mid(pair ? w * .275 : w * .5, (top + bottom) / 2);
    const double co = std::cos(yaw), si = std::sin(yaw), ct = std::cos(tilt), st = std::sin(tilt);
    const auto project = [&](Point p) {
        const double y = st * p[1] - ct * p[2];
        return mid + span * QPointF(co * p[0] - si * y, si * p[0] + co * y);
    };
    const auto surface = [&](double a, double b) { return project(tube(a, b)); };
    QPolygonF far, near;
    for (const auto& p : matter)
        (ct * p[1] + st * p[2] > 0 ? near : far) << project(p);
    g.setPen(QPen(faint, 0));
    g.drawPoints(far);
    g.setPen(QPen(blue, 0));
    g.drawPoints(near);
    grid(g, surface, faint, thin, blue);
    const double side = std::min(w * .27, (bottom - top) * .63);
    const QPointF center(.765*w, mid.y());
    const auto cube = [&](Point p) {
        return center + side * QPointF(.91*(p[0]-.5) - .55*(p[2]-.5),
                                        .26*(p[0]-.5) + .36*(p[2]-.5) - .92*(p[1]-.5));
    };
    if (pair) {
        for (int axis = 0; axis < 3; ++axis) {
            for (int i = 0; i <= 4; ++i) for (int j = 0; j <= 4; ++j) {
                if (i % 4 && j % 4) continue;
                Point a{};
                a[(axis+1)%3] = i*.25;
                a[(axis+2)%3] = j*.25;
                auto b = a;
                b[axis] = 1;
                g.setPen(QPen(i % 4 || j % 4 ? faint : thin, 0));
                g.drawLine(cube(a), cube(b));
            }
        }
        text(mid.x(), bottom + 5, "Torus  /  two directions", blue, true);
        text(center.x(), bottom + 5, "T^3  /  three directions", blue, true);
    }
    const bool active = drawing || timer.isActive();
    const double elapsed = timer.isActive() ? clock.elapsed() : 0;
    const double t = drawing ? 1 : std::min(1., elapsed / traceMs);
    const double alpha = std::clamp((traceMs + holdMs + fadeMs - elapsed) / fadeMs, 0., 1.);
    const auto at = [&](double f) { return surface(tau*(start[0]+turns[0]*f), tau*(start[1]+turns[1]*f)); };
    if (active) {
        g.save();
        g.setOpacity(alpha);
        QPainterPath path;
        path.moveTo(at(0));
        const int n = std::max(1, int(std::ceil(420*t)));
        for (int i = 1; i <= n; ++i) path.lineTo(at(t * i / n));
        QPointF here;
        for (const double weight : {7., 2.}) {
            auto color = weight > 2 ? hot : bright;
            if (weight > 2) color.setAlpha(95);
            g.setPen(QPen(color, weight, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            g.drawPath(path);
            if (pair) for (const auto& piece : pieces) {
                if (t < piece.start) break;
                const auto a = cube(piece.a), b = cube(piece.b);
                here = a + (b-a)*std::min(1., (t-piece.start)/(piece.end-piece.start));
                g.drawLine(a, here);
            }
        }
        g.setPen(QPen(hot, 1.5));
        g.setBrush(ink);
        g.drawEllipse(at(t), 4, 4);
        if (pair) g.drawEllipse(here, 4, 4);
        g.restore();
    }
    g.setRenderHint(QPainter::Antialiasing, false);
    if (h > 260) {
        const auto hint = spatial ? "Drag to turn  /  Shift + drag to trace" : "Drag to trace a closed path";
        text(w*.5, h-68, active ? QString("Wraps   X %1   Y %2   Z 1").arg(int(turns[0])).arg(int(turns[1])) : QString(hint), hot, true);
        if (w > 660)
            text(w*.5, h-44, "Opposite faces meet. Whole turns on every axis bring you back to the start.", ink, true);
        else if (w > 285) text(w*.5, h-44, "Exit one face, enter its opposite.", ink, true);
    }
}
