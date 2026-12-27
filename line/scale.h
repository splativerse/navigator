#pragma once
#include "panes.h"
#include <optional>

// A local ruler. Neither zoom nor choosing a reference changes the session.
class ScalePane : public QWidget {
  public:
    ScalePane(Link &link, const Look &look);
    std::function<void(QMenu &)> more;
    double metres() const;
    void choose(int exponent);
    void showScope(int exponent);
    void step(int delta);
    std::function<void(int)> selectedPower;
    std::function<void()> back;
    std::optional<double> subjectDiameter() const;

  private:
    const Link &link;
    const Look &look;
    int power = 0, wheel = 0;
    std::vector<std::pair<QRectF, int>> stops;
    void paintEvent(QPaintEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
};
