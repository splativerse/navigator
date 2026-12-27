#pragma once
#include "graph_trail.h"
#include "scope.h"
#include <QHash>
#include <QScrollArea>
#include <QVBoxLayout>

// Each name and its exponent are one target. Compare enables all widths.
class ScopeAxis : public QWidget {
    struct Mark {
        int power;
        QString name, object;
        QRectF label, tick;
    };
    Link& link;
    const Look& look;
    std::vector<Mark> marks;
    QStringList branch;
    QString current, picked;
    QJsonArray route, spans;
    bool browsing = false;
    int power = scope::local, hovered = -1, wheel = 0;
    bool measured = false;
    void follow(bool reset);
    void arrange();
    bool enabled(const Mark& mark) const;
    void open(const Mark& mark);
    bool active(const Mark& mark) const;
    int hit(QPointF at) const;
    void resizeEvent(QResizeEvent*) override { arrange(); }
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void wheelEvent(QWheelEvent*) override;

  public:
    ScopeAxis(Link& source, const Look& look);
    std::function<void(int)> select, reference;
    std::function<void(int)> reveal;
    void mark(int exponent, bool comparison);
    std::function<void(const QString&)> browse;
    std::function<void(const QString&)> activate;
    void frame(const QJsonObject& snapshot, const QString& selection = {});
    void refresh();
};

class ScopeStrip : public QWidget {
    const Look& look;
    GraphTrail* trail;
    QScrollArea* rail;

  public:
    ScopeAxis* axis;
    QToolBar* controls;
    void frame(const QJsonObject& result, const QString& selection) {
        trail->pin(!result.isEmpty());
        axis->frame(result, selection);
        refresh();
    }
    ScopeStrip(Link& link, QWidget* view, const Look& style);
    void resizeEvent(QResizeEvent*) override { refresh(); }
    void refresh();
};
