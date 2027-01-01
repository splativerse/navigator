#include "provider_job.h"
#include <QJsonDocument>
#include <algorithm>

namespace {
bool cacheProperty(const QStringList& words) {
    return (words.first() == "get" || words.first() == "set" || words.first() == "unset")
        && words.value(1).startsWith("cache.");
}
}

bool ProviderJob::supportsShoreline(const decltype(Line::sample)& sample) {
    if (!sample) return false;
    const auto reply = sample({"--schema"}, {});
    if (reply.code) return false;
    const auto providers = QJsonDocument::fromJson(reply.out).object()["providers"].toArray();
    bool point = false, area = false;
    for (const auto value : providers) {
        const auto item = value.toObject();
        if (item["name"] == "ray.terrain.sea-covered") point = true;
        if (item["name"] == "ray.terrain.wet-share")
            area = (!item.contains("footprints") || item["footprints"] == true) &&
                   (!item.contains("acceptsResolution") || item["acceptsResolution"] == true);
    }
    return point && area;
}

bool ProviderJob::needed(const Line& line, const QStringList& words) {
    const auto& command = words.first();
    if (command == "clock") return words.size() > 1 && words[1] != "speed" && words[1] != "frame";
    if (command == "site") return true;
    if (command == "cache" || cacheProperty(words)) return true;
    if (command == "tool") return words.size() > 1;
    if (command == "cross") return line.crossing && line.signsOf && Ray::knows("pose") &&
        line.ray && line.ray->loading().isEmpty() && line.passage.value("state") != "flying" &&
        ((words.value(1) == "resume" && words.size() == 2) || (words.value(1) == "start" && !line.state.nearby.isEmpty()));
    if (command == "undo") return !line.before.empty() && !line.before.back().mapping;
    if (command == "go") return line.ray && line.scene;
    static const QStringList names{"at", "up", "near", "seed", "load", "sort", "state", "why", "find", "pin", "keep", "snapshot"};
    return names.contains(command);
}

ProviderJob::ProviderJob(const Line& line, QStringList input, const QJsonObject& session) : words(std::move(input)) {
    staged.clock = line.clock;
    staged.systemParts = line.systemParts;
    staged.settingsFolder = line.settingsFolder;
    staged.generatorPath = line.generatorPath;
    if (words.first() == "find") staged.searchLog = line.searchLog;
    if (words.first() == "pin") {
        staged.graph = line.graph;
        staged.state = line.state;
        staged.bodies = line.bodies;
        staged.worlds = line.worlds;
        return;
    }
    if (words.first() == "clock") {
        refusal = line.clockBlocked();
        if (words.size() == 2 && words[1] == "play") {
            if (!line.attached.isEmpty() && line.attachmentMode != FocusFrame::Mode::Focus)
                refusal = "Use clock step with this frame. Switch to clock frame focus for live rotation.";
            else if (!line.places) refusal = "Clock playback requires a provider for moving positions.";
            else if (line.preview && !line.playback.running())
                refusal = "Run clock pause to resolve the interrupted preview first.";
            else if (line.attached.isEmpty() && line.ray && line.ray->running()) {
                if (!line.ray->canPreview(line.world.lights.size() == 2))
                    refusal = "This renderer cannot preview the loaded lights. Browse without Ray to play time.";
                else if (!line.clock.epoch)
                    refusal = "Run clock set 0 and wait for the physical scene before playing.";
                else if (line.previewLights(line).isEmpty())
                    refusal = "This view lacks matching surface light bindings. Browse without Ray to play time.";
                else if (line.ray->sceneSerial <= 0)
                    refusal = "Wait for the first camera sample before playing.";
            }
        }
        staged.playback = line.playback;
        staged.preview = line.preview;
        staged.attached = line.attached;
        staged.attachmentMode = line.attachmentMode;
        if (!line.attached.isEmpty() && words[1] == "reset")
            refusal = "Run clock frame world before resetting time.";
    }
    if (words.first() == "tool" || words.first() == "cache" || cacheProperty(words)) {
        staged.tools = line.tools;
        if (!line.preview) sessionSnapshot = session;
        else sessionSnapshot["clock"] = line.clockState();
        if (!line.lastSite.isEmpty()) sessionSnapshot["site"] = line.lastSite;
        return;
    }
    if (words.first() == "site") {
        staged.sample = line.sample;
        staged.mapCell = line.mapCell;
        staged.illumination = line.illumination;
        staged.state = line.state;
        staged.bodies = line.bodies;
        staged.about = line.about;
        sessionSnapshot = session;
        return;
    }
    // Build a fresh dispatcher so word callbacks refer to this detached
    // instance. Copy value inputs only. Keep the session's single provider
    // cache exclusively assigned to this job until the handoff.
    staged.generate = line.generate;
    staged.beyond = line.beyond;
    staged.places = line.places;
    staged.surface = line.surface;
    if (words.first() == "go" || !line.shown.isEmpty()) staged.scene = line.workerScene();
    if (words.first() == "snapshot" && line.snapshot) {
        staged.snapshot = [draw=line.snapshot()] { return draw; };
        staged.plates = line.plates;
    }
    staged.crossing = line.crossing;
    staged.systems = line.systems;
    staged.state = line.state;
    staged.from = line.from;
    staged.about = line.about;
    staged.bodies = line.bodies;
    staged.first = line.first;
    staged.properties = line.properties;
    staged.signsOf = line.signsOf;
    staged.catalogue = line.catalogue;
    staged.neighborhood = line.neighborhood;
    staged.nextPage = line.nextPage;
    staged.worlds = line.worlds;
    staged.previewBindings = line.previewBindings;
    staged.illumination = line.illumination;
    staged.debris = line.debris;
    staged.positions = line.positions;
    staged.placeNotes = line.placeNotes;
    staged.been = line.been;
    staged.filter = line.filter;
    staged.passing = line.passing;
    staged.shown = line.shown;
    staged.place = line.place;
    if (words.first() == "clock" && (!line.ray || !line.ray->shows(line.world.file)))
        staged.shown.clear();
    if (words.first() == "undo") staged.before.push_back(line.before.back());
}

