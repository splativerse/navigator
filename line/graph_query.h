#pragma once
#include <QProcess>
#include <QTimer>
#include <functional>
class Line;

// One read at a time. The host supplies the executable and chooses the profile.
class GraphQuery {
  public:
    GraphQuery(Line& session, const QString& host, const QString& profile);
    ~GraphQuery();
    bool active() const { return process.state() != QProcess::NotRunning; }
    std::function<void()> done;

  private:
    Line& line;
    QProcess process;
    QTimer deadline;
    void report(const QString& error = {});
};
