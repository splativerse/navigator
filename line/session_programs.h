#pragma once
#include "automation.h"
class Line;
class Ray;

// Translate ordinary session outcomes into completion of a program step.
// This adapter owns the foreground input queue. Automation knows no clients.
class SessionPrograms {
public:
    SessionPrograms(Line& line, Ray& ray, const QString& directory);
    Automation runner;
    std::function<void()> finished;
    enum class Work { None, Graph, Frame, Survey };
    void drain(Line& line);
    void started(Work kind);
    void completed(Work kind, const QString& failure = {});
    void rendererFailed(const QString& why);
private:
    struct Held { QString text, from, pane; bool script; };
    QQueue<Held> held;
    QString pending;
    bool dispatching = false;
    Work waiting = Work::None;
};
