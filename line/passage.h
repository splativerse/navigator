#pragma once
#include "session_clock.h"
#include <QJsonObject>
#include <QStringList>
#include <functional>

class Line;
class Ray;

// State for an explicit crossing. The browsed system may change at any
// time. It selects a destination only when the operator starts travel.
class Passage {
public:
    using Build = std::function<QJsonObject(quint64,const QString&,SessionClock)>;
    struct Prepared { QString file; QJsonObject route; };
    Passage(Line&, Ray&, QString scratch, QString settings, QString profile, Build);
private:
    Line& line;
    Ray& ray;
    const QString settings;
    QString file;
    QJsonObject route;
    static QString prepare(Line&, bool resume, const QString& scratch, const QString& settings,
                           const QString& profile, const Build&, Prepared&);
    QString command(const QStringList& words, QString& said, const Prepared* prepared = nullptr, Line* staged = nullptr);
    void coast(const QJsonObject& camera);
    void publish(const QString& state, const QString& message);
};