void ProviderJob::prepareUpgrade(const QString& target) {
    staged.world = staged.scene(staged.sceneData(), staged.shown, target, staged.clock);
}

void ProviderJob::prepare() {
    // Only the commands listed in needed() can run here. In particular,
    // travel, mapping edits and all device operations stay with the owner.
    if (!refusal.isEmpty()) return;
    if (words.first() == "clock") refusal = staged.prepareClock(words, result);
    else if (words.first() == "go") refusal = staged.prepareVisit(words, visit);
    else if (words.first() == "tool" || words.first() == "cache" || cacheProperty(words)) {
        auto request = words;
        if (cacheProperty(words)) {
            const bool write = words.first() == "set";
            if (words.size() != (write ? 3 : 2)) {
                refusal = "Use get KEY, set KEY VALUE or unset KEY.";
                return;
            }
            request[1] = words[1].mid(6);
            if (write && words[2] == "none") {
                request.removeLast();
                request[0] = "unset";
            }
            request.prepend("cache");
        }
        if (request.first() == "cache") request.prepend("tool");
        refusal = staged.tools.run(request, sessionSnapshot, result, staged.answer);
    }
    else if (words.first() == "pin") refusal = staged.configurePin(words, result, output.published);
    else if (words.first() == "site") refusal = staged.inspectSite(words, sessionSnapshot["clock"].toObject(), result);
    else if (words.first() == "cross") refusal = staged.crossing(staged, words[1] == "resume", plan);
    else if (words.first() == "keep" || words.first() == "snapshot") refusal = staged.prepareExport(words, output);
    else refusal = staged.find(words.first())->run(words, result);
    if (words.first() == "find" && refusal.isEmpty() && words.value(1) != "save" && words.value(1) != "read")
        staged.searchLog.capture(staged.generatorPath, words, staged.systemParts, staged.answer);
}

bool ProviderJob::finish(Line& line, const QString& from, const QString& pane, const QString& typed, bool cancelled, bool moreEdits) {
    if (line.playback.running() && words == QStringList{"clock","pause"} && (cancelled || !refusal.isEmpty())) {
        // A failed final query still stops the timer at the last known instant.
        line.playback.pause();
        if (line.clockChanged) line.clockChanged({});
        refusal += " Clock paused at the last completed sample.";
    }
    // Publication is the commit point. An interrupt arriving after the
    // rename must not report a successful export as cancelled.
    return line.finish(words, from, pane, typed, cancelled && !output.published && !staged.searchLog.published ? "Command cancelled." : refusal,
                       [&](QString& said) { return apply(line, said, moreEdits); });
}

