#include "scale.h"
#include "scope.h"
#include "card.h"
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
constexpr int first = -3, last = 27;
constexpr double earthDiameter = 12742000., au = card::kilometers * 1000;
constexpr double tau = std::numbers::pi * 2;
// Reference widths, never a size inferred from a graph kind.
struct Stop {
    int power;
    const char *name;
};
constexpr Stop scopes[] = {{-3, "grain"}, {0, "metre"},    {1, "room"},          {3, "settlement"},    {5, "region"},
                           {7, "planet"}, {9, "star"},     {12, "system"},       {scope::region, "nearby stars"}, {21, "galaxy"},
                           {22, "group"}, {23, "cluster"}, {24, "supercluster"}, {27, "reality"}};

using scope::distance;
QJsonObject selected(const Link &link) {
    for (const auto &item : link.now["bodies"].toArray())
        if (item.toObject()["id"] == link.now["at"]) return item.toObject();
    return {};
}

double measure(const QJsonObject &body, const char *property, const char *unit) {
    const auto field = body[property].toObject();
    const double value = field["value"].toDouble();
    return field["unit"] == unit && value > 0 && std::isfinite(value) ? value : 0;
}

// One drawing unit per metre. Head and feet span exactly two units.
void person(QPainter &g, double pixels, QColor ink, QColor page, QColor trim) {
    g.save();
    g.scale(pixels, pixels);
    g.setPen(Qt::NoPen);
    g.setBrush(ink);
    g.drawRoundedRect(QRectF(-.225, -.71, .45, .52), .04, .04);
    g.drawRoundedRect(QRectF(-.105, -.78, .21, .13), .015, .015);
    QPainterPath side;
    side.moveTo(0, -.70);
    side.lineTo(.19, -.66);
    side.quadTo(.26, -.64, .28, -.42);
    side.lineTo(.355, .12);
    side.quadTo(.34, .22, .288, .16);
    side.lineTo(.19, -.34);
    side.lineTo(.16, -.06);
    side.lineTo(.20, .92);
    side.lineTo(.24, 1);
    side.lineTo(.095, 1);
    side.lineTo(.02, .16);
    side.lineTo(0, .12);
    side.closeSubpath();
    g.drawPath(side.united(QTransform::fromScale(-1, 1).map(side)));
    g.setPen(QPen(page, .009));
    g.setBrush(ink);
    g.drawEllipse(QRectF(-.143, -1, .286, .296));
    g.setBrush(page);
    g.drawRoundedRect(QRectF(-.114, -.948, .228, .169), .067, .066);
    g.setPen(QPen(trim, .009));
    g.drawLine(QPointF(-.068, -.917), QPointF(.027, -.917));
    g.drawLine(QPointF(-.086, -.89), QPointF(-.052, -.89));
    g.setPen(QPen(page, .009));
    g.setBrush(Qt::NoBrush);
    g.drawRoundedRect(QRectF(-.142, -.702, .284, .048), .02, .02);
    g.drawRoundedRect(QRectF(-.122, -.566, .244, .151), .014, .014);
    g.drawLine(QPointF(-.08, -.46), QPointF(.08, -.46));
    for (int i = -1; i <= 1; ++i)
        g.drawEllipse(QPointF(.065 * i, -.519), .012, .012);
    for (int sign : {-1, 1}) {
        g.save();
        g.scale(sign, 1);
        g.drawLine(QPointF(.16, -.605), QPointF(.19, -.34));
        g.drawLine(QPointF(.192, -.31), QPointF(.292, -.32));
        g.drawLine(QPointF(.21, -.26), QPointF(.296, -.27));
        g.setPen(QPen(trim, .033));
        g.drawLine(QPointF(.178, -.518), QPointF(.26, -.526));
        g.restore();
    }
    g.drawRect(QRectF(-.16, -.117, .32, .055));
    g.restore();
}

