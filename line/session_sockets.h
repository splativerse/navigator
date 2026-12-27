#pragma once
#include <QLocalServer>
#include <QLocalSocket>
#include <functional>
#include <vector>

class Line;

// Both endpoints observe the same Line. Only control clients can dispatch commands.
class SessionSockets final : public QObject {
  public:
    using Capture = std::function<QString(QLocalSocket*)>;
    explicit SessionSockets(Line& session);
    Capture capture;
    QString listen(const QString& commands, const QString& observations);
    QString endpoint() const { return control.fullServerName(); }
    bool connected() const { return !clients.empty(); }
    bool hasNavigator() const;
    void publish(const QByteArray& event);

  private:
    Line& line;
    int visitors = 0;
    std::vector<QLocalSocket*> clients;
    QLocalServer control, watch;
    void subscribe(QLocalSocket* socket, bool observer);
    void readCommands(QLocalSocket* socket);
    void readObserver(QLocalSocket* socket);
};
