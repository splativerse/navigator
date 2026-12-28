#include "loading.h"
#include "letters.h"
#include "reality.h"
#include <QEvent>
#include <QJsonDocument>
#include <QPainter>
#include <cmath>

Opening::Opening(Link& source, const Look& style, QWidget* canvas)
    : QWidget(canvas), link(source), look(style) {
    const auto startup = link.first["startup"].toObject();
    if (startup.isEmpty()) { hide(); return; }
    destination = startup["system"].toString();
    if (destination.startsWith("kept-") && destination.endsWith(".jsonl"))
        destination = "System " + destination.sliced(5, destination.size() - 11);
    if (const auto id = startup["target"].toString(); !id.isEmpty()) destination += "  /  " + id;
    setAccessibleName("Opening " + destination);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setGeometry(canvas->rect());
    canvas->installEventFilter(this);
    clock.start();
    tick.callOnTimeout(this, [this] { if (isVisible()) update(); });
    tick.start(50);
}

bool Opening::eventFilter(QObject* watched, QEvent* event) {
    if (watched == parentWidget() && event->type() == QEvent::Resize) setGeometry(parentWidget()->rect());
    return false;
}

void Opening::finish() {
    if (!tick.isActive()) return;
    tick.stop();
    parentWidget()->removeEventFilter(this);
    hide();
}

void Opening::paintEvent(QPaintEvent*) {
    QPainter g(this);
    g.fillRect(rect(), QColor(look.page));
    const double u = letters::unit(look.small, look.scale);
    const double w = width()/u, h = height()/u;
    const double span = std::min({w*.65, h*.72, 425.});
    const double mid = h*.46;
    if (span >= 115) {
        g.save();
        g.scale(u,u);
        periodic::activity(g, look, {w*.5,mid}, span, clock.elapsed()*.001);
        g.restore();
    }
    const auto center = [&](double y, const QString& text, int size, QColor color) {
        g.setFont(letters::font(size, look.scale));
        g.setPen(color);
        const auto font = g.fontMetrics();
        const auto label = font.elidedText(text, Qt::ElideMiddle, std::max(1, width()-24));
        g.drawText((width()-font.horizontalAdvance(label))/2, qRound(y*u), label);
    };
    if (span >= 115) center(mid-.44*span, "Splativerse", look.large, QColor(look.ink));
    const auto y = span >= 115 ? mid+.45*span : h*.42;
    const bool building = link.now["bodies"].toArray().isEmpty();
    center(y, building ? "Resolving system" : "Drawing system", look.small, QColor(look.ink));
    center(y+22, destination, look.small, QColor(look.thin));
}

LoadingStrip::LoadingStrip(Link& link, const Look& look) : link(link), look(look) {
    resized();
    steps.setInterval(150), steps.callOnTimeout(this, [this] { update(); });
    // Most inspections finish before a progress label would be readable.
    showOperation.setSingleShot(true);
    showOperation.callOnTimeout(this, [this] { update(); });
    leave.setSingleShot(true), leave.callOnTimeout(this, [this] { wrong.clear(), update(); });
    link.listeners.push_back([this](const QJsonObject& o) {
        if (o.contains("now") || o["changed"] == "preparing") {
            const auto task = this->link.now["preparing"].toObject();
            operation.clear();
            showOperation.stop();
            if (!task.isEmpty()) {
                const auto id = task["target"].toString();
                const auto command = task["command"].toString();
                operation = command == "go" ? "Preparing view" :
                            command == "at" || command == "up" ? "Inspecting body" :
                            command == "find" || command == "why" ? "Querying system" : "Updating system";
                if (!id.isEmpty()) operation += "  " + id;
                showOperation.start(200);
            }
            update();
        }
        if (o.contains("now") || o["changed"] == "startup") {
            const auto stage = this->link.now["startup"].toObject();
            preparing = stage["phase"] == "scene" ? "Preparing " + stage["target"].toString() : QString();
            update();
        }
        if (o.contains("now") || o["changed"].toString() == "loading") take(this->link.now["loading"].toObject());
    });
}

void LoadingStrip::resized() { setFont(letters::font(look.small, look.scale)), setFixedHeight(fontMetrics().height() + int(std::lround(10 * letters::unit(look.small, look.scale)))); }

void LoadingStrip::take(const QJsonObject& loading) {
    if (loading.isEmpty()) return;
    of = loading["of"].toString();
    const auto how = loading["done"].toString();
    busy = how.isEmpty();
    if (busy) {
        before = loading["for"].toInteger(), since.start();
        steps.start(), leave.stop();
    } else {
        wrong = how == "shows" ? "" : how == "refused" ? "Ray did not open " + of + "." : how.startsWith("has ") ? "Ray " + how.chopped(1) + " while it was loading " + of + "." : "Ray " + how;
        steps.stop(), leave.start(12000);
    }
    update();
    if (link.tell) link.tell(QJsonDocument(QJsonObject{{"loading", busy}, {"strip", text()}}).toJson(QJsonDocument::Compact));
}

QString LoadingStrip::text() const {
    if (!operation.isEmpty() && !showOperation.isActive()) return operation;
    if (!busy) return wrong.isEmpty() ? preparing : wrong;
    const auto seconds = (before + since.elapsed()) / 1000;
    return "Ray is loading " + of + (seconds ? ", " + QString::number(seconds) + " s" : "");
}

void LoadingStrip::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), QColor(look.page));
    const auto u = [this](int figure) { return int(std::lround(figure * letters::unit(look.small, look.scale))); };
    int x = u(6);
    if (busy) { // a mark that goes to and fro
        constexpr int count = 5;
        const int size = u(5), gap = u(4);
        const int step = int(since.elapsed() / steps.interval() % (2 * count - 2)), lit = step < count ? step : 2 * count - 2 - step;
        for (int k = 0; k < count; ++k) p.fillRect(x + k * (size + gap), (height() - size) / 2, size, size, QColor(k == lit ? look.accent : look.faint));
        x += count * (size + gap) + u(6);
    }
    p.setPen(QColor(busy ? look.ink : look.thin));
    const auto label = fontMetrics().elidedText(text(),Qt::ElideRight,std::max(1,width()-x-u(6)));
    p.drawText(QRect(x, 0, width() - x, height()), Qt::AlignLeft | Qt::AlignVCenter, label);
    if (busy && !link.now["bodies"].toArray().isEmpty()) {
        const auto tip = QStringLiteral("Explore the system while Ray loads");
        if (fontMetrics().horizontalAdvance(label + tip) + x + u(36) < width()) {
            p.setPen(QColor(look.thin));
            p.drawText(rect().adjusted(0,0,-u(10),0), Qt::AlignRight | Qt::AlignVCenter, tip);
        }
    }
}