// Icons for scales outside the loaded system. The gridded torus denotes periodicity.
void symbol(QPainter &g, int power, double size, QColor ink, QColor faint) {
    const auto point = [](double a, double r) { return QPointF(std::cos(a) * r, std::sin(a) * r); };
    g.save();
    g.scale(size, size);
    g.setPen(QPen(ink, 0));
    if (power >= 26) {
        const auto surface = [](double a, double b) {
            const double r = .31 + .144 * std::cos(b);
            return QPointF(r * std::cos(a), .55 * r * std::sin(a) - .12 * std::sin(b));
        };
        g.rotate(-17);
        for (int k = 0; k < 48; ++k) {
            const double a = tau * k / 48;
            QPolygonF line;
            for (int i = 0; i <= 64; ++i)
                line << surface(a, tau * i / 64);
            g.setPen(QPen(k % 3 ? faint : ink, 0));
            g.drawPolyline(line);
        }
        for (int k = 0; k < 16; ++k) {
            QPolygonF line;
            for (int i = 0; i <= 96; ++i)
                line << surface(tau * i / 96, tau * k / 16);
            g.setPen(QPen(k % 4 ? faint : ink, 0));
            g.drawPolyline(line);
        }
    } else if (power >= 15) {
        g.rotate(-22);
        g.scale(1, .67);
        for (int i = 1; i <= 1800; ++i) {
            const double r = .45 * std::pow(i / 1800., 1.45);
            const double turn = (power < 19 ? i * 2.4 : (i % 3) * tau / 3 + 9 * r);
            const QPointF p = point(turn, r) + point(i * 2.399, .043 * std::sin(i * 79.));
            g.setPen(QPen(i % 4 ? ink : faint, 0));
            if (power < 19 && i % 11) continue;
            if (power >= 22) {
                const int group = i % 19;
                g.drawPoint(point(group * 2.4, .43 * std::sqrt(group / 19.)) + .22 * p);
            } else
                g.drawPoint(p);
        }
    } else {
        // Schematic contours, independent of any terrain provider.
        for (int i = 0; i < 14; ++i) {
            QPolygonF line;
            for (int j = 0; j <= 144; ++j) {
                const double a = tau * j / 144, r = (i + 1) * .026;
                line << point(a, r * (1 + .11 * std::cos(4 * a + r * 8) + .09 * std::sin(3 * a - r * 4)));
            }
            g.setPen(QPen(i % 4 ? faint : ink, 0));
            g.drawPolyline(line);
        }
    }
    g.restore();
}
} // namespace

ScalePane::ScalePane(Link &source, const Look &style) : link(source), look(style) {
    setMinimumSize(240, 180);
    setFocusPolicy(Qt::ClickFocus);
    setAccessibleName("Powers of ten");
    source.listeners.push_back([this](const QJsonObject &change) {
        const auto key = change["changed"].toString();
        if (change.contains("now") || key == "neighborhood" || key == "bodies" || key == "at" || key == "settings") update();
    });
}

double ScalePane::metres() const { return std::pow(10., power); }

std::optional<double> ScalePane::subjectDiameter() const {
    const double radius = measure(selected(link), "radius", "earth");
    if (radius) return radius * earthDiameter;
    return {};
}

void ScalePane::choose(int exponent) {
    if (selectedPower) return selectedPower(exponent);
    showScope(exponent);
}
void ScalePane::showScope(int exponent) {
    power = std::clamp(exponent, first, last);
    update();
}
void ScalePane::step(int delta) {
    if (!delta) return;
    if (!selectedPower) return choose(power + delta);
    constexpr int count = std::size(scope::levels);
    int i = 0;
    while (i < count - 1 && scope::levels[i].power < power) ++i;
    choose(scope::levels[std::clamp(i + delta, 0, count - 1)].power);
}
void ScalePane::keyPressEvent(QKeyEvent *e) {
    if (e->key() == Qt::Key_Escape && back) return back();
    switch (e->key()) {
    case Qt::Key_Left:
    case Qt::Key_Down:
        return step(-1);
    case Qt::Key_Right:
    case Qt::Key_Up:
        return step(1);
    case Qt::Key_Home:
        return choose(first);
    case Qt::Key_End:
        return choose(last);
    case Qt::Key_0:
        return choose(0);
    default:
        QWidget::keyPressEvent(e);
    }
}
void ScalePane::wheelEvent(QWheelEvent *e) {
    wheel += e->angleDelta().y();
    step(wheel / 120);
    wheel %= 120;
    e->accept();
}
void ScalePane::mousePressEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton)
        for (const auto &[box, n] : stops)
            if (box.contains(e->position())) return choose(n);
    QWidget::mousePressEvent(e);
}
void ScalePane::contextMenuEvent(QContextMenuEvent *e) {
    QMenu menu;
    menu.addAction("One metre", this, [this] { choose(0); });
    menu.addAction("Two-metre explorer", this, [this] { choose(1); });
    if (more) more(menu);
    menu.exec(e->globalPos());
}

