#pragma once
#include <QJsonObject>
#include <QTimer>
#include <optional>

class Line;
class Ray;
class SessionPrograms;
class SessionPose;

// A survey joins one live camera and terrain reading to its provider record.
class Survey {
public:
    Survey(Line& session, Ray& renderer, SessionPrograms& scripts, const SessionPose& pose);

private:
    Line& line;
    Ray& ray;
    SessionPrograms& programs;
    const SessionPose& observer;
    QTimer deadline;
    QString file;
    QJsonObject report;
    // No walk requests the saved survey. An empty filter walks all forms.
    std::optional<QString> walk;
    QString start(std::optional<QString> form = {});
    bool receive(const QJsonObject& sample);
    void refuse(const QString& why);
};
