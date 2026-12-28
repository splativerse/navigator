#pragma once

#include "orbits.h"
#include "reference.h"
#include "scale.h"
#include "scope_strip.h"
#include <QStackedWidget>

// Both docks belong to one browser. The session owns the generated system
// focus. Atlas snapshots and view history belong to this window.
class Navigation {
  public:
    struct Views {
        ScopeStrip *system, *spatial;
        QStackedWidget *summary, *projection, *details;
        FigurePane* drawing;
        OrbitsPane* space;
        ValuesPane* values;
        ScalePane *overview, *comparison;
        ReferencePane *diagram, *map;
        QLabel* facts;
        std::function<void()> findNearby;
    };
    Navigation(Link& source, Views views);

  private:
    struct Frame {
        QString local, selection, system, neighbor;
        int level = scope::local;
        double column = 0;
        QJsonObject atlas;
        ReferencePane::Camera diagram, map;
        std::optional<OrbitsPane::Camera> camera;
    };
    Link& link;
    Views v;
    Frame current;
    std::optional<Frame> leaving;
    QList<Frame> past, future;
    struct Pending {
        bool forward;
        Frame departure, destination;
        int steps = 1;
    };
    std::optional<Pending> restoring;
    bool acceptFrame = true;

    Frame capture() const;
    int previousSystemSteps() const;
    void history(bool forward, int steps = 1);
    void enter(Frame destination, bool restore = false, bool zoom = false);
    void show();
    void select(const QString& id);
    void controls();
    void nearby(const QString& id, bool activate);
    void open(const QString& id);
    void event(const QJsonObject& change);
    QStringList path() const;
};
