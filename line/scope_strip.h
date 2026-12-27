#pragma once
#include "graph_trail.h"
#include "scope.h"
#include <QHash>
#include <QScrollArea>
#include <QVBoxLayout>

// Names select objects. Marks on the same rail select measured widths.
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
    QString current;
    QJsonArray route, spans;
    bool browsing = false;
    int power = scope::local, hovered = -1, wheel = 0;
    bool measured = false;
    void follow(bool reset);
    void arrange();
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
    std::function<void()> local;
    void frame(const QJsonObject& snapshot);
    void refresh();
};

class ScopeStrip : public QWidget {
    const Look& look;
    GraphTrail* trail;
    QScrollArea* rail;

  public:
    ScopeAxis* axis;
    void frame(const QJsonObject& result) {
        trail->pin(!result.isEmpty());
        axis->frame(result);
        refresh();
    }
    ScopeStrip(Link& link, QWidget* view, const Look& style);
    void resizeEvent(QResizeEvent*) override { refresh(); }
    void refresh();
};
