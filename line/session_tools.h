#pragma once
#include <QJsonObject>
#include <QMap>
#include <QStringList>

struct Answer;

// Only the launcher supplies a runner. The registry and each invocation's
// session snapshot are values, so the worker never reads the live host.
class SessionTools {
  public:
    void discover(const QString& file);
    const QString& discoveryError() const { return failure; }
    QStringList names() const { return registered.keys(); }
    QString describe(const QString& name) const;
    QString list(QString& said, Answer& answer) const;
    QString run(const QStringList& words, const QJsonObject& session, QString& said, Answer& answer) const;

  private:
    QString runner, failure;
    QMap<QString, QJsonObject> registered;
};
