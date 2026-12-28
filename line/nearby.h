#pragma once
#include "scope.h"
#include <QMouseEvent>
#include <QMenu>
#include <QToolTip>

// The two projections use identical session IDs and interaction rules.
// The index contains just the dots that made it into this frame.
struct Nearby {
    struct Dot { QPointF at; QString id; double metres; };
    std::vector<Dot> dots;
    QString selected, previous;
    std::function<void(const QString&, bool)> choose;
    const Dot* hit(QPointF p) const {
        const Dot* best = nullptr;
        double limit = 9;
        for (const auto& dot : dots) {
            const auto d = (p-dot.at).manhattanLength();
            if (d < limit) limit = d, best = &dot;
        }
        return best;
    }
    QString label(const Dot& dot) const {
        if (!dot.metres) return "Current system";
        return (dot.id == "home" ? "Home" : dot.id) + "   " + scope::distance(dot.metres);
    }
    void hover(QWidget* w, QMouseEvent* e) const {
        auto* dot = hit(e->position());
        w->setCursor(dot ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (!dot) return QToolTip::hideText();
        QToolTip::showText(e->globalPosition().toPoint(), label(*dot) + (dot->id == previous ?
                             "\nDouble-click to return to the previous view" : "\nDouble-click to open system"),w);
    }
    bool pick(QPointF p, bool open) const {
        const auto* dot = hit(p);
        if (!dot || !choose) return false;
        const auto id = dot->id;
        choose(id,open);
        return true;
    }
    void menu(QMenu& m, QPointF p) const {
        if (const auto* dot = hit(p); dot && choose) {
            m.addSection(label(*dot));
            m.addAction(dot->id == previous ? "Return to previous view" : "Open system", &m, [this,id=dot->id] { choose(id,true); });
            m.addSeparator();
        }
    }
    void paint(QPainter& g, const QColor& ink) const {
        if (selected.isEmpty()) return;
        for (const auto& dot : dots) if (dot.id == selected) {
            g.save();
            g.setPen(QPen(ink,1.5));
            g.setBrush(Qt::NoBrush);
            g.drawEllipse(dot.at,7,7);
            g.restore();
            break;
        }
    }
};
