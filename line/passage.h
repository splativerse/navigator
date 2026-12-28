#pragma once
#include <QJsonObject>
#include <QStringList>
#include <functional>

class Line;
class Ray;

// State for an explicit crossing. The browsed system may change at any
// time. It selects a destination only when the operator starts travel.
class Passage {
public:
    using Build = std::function<QJsonObject(quint64,const QString&)>;
    Passage(Line&, Ray&, QString scratch, QString profile, Build);
private:
    Line& line;
    Ray& ray;
    const QString scratch, profile;
    Build build;
    QString file;
    QJsonObject route;
    int serial = 0;
    QString command(const QStringList& words, QString& said, const QJsonObject* prepared = nullptr);
    void coast(const QJsonObject& camera);
    void publish(const QString& state, const QString& message);
};
