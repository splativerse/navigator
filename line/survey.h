#pragma once
#include <QJsonObject>
#include <QTimer>

class Line;
class Ray;
class SessionPrograms;

// A survey joins one live camera and terrain reading to its provider record.
class Survey {
public:
    Survey(Line& session, Ray& renderer, SessionPrograms& scripts);

private:
    Line& line;
    Ray& ray;
    SessionPrograms& programs;
    QTimer deadline;
    QString file;
    QJsonObject report;
    QString start();
    bool receive(const QJsonObject& sample);
    void refuse(const QString& why);
};
