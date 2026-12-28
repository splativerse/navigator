#pragma once
#include <QJsonObject>

class Line;

// The host owns one live view. Provider jobs, UI selection and rendered
// checkpoints have separate lifetimes and cannot supply this sample.
class SessionPose {
  public:
    static constexpr int epochSeconds = 0;
    explicit SessionPose(Line& host) : line(host) {}
    const QJsonObject& current() const { return state; }
    bool receive(const QJsonObject& sample);
    void clear();

  private:
    Line& line;
    // The first session clock is frozen. Ray's local animation clock
    // and frame counters must not advance the simulation.
    const QJsonObject clock{{"seconds",epochSeconds},{"paused",true}};
    QJsonObject state{{"clock",clock}};
    void publish(const QJsonObject& next);
};
