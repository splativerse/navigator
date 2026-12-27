#pragma once
#include "globe.h"
#include "panes.h"
#include <QJsonArray>

// The body at the left of the figure as a ball that turns under the hand, with
// its map and the words about both. The figure says where they go. What is
// known of the surface comes from the program regions, which reads the
// same bodies as the figure and answers once.
class Ball {
  public:
    static QString program; // regions of splativerse/bodies
    Ball(QWidget* on, const Look& look);
    ~Ball();
    std::function<void()> changed;
    std::function<void(const QString&)> tell; // for tests
    std::function<void(const QString& line)> send;
    std::function<void(const QString& body)> chosen; // a place on its map was clicked, so its card comes
    void put(const QJsonArray& places, double fine); // where, in pixels of the picture, fine for one of Qt's
    void ask(const QString& body, const QString& file); // of which body, and the bodies as JSON lines
    void paint(QPainter& g, bool resting);
    void follow(const QJsonObject& pose);
    void illumination(const QJsonArray& sources) { globe.illumination(sources); }
    // Each says whether it was meant for the ball.
    bool press(QPointF p);
    bool move(QPointF p);    // also without a button
    bool release(QPointF p); // true if the hand has turned it
    bool holds() const { return held.has_value(); }
    void leave();
    void restoreSpot(const QString& body, const QString& spot);
    void clearSelection() { clicked.reset(); held.reset(); }
    QRectF beside(const QString& body, const QRectF& room) const; // where its card has room without covering ball or map
    std::pair<QString, QString> destination(QPointF p) const;
    QString spot(const QString& body) const; // the place that was clicked, as `go` takes it, or nothing
    std::vector<std::pair<QString, QString>> rows(const QString& body) const; // for the card, about the place that was clicked

  private:
    QWidget* on;
    const Look& look;
    globe::Globe globe;
    QString of, asked; // the body that is drawn, and for whom an answer comes
    QRectF at, map, legend, handle;
    bool open = false, others = false; // the drawer with the map, and what circles the body
    QJsonObject about;
    QProcess regions;
    std::optional<QPointF> held, clicked; // the hand, and the last place that was clicked
    std::optional<QPointF> observer;
    double heading = 0, height = 0;
    QPointF before;                       // where the hand was a moment ago
    bool turned = false;
    QString below;     // what lies at the pointer, in words
    QPointF pointer;
    std::optional<QPointF> place(QPointF p) const;
    QString words(QPointF place) const;
    void answer();
};
