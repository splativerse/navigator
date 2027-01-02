#pragma once
#include "automation.h"
#include <QThread>
#include <QJsonObject>
#include <QTimer>
#include <memory>
class Line;
class Ray;
class SessionPose;

// Translate ordinary session outcomes into completion of a program step.
// This adapter owns the foreground input queue. Automation knows no clients.
class SessionPrograms {
public:
    SessionPrograms(Line& line, Ray& ray, SessionPose& session, const QString& directory);
    void shutdown();
    ~SessionPrograms() { shutdown(); }
    Automation runner;
    std::function<void()> finished;
    // One-shot handoff after a requested startup restore and before queued input.
    std::function<bool(bool)> restored;
    enum class Work { None, Graph, Frame, Survey, Provider };
    void drain(Line& line);
    void checkSiteCapabilities(Line& line);
    void started(Work kind);
    void completed(Work kind, const QString& failure = {});
    void rendererFailed(const QString& why);
private:
    struct Held { QString text, from, pane; bool script; };
    QQueue<Held> held;
    QString pending;
    std::unique_ptr<QThread> worker;
    std::unique_ptr<QThread> siteCheck;
    bool dispatching = false, cancelled = false, stopping = false;
    QTimer ticks, frameLimit, surveys;
    qint64 frameRequest = 0;
    std::function<void(const QJsonObject&)> awaitingFrame;
    void sampleClock(Line& line);
    void pollSurvey(Line& line, Ray& ray, const SessionPose& session);
    QJsonObject previousPose;
    void cancelProvider();
    Work waiting = Work::None;
};
