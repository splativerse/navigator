#include "session_programs.h"
#include "line.h"

// No scene files, viewer calls or graph reconstruction on a browsing tick.
// Share the provider slot with foreground requests and skip missed ticks.
void SessionPrograms::sampleClock(Line& line) {
    if (!line.playback.running()) return ticks.stop();
    if (stopping || worker || !line.startup.isEmpty() || !held.isEmpty()) return;
    const auto ticket = line.playback.request();
    if (!ticket) return;
    const auto blocked = [&line] { return line.ray && line.ray->running(); };
    const auto stop = [this,&line](const QString& why) {
        ticks.stop();
        line.playback.pause();
        if (line.clockChanged) line.clockChanged();
        line.tell({{"refused", "Clock paused at the last completed sample. " + why}, {"from","clock"}});
    };
    if (blocked()) return stop("Close Ray to resume browsing time.");
    if (!SessionClock::valid(ticket->seconds)) return stop("Simulation time reached its limit.");

    auto sample = std::make_shared<Line>();
    sample->clock.epoch = ticket->seconds;
    sample->places = line.places;
    auto failure = std::make_shared<QString>();
    cancelled = false;
    worker.reset(QThread::create([sample,failure,bodies=line.data()] {
        *failure = sample->places(*sample, bodies);
    }));
    QObject::connect(worker.get(), &QThread::finished, worker.get(),
        [this,&line,blocked,stop,ticket,sample,failure] {
            worker->wait();
            worker.release()->deleteLater();
            if (cancelled) stop("Sampling was cancelled.");
            else if (blocked()) stop("Ray started during playback.");
            else if (!failure->isEmpty()) stop(*failure);
            else if (sample->worlds != line.worlds || sample->placeNotes != line.placeNotes ||
                     sample->positions.keys() != line.positions.keys() ||
                     sample->illumination.keys() != line.illumination.keys() || sample->debris.keys() != line.debris.keys())
                stop("The provider changed the set of moving objects.");
            else if (!line.playback.acknowledge({ticket->id, *sample->clock.epoch})) stop("Stale sample.");
            else {
                line.adoptSample(*sample);
                // An ordinary bodies change invalidates the whole System
                // figure. These are only the moving fields for one epoch.
                QJsonObject motion{{"clock",line.clockState()}, {"positions",line.positions},
                                   {"illumination",line.illumination}, {"debris",line.debris}};
                line.tell({{"changed","motion"},{"to",motion}});
            }
            runner.resume();
            drain(line);
            finished();
        }, Qt::QueuedConnection);
    worker->start();
}
