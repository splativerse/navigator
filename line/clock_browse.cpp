#include "session_programs.h"
#include "line.h"

namespace {
bool close(QJsonValue a, QJsonValue b) {
    return a.isDouble() && b.isDouble() &&
        std::abs(a.toDouble() - b.toDouble()) <= 2e-6 * std::max(1., std::abs(a.toDouble()));
}

bool triple(QJsonValue x, QJsonValue y) {
    const auto a = x.toArray(), b = y.toArray();
    return a.size() == 3 && b.size() == 3 &&
        close(a[0],b[0]) && close(a[1],b[1]) && close(a[2],b[2]);
}

// Ray reports logical slots. Source identifiers stay with the provider.
bool matchesPair(const QJsonObject& binding, const QJsonArray& entries, bool checkIds) {
    if (entries.size() != 2) return false;
    for (int i : {0,1}) {
        const auto source = binding[i ? "directional" : "primary"].toObject();
        const auto actual = entries[i].toObject();
        const auto intensity = source["intensity"];
        // Faint companions need a relative comparison, including below 1e-6.
        if (actual["slot"] != i || !actual["enabled"].toBool() ||
            actual["shadow"] != (i ? "local-hard" : "primary") ||
            (checkIds && source["id"] != actual["id"]) ||
            !triple(source["towardWorld"],actual["towardWorld"]) || !triple(source["color"],actual["color"]) ||
            !(intensity.toDouble() > 0) || !actual["intensity"].isDouble() ||
            std::abs(intensity.toDouble() - actual["intensity"].toDouble()) > 2e-6 * intensity.toDouble())
            return false;
    }
    return true;
}

bool applied(const QJsonObject& binding, const QJsonObject& terrain) {
    const auto sun = binding["primary"].toObject();
    if (binding.contains("directional") &&
        (terrain["epochScope"] != Ray::previewScope(true) ||
         !matchesPair(binding,terrain["directionalLights"].toArray(),false))) return false;
    return triple(sun["towardWorld"],terrain["primaryTowardWorld"]) && triple(sun["color"],terrain["primaryColor"]) &&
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
QJsonObject Line::previewLights(const Line& sample) const {
    const auto sources = sample.illumination[shown].toArray();
    if (!sample.clock.epoch || world.ground.isEmpty() || sources.size() != world.lights.size() ||
        (sources.size() != 1 && sources.size() != 2)) return {};
    for (int i = 0; i < sources.size(); ++i) {
        const auto source = sources[i].toObject();
        if (source["id"].toString().isEmpty() || source["id"] != world.lights[i].toObject()["id"] ||
            !sample.clock.matches(source)) return {};
    }
    const auto loaded = world.lights.first().toObject(), current = sources.first().toObject();
    const auto withSky = [&](QJsonObject binding) -> QJsonObject {
        if (!loaded.contains("previewSky") && !current.contains("previewSky")) return binding;
        const auto base = loaded["previewSky"].toObject();
        const auto next = current["previewSky"].toObject();
        const auto axes = loadedSkyAxes(base,next);
        if (axes.isEmpty() || base["body"] != shown || !loaded["epochSeconds"].isDouble()) return {};
        if (base.contains("spheres") || next.contains("spheres")) {
            if (!base["spheres"].isArray() || !next["spheres"].isArray()) return {};
            const auto before = base["spheres"].toArray(), after = next["spheres"].toArray();
            if (before.size() != after.size() || after.size() > 128) return {};
            for (qsizetype i=0;i<after.size();++i) {
                const auto a = before[i].toObject(), b = after[i].toObject();
                if (a["id"].toString().isEmpty() || a["id"] != b["id"] || a["radius"] != b["radius"] ||
                    a.contains("track") != b.contains("track")) return {};
            }
            if (!after.isEmpty()) binding["spheres"] = after;
        }
        binding["loadedFromWorld"] = axes;
        binding["sceneEpochSeconds"] = loaded["epochSeconds"];
        return binding;
    };
    if (sources.size() == 1) {
        const auto sun = sources[0].toObject()["previewSun"].toObject();
        if (sun.isEmpty() || !world.lights[0].toObject().contains("previewSun")) return {};
        return withSky({{"primary",sun}});
    }
    // Quick offers never create new slots. Start only on an actual paired
    // scene, then keep the loaded identities and shadow policies until pause.
    const auto binding = sample.previewBindings.lights[shown].toObject();
    const auto secondary = binding["directional"].toObject();
    if (!matchesPair(world.previewLights,world.directionalLights,true) ||
        (!preview && binding != world.previewLights) ||
        secondary["slot"] != 1 || !secondary["enabled"].toBool() || secondary["shadow"] != "local-hard" ||
        sources[0].toObject()["id"] == sources[1].toObject()["id"]) return {};
    for (int i : {0,1}) {
        const auto source = sources[i].toObject(), slot = binding[i ? "directional" : "primary"].toObject();
        if (source["id"] != slot["id"] || !triple(source["toward"],slot["towardWorld"]) ||
            !(slot["intensity"].toDouble() > 0)) return {};
    }
    return withSky(binding);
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
    sample->previewOnly = line.preview ? line.shown : QStringLiteral("-");
    sample->previewSheetFolder = line.sheetFolder();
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
                    if (line.followingPreview()) motion["focusFrame"] = line.previewBindings.focus[line.shown];
                    if (line.previewBindings.layer.requested()) motion["sheet"] = line.previewBindings.layer.sheet;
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

            frameRequest = qint64(ticket->id);
            if (line.followingPreview()) {
                const auto frame = line.previewFocus(*sample);
                const auto& layer = sample->previewBindings.layer;
                if (frame.data.isEmpty() || !line.ray->rotateFocus(frameRequest,line.clock,frame,layer.update()))
                    return publish("Cannot match the focus or its optical layer. Run clock pause to resolve the scene.");
                awaitingFrame = [&line,sample,publish,frame](const QJsonObject& reply) {
                    const auto view = reply["view"].toObject();
                    if (!reply["ok"].toBool() || !line.followingPreview() ||
                        !sample->previewBindings.layer.matches(view) ||
                        !line.ray->confirmFocus(view,sample->clock,frame))
                        return publish(reply["reason"].toString("No matching rendered focus.") +
                                       " Run clock pause to resolve the scene.");
                    publish({},view);
                };
                return frameLimit.start();
            }
            const auto binding = line.previewLights(*sample);
            if (binding.isEmpty() || !line.ray->previewLights(frameRequest,line.clock,sample->clock,binding))
                return publish("Cannot bind the preview lights. Run clock pause to resolve the scene.");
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
