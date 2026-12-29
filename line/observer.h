#pragma once
#include "line.h"
#include <QTimer>

// Session-owned checkpoint policy. Ray owns the camera format. No input
// strings or generated file paths are replayed from the checkpoint.
class Observer {
  public:
    Observer(Line&, Ray&, QString directory, QString profile, bool enabled);
    // Called on the isolated startup worker before its state is adopted.
    void prepare(Line& initial, bool restore, const decltype(Line::scene)& scene,
                 const std::function<bool(const QJsonArray&)>& previousProjection);
    bool open();
    void quit();
    void loading(const QJsonObject&);
    void ended();
  private:
    Line& line;
    Ray& ray;
    QString directory, profile;
    bool enabled, stopping = false, awaiting = false, blocked = false;
    QTimer deadline;
    QString reality, path, notice;
    QJsonObject record;
    Line::Scene prepared;
    QString scene, body, place;
    void publish(QString status, const QJsonObject& camera = {});
    void warn(const QString& message);
    bool sample(QJsonObject camera, bool final);
    bool save(QJsonObject camera);
};
