#pragma once
#include "reality.h"
#include <optional>

// System summary for stellar distances and the interactive periodic view.
class ScalePane : public QWidget {
  public:
    ScalePane(Link &link, const Look &look, bool spatial = false);
    RealityPane* reality;
    std::function<void(QMenu &)> more;
    void showScope(int exponent);
    std::function<void()> back;

  private:
    const Link &link;
    const Look &look;
    int power = 18;
    struct Sample { QPointF point; QString description; };
    std::vector<Sample> samples;
    void mouseMoveEvent(QMouseEvent*) override;
    void paintEvent(QPaintEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
};
