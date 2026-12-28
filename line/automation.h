#pragma once
#include <QDir>
#include <QQueue>
#include <QElapsedTimer>
#include <QTimer>
#include <functional>

// One ordered command stream. The host supplies the dispatcher and an
// optional completion fence. Timers always yield to the other clients.
class Automation {
public:
    explicit Automation(QDir root);
    std::function<bool(const QString&)> dispatch;
    std::function<bool()> occupied;
    std::function<void()> interrupt;
    void resume();
    std::function<void(const QString&)> fence;
    std::function<void(QString,bool,bool)> done;
    QString run(const QStringList& words, QString& said);
    bool active() const { return !name.isEmpty(); }
    bool awaiting() const { return !token.isEmpty(); }
    bool expects(const QString& receipt) const { return awaiting() && token == receipt.section(' ',0,0); }
    bool blocking() const { return active() && !background; }
    void acknowledged(const QString& token);
    void failed(const QString& reason);
    void cancel();
    bool failedExit = false;
private:
    struct Step { int line; QString text; int delay = -1; };
    QDir root;
    QTimer timer;
    QElapsedTimer idle;
    void check();
    QQueue<Step> steps, cleanup;
    QString name, token, problem;
    int current = 0;
    bool paused = false, background = false, exitAfter = false, stopping = false;
    void advance();
    void stop(const QString& reason);
};