QString ProviderJob::apply(Line& line, QString& said, bool moreEdits) {
    const auto& verb = words.first();
    if (verb == "clock") {
        if (const auto why = line.clockBlocked(); !why.isEmpty()) return why;
        if (staged.attached != line.attached || staged.attachmentMode != line.attachmentMode) return "The camera frame changed while preparing the clock. Try again.";
        const bool play = words[1] == "play", pause = words[1] == "pause";
        const bool switching = play ? !line.playback.running() : pause && (line.playback.running() || line.preview);
        if (staged.clock == line.clock && !switching) {
            said = line.clockText();
            return {};
        }
        if (!play && !staged.shown.isEmpty() && staged.world.datum != line.world.datum)
            return "Changing time would change the terrain reference. Ray kept its current scene and clock.";
        if (!line.attached.isEmpty()) {
            if (play) return line.playFrame(said);
            if (pause) {
                line.playback.pause();
                if (line.clockChanged) line.clockChanged({});
            }
            return line.stepFrame(staged,said);
        }
        const auto was = line.json();
        if (play) {
            line.preview = !staged.shown.isEmpty();
            line.playback.play(*staged.clock.epoch);
            if (line.startClockTicks) line.startClockTicks();
        }
        if (pause) line.playback.pause();
        if (pause && staged.shown.isEmpty()) line.preview = false;
        line.adoptSample(staged);
        if (pause && line.preview) {
            // A lost receipt can leave the viewer ahead of the last
            // observation. Rebuild even when the filenames match.
            line.resolvingPreview = std::move(staged.world);
            const auto& scene = *line.resolvingPreview;
            line.ray->show(scene.file,line.goal(),true,line.clock,scene.datum);
            said = "Resolving the full scene at the last confirmed preview frame.";
            return {};
        }
        said = line.clockText();
        if (!play && !staged.shown.isEmpty()) line.follow(std::move(staged.world));
        line.publishChanges(was);
        return {};
    }
    if (verb == "go") return line.travel(visit, said);
    if (verb == "cross") return line.openCrossing(words, said, plan, staged);
    if (verb == "keep" || verb == "snapshot") return line.exportResult(output, said);
    said = std::move(result);
    if (verb == "pin") {
        line.pinnedOrbit = staged.pinnedOrbit;
        if (line.tell) line.tell({{"changed","pinnedOrbit"},{"to",line.pinnedOrbit}});
        return {};
    }
    if (verb == "site" && staged.answer.details.contains("site"))
        line.lastSite = staged.answer.details.value("site").toObject();
    line.answer = std::move(staged.answer);
    line.news << staged.news;
    if (verb == "find") line.nextPage = std::move(staged.nextPage);
    if (verb == "find") line.searchLog.latest = std::move(staged.searchLog.latest);
    if (verb == "why" || verb == "find" || verb == "tool" || verb == "cache" || cacheProperty(words) || verb == "site") return {};
    if (verb == "at" || verb == "up") {
        line.focusOn(staged.state.at);
        return {};
    }

    line.applySystem(staged, verb == "undo", moreEdits);
    return {};
}

void Line::applySystem(Line& staged, bool undo, bool moreEdits) {
    // Reconcile against the live viewer. It may have moved or closed while
    // the provider was working. Do not overwrite observer or selection with
    // the copy used for generation.
    const auto was = json();
    if (undo) before.pop_back();
    else if (!(state == staged.state)) before.push_back({state});
    if (state.at != staged.state.at || state.seed != staged.state.seed) from = 0;
    const bool switched = signsOf == staged.signsOf && state.nearby != staged.state.nearby;
    const bool reattached = switchSystem(staged.state);
    adoptData(staged);
    if (!body(controls.selection)) controls.clear();
    findPlates();
    // A burst of edits publishes each graph result, with only one reload.
    // Retain the latest good scene if the following edit fails or is cancelled.
    deferredScene.reset();
    if (!reattached && !shown.isEmpty()) {
        deferredScene = std::move(staged.world);
        if (!moreEdits) flushFollow();
    }
    publishChanges(was, switched);
}

QString Line::clockBlocked() const {
    if (!passage.isEmpty()) return "Leave the crossing with go before changing the clock.";
    if (ray && !ray->loading().isEmpty()) return "Wait for Ray to finish loading before changing the clock.";
    if (departure) return "Return to the system shown in Ray before changing the clock.";
    if (ray && ray->running() && !ray->shows(world.file))
        return "Open a generated body or close Ray before changing the session clock.";
    return {};
}

void Line::previewLoaded(const QString& status) {
    if (auto candidate = std::exchange(upgrading, {})) {
        if (status == "deferred") {
            surveyVisit.request = candidate->visitId;
            surveyVisit.prepared = std::move(candidate);
        } else if (status == "shows") {
            world = std::move(*candidate);
            place = surveyVisit.target;
            surveyVisit = {world.visitId,place,{},{}};
            explain();
            ray->said("Terrain survey adopted at the current camera.");
        }
        return;
    }
    if (auto commit = std::exchange(commitFocus, {})) {
        if (status == "shows") commit();
        return;
    }
    if (!resolvingPreview) return;
    auto full = std::exchange(resolvingPreview, {});
    if (status != "shows" && status != "restore failed") return;
    // If camera restoration failed the new scene still loaded. The
    // observer separately keeps the previous confirmed checkpoint.
    world = std::move(*full);
    preview = false;
    if (clockChanged) clockChanged({});
}

