#include "scale.h"
#include "scope.h"
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>
#include <cmath>

using scope::distance;

ScalePane::ScalePane(Link &source, const Look &style, bool spatial) : reality(new RealityPane(source, style, spatial, this)), link(source), look(style) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(reality);
    reality->hide();
    setMinimumSize(240, 180);
    setFocusPolicy(Qt::ClickFocus);
    setAccessibleName("Neighbourhood");
    setMouseTracking(true);
    source.listeners.push_back([this](const QJsonObject &change) {
        const auto key = change["changed"].toString();
        if (change.contains("now") || key == "neighborhood" || key == "bodies" || key == "at" || key == "settings") update();
    });
}

void ScalePane::showScope(int exponent) {
    power = exponent;
    reality->setVisible(power == scope::reality);
    update();
}

void ScalePane::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Escape && back) return back();
    QWidget::keyPressEvent(e);
}

void ScalePane::mouseMoveEvent(QMouseEvent* e) {
    const Sample* nearest = nullptr;
    double limit = 8 * letters::unit(look.small, look.scale);
    for (const auto& sample : samples) {
        const double d = QLineF(e->position(), sample.point).length();
        if (d < limit) nearest = &sample, limit = d;
    }
    if (!nearest) return QToolTip::hideText();
    QToolTip::showText(e->globalPosition().toPoint(), nearest->description, this);
}

void ScalePane::contextMenuEvent(QContextMenuEvent *e) {
    QMenu menu;
    if (more) more(menu);
    menu.exec(e->globalPos());
}

void ScalePane::paintEvent(QPaintEvent *) {
    samples.clear();
    if (power == scope::reality) return;
    QPainter g(this);
    const QColor ink(look.ink), thin(look.thin), faint(look.faint), accent(look.accent);
    const bool light = look.mode == "light";
    const QColor blue(light ? "#125997" : "#62b5f6");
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
    const double span = std::pow(10., power);
    const QString heading = QString("10^%1 m").arg(power);
    const QString equivalent = distance(span);
    if (w < 260 || h < 208) {
        word(w / 2, h / 2, heading, ink, Qt::AlignCenter);
        word(w / 2, h / 2 + 16, equivalent + " across", accent, Qt::AlignCenter);
        return;
    }
    const bool list = power >= 16 && w >= 565 && h >= 365;
    const double left = 18, right = w - 18, bound = right - (list ? 183 : 0);
    const double frame = std::min(h - 101, bound - left - 12), cx = (left + bound) / 2, cy = (h + 12) / 2;
    const QRectF field(cx - frame / 2, cy - frame / 2, frame, frame);
    word(left, 26, heading, ink, Qt::AlignLeft, w >= 410);
    word(bound, 26, equivalent + " across", accent, Qt::AlignRight, w >= 565);
    stroke({left, 38}, {bound, 38}, faint);
    const auto volume = link.now["neighborhood"].toObject();
    const auto stars = volume["unit"] == "pc" ? volume["points"].toArray() : QJsonArray{};
    const bool regional = power >= 16 && power < 20;
    if (list) {
        const double x = bound + 27;
        for (const auto &stop : scope::levels)
            if (scope::level(span) == stop.power) word(x, 26, stop.name, ink);
        stroke({x, 38}, {right, 38}, faint);
        word(x, 67, regional && !stars.empty() ? "Generated positions" : "Reference distances", accent);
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
    }

    // The grid shows the projected X-Z plane. Distances include depth.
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
            if (star.size() != 4) continue;
            const double x = star[1].toDouble(), y = star[2].toDouble(), z = star[3].toDouble();
            const QPointF point(px*x, -px*z);
            if (std::abs(point.x()) > r || std::abs(point.y()) > r) continue;
            points << point;
            const double metres = scope::parsec * std::hypot(x, y, z);
            const auto label = metres > 0 ? distance(metres) + " from this system" : "Current system";
            samples.push_back({(point + field.center())*u, label + QString("\nX %1   Y %2   Z %3 pc").arg(x,0,'g',4).arg(y,0,'g',4).arg(z,0,'g',4)});
        }
        g.setPen(QPen(blue, 1.5, Qt::SolidLine, Qt::RoundCap));
        g.drawPoints(points);
        g.setPen(QPen(accent, 1.5));
        g.drawEllipse(QPointF(), 6, 6);
        g.drawPoint(QPointF());
        if (frame > 255) word(11, -9, "Current system", accent);
        caption = "Nearby stars  /  X–Z projection";
    } else {
        caption = regional ? "No neighbourhood data" : "Grid interval   " + distance(span / 10);
        g.setPen(QPen(accent, 1.5));
        g.drawEllipse(QPointF(), 4, 4);
        word(10, -9, "Current system", accent);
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
    if (h > 210) word(cx, y + 22, caption, ink, Qt::AlignCenter);
}
