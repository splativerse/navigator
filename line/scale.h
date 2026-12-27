#pragma once
#include "nearby.h"
#include "reality.h"
#include <optional>

// System summary for stellar distances and the interactive periodic view.
class ScalePane : public QWidget {
  public:
    ScalePane(Link &link, const Look &look, bool spatial = false);
    Nearby nearby;
    RealityPane* reality;
    std::function<void(QMenu &)> more;
    void showScope(int exponent);
    std::function<void()> back;

  private:
    const Link &link;
    const Look &look;
    int power = 18;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void paintEvent(QPaintEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
};
