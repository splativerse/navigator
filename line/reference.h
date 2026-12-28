#pragma once
#include "panes.h"
#include "spatial_frame.h"
#include <QJsonArray>

// System and Spatial receive the same snapshot. Gestures request a new
// reference from the session. Only a successful reply moves either view.
class ReferencePane : public QWidget {
    const Look& look;
    const bool spatial;
    QJsonObject snapshot;
    QString parentId, selected;
    struct Target {
        QRectF box;
        QString id;
        double radius = 0;
    };
    std::vector<Target> targets;
    struct Tracer { orbits::Vec offset; QString component; };
    std::vector<Tracer> tracers;
    double frameSpan = 0;
    double medianRadius = 0;
  public:
    struct Camera {
        double yaw = .32, tilt = .98, zoom = 1.;
        QPointF pan;
        int scroll = 0;
        orbits::Vec offset{};
        orbits::Plane plane;
    };
    Camera camera() const { return view; }
    void restore(const Camera& saved) { view = saved; update(); }
  private:
    Camera view;
    QPointF centre;
    QPointF last, pressed;
    bool dragged = false;
    orbits::View projection;
    orbits::Plane::Heights heights;
    QRectF field, reset;
    double radius = 0;
    double listStart = 0;
    bool turning = false, canScroll = false;
    QString hit(QPointF at) const;
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
  public:
    ReferencePane(const Look& look, bool spatial);
    void display(const QJsonObject& result);
    void highlight(const QString& id);
    std::function<void(const QString&)> browse, select;
    std::function<void()> back;
};
