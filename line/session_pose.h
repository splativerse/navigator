#pragma once
#include <QJsonObject>

class Line;

// The host owns one live view. Provider jobs, UI selection and rendered
// checkpoints have separate lifetimes and cannot supply this sample.
class SessionPose {
  public:
    explicit SessionPose(Line& host);
    const QJsonObject& current() const { return state; }
    bool receive(const QJsonObject& sample);
    void clear();

  private:
    Line& line;
    QJsonObject state;
    void publish(const QJsonObject& next);
    bool accept(const QJsonObject& sample, bool confirmed);
};
