#pragma once
#include "panes.h"
#include <QElapsedTimer>

// Occupy only the empty System canvas. The command line remains available,
// and the first finished diagram replaces this indication immediately.
class Opening : public QWidget {
  public:
    Opening(Link& link, const Look& look, QWidget* canvas);
    void finish();

  private:
    const Link& link;
    const Look& look;
    QString destination;
    QTimer tick;
    QElapsedTimer clock;
    bool eventFilter(QObject*, QEvent*) override;
    void paintEvent(QPaintEvent*) override;
};

// Reserve one line for session work so the diagram never changes size.
class LoadingStrip : public QWidget {
  public:
    LoadingStrip(Link& link, const Look& look);
    void resized();

  private:
    Link& link;
    const Look& look;
    QElapsedTimer since;
    qint64 before = 0; // milliseconds that Ray had loaded when this window opened
    bool busy = false;
    QString preparing, operation;
    QString of, wrong; // the scene, and what happened to it
    QTimer steps, leave, showOperation;
    void take(const QJsonObject& loading);
    QString text() const;
    void paintEvent(QPaintEvent*) override;
};