QString Line::prepareClock(const QStringList& words, QString& said) {
    SessionClock wanted;
    if (words.size() == 2 && words[1] == "play") {
        if (playback.running()) return {};
        wanted.epoch = clock.epoch.value_or(0);
    } else if (words.size() == 2 && words[1] == "pause") {
        if (preview) wanted = clock; // resolve the last frame the observer actually saw
        else if (playback.running()) wanted.epoch = std::clamp(playback.requested(), -1e12, 1e12);
        else return {};
    } else if (words.size() == 3 && words[1] == "step") {
        QString value = words[2];
        const auto unit = value.right(1);
        const double scale = unit == "d" ? 86400 : unit == "h" ? 3600 : unit == "m" ? 60 : 1;
        if (scale != 1 || unit == "s") value.chop(1);
        bool ok = false;
        const double delta = value.toDouble(&ok) * scale;
        if (!ok || !std::isfinite(delta) || delta == 0)
            return "Use clock step with a nonzero duration such as +600, -30s, 5m, -1h or 2d.";
        const double start = clock.epoch.value_or(0);
        const double end = start + delta;
        if (!SessionClock::valid(end)) return "The resulting time must be between -1e12 and 1e12 seconds.";
        if (end == start) return "That step is too small at this epoch.";
        wanted.epoch = end;
    } else if (words.size() == 3 && words[1] == "set") {
        bool ok = false;
        const double seconds = words[2].toDouble(&ok);
        if (!ok || !SessionClock::valid(seconds)) return "Use finite seconds from -1e12 to 1e12.";
        wanted.epoch = seconds;
    } else if (words.size() != 2 || words[1] != "reset") {
        return "Use clock, clock set SECONDS, clock step DELTA, clock reset, clock speed RATE, clock play or clock pause.";
    }
    said = wanted.text();
    if (clock == wanted && !preview) return {};
    clock = wanted;
    if (places) {
        if (const auto why = places(*this, data()); !why.isEmpty()) return why;
    }
    if (!shown.isEmpty()) {
        world = scene(sceneData(), shown, place, clock);
        if (!world.refused.isEmpty()) return world.refused;
    }
    return {};
}

void Line::adoptSample(Line& staged, const QJsonObject& frame) {
    worlds = std::move(staged.worlds);
    debris = std::move(staged.debris);
    positions = std::move(staged.positions);
    illumination = std::move(staged.illumination);
    previewBindings = std::move(staged.previewBindings);
    placeNotes = std::move(staged.placeNotes);
    clock = staged.clock;
    if (clockChanged) clockChanged(frame);
}

QJsonObject Line::savedClock() const {
    auto state = clock.json();
    if (!attached.isEmpty()) {
        state["frame"] = FocusFrame::label(attachmentMode);
        state["focusId"] = attached;
    }
    return state;
}

QJsonObject Line::clockState() const {
    auto state = savedClock();
    if (preview) state["scope"] = followingPreview() ? FocusFrame::previewScope() : Ray::previewScope(world.lights.size() == 2);
    if (playback.running()) state["paused"] = false;
    if (playback.running() || playback.speed() != 1) state["speed"] = playback.speed();
    return state;
}

QString Line::clockText() const {
    if (!attached.isEmpty() && !preview)
        return clock.text() + " · " + FocusFrame::label(attachmentMode) + " · " + attached;
    if (preview) return QString::number(clock.epoch.value_or(0),'g',12) +
        (playback.running() ? " s · playing" : " s · stopped") +
        (followingPreview() ? " · following " + attached + " rotation only" :
         world.lights.size() == 2 ? " · two-light preview" : " · primary light preview") +
        " · speed " + QString::number(playback.speed(),'g',12) +
        " · clock pause resolves the full scene";
    if (!playback.running() && playback.speed() == 1) return clock.text();
    const auto seconds = QString::number(clock.epoch.value_or(0),'g',12);
    return seconds + (playback.running() ? " s · playing" : clock.epoch ? " s · paused · physical epoch" : " s · paused · authored lighting")
           + " · speed " + QString::number(playback.speed(),'g',12);
}

void Line::adoptClock(SessionClock next) {
    if (next == clock) return;
    clock = next;
    if (clockChanged) clockChanged({});
}
