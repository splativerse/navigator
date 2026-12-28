#include "session_programs.h"
#include "line.h"

namespace {
bool applied(const QJsonObject& sun, const QJsonObject& terrain) {
    const auto close = [](QJsonValue a, QJsonValue b) {
        return a.isDouble() && b.isDouble() &&
            std::abs(a.toDouble() - b.toDouble()) <= 1e-5 * std::max(1., std::abs(a.toDouble()));
    };
    const auto triple = [&](const char* key, const char* field) {
        const auto a = sun[key].toArray(), b = terrain[field].toArray();
        return a.size() == 3 && b.size() == 3 &&
            close(a[0],b[0]) && close(a[1],b[1]) && close(a[2],b[2]);
    };
    return triple("towardWorld","primaryTowardWorld") && triple("color","primaryColor") &&
        close(sun["ambient"],terrain["primaryAmbient"]) &&
        close(sun["intensity"],terrain["primaryIntensity"]) &&
        close(sun["radiusDeg"],terrain["primaryRadiusDeg"]);
}
}

bool Line::confirmPreview(const QJsonObject& view, SessionClock target) {
    return preview && ray && ray->shows(world.file) && ray->confirmSun(view,target,world.datum);
}

// The binding belongs to the adapter. Never infer display parameters
// from astronomical flux or silently substitute a different light.
QJsonObject Line::previewSun(const QString& id) const {
    const auto sources = illumination[id].toArray();
    if (sources.size() != 1) return {};
    const auto source = sources.first().toObject();
    if (!clock.epoch || !clock.matches(source)) return {};
    return source["previewSun"].toObject();
}

// A tick never writes a temporary scene or reloads the renderer.
// Share the provider slot with foreground requests and skip missed ticks.
void SessionPrograms::sampleClock(Line& line) {
    if (!line.playback.running()) return ticks.stop();
    if (stopping || worker || awaitingFrame || !line.startup.isEmpty() || !held.isEmpty()) return;
    const auto ticket = line.playback.request();
    if (!ticket) return;
    const auto blocked = [&line] { return line.preview != bool(line.ray && line.ray->running()); };
    const auto stop = [this,&line](const QString& why) {
        ticks.stop();
        line.playback.pause();
        if (line.clockChanged) line.clockChanged({});
        line.tell({{"refused", "Clock paused at the last completed sample. " + why}, {"from","clock"}});
    };
    if (blocked()) return stop("The active viewer changed.");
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
            auto publish = [this,&line,sample,stop,ticket](QString reason, QJsonObject view = {}) {
                if (!reason.isEmpty()) stop(reason);
                else if (!line.playback.acknowledge({ticket->id, *sample->clock.epoch})) stop("Stale sample.");
                else {
                    line.adoptSample(*sample,view);
                    QJsonObject motion{{"clock",line.clockState()}, {"positions",line.positions},
                                       {"illumination",line.illumination}, {"debris",line.debris}};
                    if (!view.isEmpty()) motion["applied"] = view;
                    line.tell({{"changed","motion"},{"to",motion}});
                }
                runner.resume();
                drain(line);
                finished();
            };
            if (cancelled) return publish("Sampling was cancelled.");
            if (blocked()) return publish("The active viewer changed.");
            if (!failure->isEmpty()) return publish(*failure);
            if (sample->worlds != line.worlds || sample->placeNotes != line.placeNotes ||
                sample->positions.keys() != line.positions.keys() ||
                sample->illumination.keys() != line.illumination.keys() || sample->debris.keys() != line.debris.keys())
                return publish("The provider changed the set of moving objects.");
            if (!line.preview) return publish({});

            const auto binding = sample->previewSun(line.shown);
            const auto source = [](const Line& owner, const QString& id) {
                return owner.illumination[id].toArray().at(0).toObject()["id"].toString();
            };
            const auto name = source(line,line.shown);
            frameRequest = qint64(ticket->id);
            if (binding.isEmpty() || name.isEmpty() || name != source(*sample,line.shown) ||
                !line.ray->previewSun(frameRequest,line.clock,sample->clock,binding))
                return publish("Cannot bind the preview light. Run clock pause to resolve the scene.");
            awaitingFrame = [&line,sample,publish,binding](const QJsonObject& reply) {
                const auto view = reply["view"].toObject();
                if (!reply["ok"].toBool() || !applied(binding,view["terrain"].toObject()) ||
                    !line.confirmPreview(view,sample->clock))
                    return publish(reply["reason"].toString("No matching completed preview frame.") +
                                   " Run clock pause to resolve the scene.");
                publish({},view);
            };
            frameLimit.start();
        }, Qt::QueuedConnection);
    worker->start();
}