void ScalePane::paintEvent(QPaintEvent *) {
    stops.clear();
    QPainter g(this);
    const QColor ink(look.ink), thin(look.thin), faint(look.faint), accent(look.accent);
    const bool light = look.mode == "light";
    const QColor blue(light ? "#125997" : "#62b5f6"), gold(light ? "#975200" : "#ffbc4b");
    g.fillRect(rect(), QColor(look.page));
    g.setFont(letters::font(look.small, look.scale));
    const double u = letters::unit(look.small, look.scale), w = width() / u, h = height() / u;
    g.scale(u, u);
    auto word = [&](double x, double y, const QString &s, QColor color, int alignment = Qt::AlignLeft, bool large = false) {
        g.save();
        g.scale(1 / u, 1 / u);
        if (large) g.setFont(letters::font(look.large, look.scale));
        g.setPen(color);
        const double length = g.fontMetrics().horizontalAdvance(s);
        const double left = x * u - (alignment == Qt::AlignRight ? length : alignment == Qt::AlignCenter ? length * .5 : 0);
        g.drawText(QPointF(std::round(left), std::round(y * u)), s);
        g.restore();
    };
    const auto stroke = [&](QPointF a, QPointF b, QColor c) {
        g.setPen(QPen(c, 0));
        g.drawLine(a, b);
    };
    const auto button = [&](QRectF r, int n) { stops.emplace_back(QRectF(r.topLeft() * u, r.size() * u), n); };
    const auto subject = selected(link);
    const auto id = subject["id"].toString();
    const auto diameter = subjectDiameter();
    const auto span = metres();
    // At a stellar scale the star is a better reference than the selected moon.
    // Otherwise prefer the selected object among comparable bodies.
    QJsonObject reference;
    double best = 10;
    if (power >= 6 && power <= 10) {
        for (const auto &item : link.now["bodies"].toArray()) {
            const auto b = item.toObject();
            const double ratio = measure(b, "radius", "earth") * earthDiameter / span;
            if (ratio < .003 || ratio > 2) continue;
            const double score = std::abs(std::log10(ratio / .6)) - (b["id"] == id ? .65 : 0);
            if (score < best) best = score, reference = b;
        }
    }
    const QString heading = QString("10^%1 m").arg(power);
    const QString equivalent = distance(span);
    if (w < 260 || h < 208) {
        word(w / 2, h / 2, heading, ink, Qt::AlignCenter);
        word(w / 2, h / 2 + 16, equivalent + " across", accent, Qt::AlignCenter);
        return;
    }
    const bool list = w >= 565 && h >= 365;
    const double left = 18, right = w - 18, bound = right - (list ? 183 : 0);
    const double frame = std::min(h - 151, bound - left - 12), cx = (left + bound) / 2, cy = (h - 25) / 2;
    const QRectF field(cx - frame / 2, cy - frame / 2, frame, frame);
    word(left, 26, heading, ink, Qt::AlignLeft, w >= 410);
    word(bound, 26, equivalent + " across", accent, Qt::AlignRight, w >= 565);
    stroke({left, 38}, {bound, 38}, faint);
    const auto volume = link.now["neighborhood"].toObject();
    const auto stars = volume["unit"] == "pc" ? volume["points"].toArray() : QJsonArray{};
    const bool regional = selectedPower && power == scope::region;
    if (list && selectedPower) {
        const double x = bound + 27;
        for (const auto &stop : scope::levels)
            if (power == stop.power) word(x, 26, stop.name, ink);
        stroke({x, 38}, {right, 38}, faint);
        word(x, 67, regional && !stars.empty() ? "Generated positions" : "Scale illustration", accent);
        word(x, 98, "Loaded system", thin);
        word(x, 116, QString("%1 bodies").arg(link.now["bodies"].toArray().size()), ink);
        word(x, 150, "Nearby stars", thin);
        if (stars.empty()) word(x, 168, "No sample loaded", ink);
        else {
            word(x, 168, QString("%1 sampled").arg(stars.size()), ink);
            word(x, 186, QString("%1 in catalogue").arg(volume["count"].toInt()), ink);
        }
        for (const auto &v : link.now["signs"].toArray()) {
            const auto sign = v.toObject();
            if (sign["kind"] == "galaxy" && sign["distance"].toDouble() > 0) {
                word(x, 220, "To galaxy centre", thin);
                word(x, 238, distance(sign["distance"].toDouble() * scope::parsec), ink);
            }
        }
    } else if (list) {
        const double x = bound + 27;
        word(x, 26, "Approximate scopes", ink);
        stroke({x, 38}, {right, 38}, faint);
        const double step = (h - 114) / std::size(scopes);
        int i = 0;
        for (const auto &s : scopes) {
            const double y = 48 + step * (i++ + .5);
            const bool here = power == s.power;
            word(x, y + 3, QString("10^%1").arg(s.power), here ? accent : thin);
            word(x + 53, y + 3, s.name, here ? accent : ink);
            if (here) stroke({x - 10, y}, {x - 4, y}, accent);
            button({x - 12, y - step * .5, right - x + 12, step}, s.power);
        }
    }

    // The square is the calibrated field. Schematic illustrations carry a separate caption.
    g.setRenderHint(QPainter::Antialiasing);
    g.save();
    g.translate(cx, cy);
    const double r = frame / 2;
    g.setClipRect(QRectF(-r, -r, frame, frame));
    for (int i = -5; i <= 5; ++i) {
        const double at = frame * i / 10;
        stroke({at, -r}, {at, r}, faint);
        stroke({-r, at}, {r, at}, faint);
    }
    QString caption;
    if (regional && !stars.empty()) {
        const double px = scope::parsec * frame / span;
        QPolygonF points;
        for (const auto &item : stars) {
            const auto star = item.toArray();
            if (star.size() == 4) points << QPointF(px * star[1].toDouble(), -px * star[3].toDouble());
        }
        g.setPen(QPen(blue, 1.5, Qt::SolidLine, Qt::RoundCap));
        g.drawPoints(points);
        g.setPen(QPen(accent, 1.5));
        g.drawEllipse(QPointF(), 6, 6);
        g.drawPoint(QPointF());
        if (frame > 255) word(11, -9, "Current system", accent);
        caption = "Nearby stars  /  X–Z projection";
    } else if (power == 0 || power == 1) {
        g.save();
        if (power == 0) g.translate(0, frame * .55);
        person(g, frame / span, blue, QColor(look.page), gold);
        g.restore();
        if (power == 1) {
            g.setPen(QPen(gold, 0));
            g.drawRect(QRectF(.10 * frame, 0, .1 * frame, .1 * frame));
        }
        caption = power == 0 ? "2 m explorer  /  upper body" : "2 m explorer  /  1 m square";
    } else if (!reference.isEmpty()) {
        const double across = measure(reference, "radius", "earth") * earthDiameter;
        const double body = frame * (across / span) / 2;
        const bool star = reference["kind"] == "star";
        const auto color = star ? gold : blue;
        g.setBrush(QColor(look.page));
        g.setPen(QPen(color, 0));
        g.drawEllipse(QPointF(), body, body);
        g.setBrush(Qt::NoBrush);
        QPainterPath disc;
        disc.addEllipse(QPointF(), body, body);
        g.setClipPath(disc, Qt::IntersectClip);
        if (star) {
            for (int row = -int(r / 6); row <= int(r / 6); ++row)
                for (double x = -r + 3 * (row % 2); x <= r; x += 6)
                    g.drawPoint(QPointF(x, row * 6));
        } else {
            for (double x = -frame; x < frame; x += 8)
                stroke({x - r, r}, {x + r, -r}, color);
        }
        caption = reference["id"].toString() + "  /  diameter " + distance(across);
    } else if (power >= 11 && power <= 14) {
        int count = 0;
        for (const auto &item : link.now["bodies"].toArray()) {
            const auto b = item.toObject();
            if (b["kind"] != "planet") continue;
            const double radius = measure(b, "orbit", "au") * au / span * frame;
            if (radius < 1 || radius > r * 1.415) continue;
            const bool chosen = b["id"] == id;
            g.setPen(QPen(chosen ? accent : thin, chosen ? 1.5 : 0));
            g.drawEllipse(QPointF(), radius, radius);
            ++count;
        }
        if (count) {
            g.setPen(Qt::NoPen);
            g.setBrush(gold);
            g.drawEllipse(QPointF(), 3, 3);
        }
        caption = count ? "Planet orbit radii  /  semi-major axes" : "No planet orbits in range";
    } else {
        symbol(g, power, frame, blue, thin);
        caption = power >= 26   ? "Periodic space  /  diagram"
                  : power >= 24 ? "Supercluster  /  sketch"
                  : power == 23 ? "Galaxy cluster  /  sketch"
                  : power == 22 ? "Galaxy group  /  sketch"
                  : power >= 19 ? "Spiral galaxy  /  sketch"
                  : power >= 15 ? "Stellar field  /  sketch"
                  : power >= 6  ? "Body size outside view or unknown"
                                : "Contours  /  sketch";
    }
    g.restore();
    g.setRenderHint(QPainter::Antialiasing, false);
    g.setBrush(Qt::NoBrush);
    g.setPen(QPen(thin, 0));
    g.drawRect(field);
    const double y = field.bottom();
    for (int i = 0; i <= 10; ++i) {
        const double x = field.left() + i * frame / 10;
        stroke({x, y}, {x, y + (i % 5 ? 3 : 6)}, thin);
    }
    if ((power == 0 || power == 1) && bound - field.right() > 132 && frame >= 150) {
        const double x = (bound + field.right()) / 2, px = std::min(88., frame * .32);
        g.save();
        g.translate(x, cy);
        g.setRenderHint(QPainter::Antialiasing);
        person(g, px, blue, QColor(look.page), gold);
        g.restore();
        stroke({x - 42, cy - px}, {x - 42, cy + px}, thin);
        for (int i = -1; i <= 1; ++i)
            stroke({x - 48, cy + i * px}, {x - 36, cy + i * px}, thin);
        word(x, cy + px + 20, "2 m", ink, Qt::AlignCenter);
    }
    if (field.left() - left > 128 && frame >= 180) {
        word(left, field.top() + 10, "Grid interval", thin);
        word(left, field.top() + 27, distance(span / 10), ink);
        if (!selectedPower && diameter) {
            word(left, cy, id + " diameter", thin);
            word(left, cy + 17, distance(*diameter), ink);
        }
        if (const auto orbit = measure(subject, "orbit", "au"); !selectedPower && orbit > 0) {
            word(left, cy + 48, "Semi-major axis", thin);
            word(left, cy + 65, distance(orbit * au), ink);
        }
    }
    if (h > 210) word(cx, y + 22, caption, ink, Qt::AlignCenter);
    const double gap = (right - left) / (last - first);
    stroke({left, h - 44}, {right, h - 44}, thin);
    for (int n = first; n <= last; ++n) {
        const double x = left + gap * (n - first);
        const bool tick = n % 3 == 0 && (gap >= 12 || n % 6 == 0);
        stroke({x, h - 44}, {x, h - 44 - (n == power ? 13 : tick ? 7 : 4)}, n == power ? accent : thin);
        if (tick) word(x, h - 31, QString::number(n), n == power ? accent : thin, Qt::AlignCenter);
        if (n == power) g.fillRect(QRectF(x - 3, h - 47, 6, 6), accent);
        button({x - gap / 2, h - 59, gap, 34}, n);
    }
    word(left, h - 10, "10^n m", thin);
    word(right, h - 10, selectedPower ? "Arrows  /  Esc system" : w >= 440 ? "Wheel or arrows  /  0 one metre  /  End reality" : "Arrows  /  0 one metre", thin, Qt::AlignRight);
}
