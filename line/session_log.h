#pragma once
#include <QJsonObject>
#include <QStringList>
#include <memory>

// One session owns the sinks. Diagnostics never re-enter the command dispatcher.
class SessionLog {
  public:
    SessionLog();
    ~SessionLog();
    QString configure(const QStringList& words, QString& answer);
    static QStringList complete(const QStringList& words, const QString&);
    QString receive(const QJsonObject& event);

  private:
    struct State;
    std::unique_ptr<State> state;
};
