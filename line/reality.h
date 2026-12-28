#pragma once
#include "panes.h"
#include <QElapsedTimer>
#include <array>

class QLineEdit;
class QPushButton;

namespace periodic {
using Point = std::array<double, 3>;
// A moving tracer signals work in progress. Its phase is independent of load time.
void activity(QPainter& painter, const Look& look, QPointF center, double span, double seconds);
struct Segment { Point a, b; double start, end; };
// Split the unwrapped line at every integer plane, keeping both face endpoints.
std::vector<Segment> split(Point start, Point turns);
}

// A topology illustration. No catalogue, graph geometry or renderer resources.
class RealityPane : public QWidget {
  public:
    RealityPane(const Link& link, const Look& look, bool spatial, QWidget* parent = nullptr);
    std::function<void(const QString&)> previewChanged;
    std::function<void()> back;
    std::function<void(QWheelEvent*)> zoom;
    void preview(const QString& text);
    void refresh();

  private:
    const Link& link;
    const Look& look;
    const bool spatial;
    QLineEdit* seed;
    QPushButton* shuffle;
    double yaw = -.30, tilt = .56;
    std::vector<periodic::Point> matter;
    periodic::Point start{.12, .31, .18}, turns{2, 1, 1};
    std::vector<periodic::Segment> pieces;
    QPointF origin, last;
    bool drawing = false, turning = false;
    QTimer timer;
    QElapsedTimer clock;
    void aim(QPointF at);
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void hideEvent(QHideEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
};
