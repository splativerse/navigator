#include "provider_job.h"

bool ProviderJob::needed(const Line& line, const QStringList& words) {
    const auto& command = words.first();
    if (command == "site") return true;
    if (command == "tool") return words.size() > 1;
    if (command == "cross") return line.crossing && line.signsOf && Ray::knows("pose") &&
        line.ray && line.ray->loading().isEmpty() && line.passage.value("state") != "flying" &&
        ((words.value(1) == "resume" && words.size() == 2) || (words.value(1) == "start" && !line.state.nearby.isEmpty()));
    if (command == "undo") return !line.before.empty() && !line.before.back().mapping;
    if (command == "go") return line.ray && line.scene;
    static const QStringList names{"at", "up", "near", "seed", "load", "sort", "state", "why", "find", "keep", "snapshot"};
    return names.contains(command);
}

ProviderJob::ProviderJob(const Line& line, QStringList input, const QJsonObject& session) : words(std::move(input)) {
    if (words.first() == "tool") {
        staged.tools = line.tools;
        sessionSnapshot = session;
        return;
    }
    if (words.first() == "site") {
        staged.sample = line.sample;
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
    staged.illumination = line.illumination;
    staged.placeNotes = line.placeNotes;
    staged.been = line.been;
    staged.filter = line.filter;
    staged.passing = line.passing;
    staged.shown = line.shown;
    staged.place = line.place;
    if (words.first() == "undo") staged.before.push_back(line.before.back());
}

void ProviderJob::prepare() {
    // Only the commands listed in needed() can run here. In particular,
    // travel, mapping edits and all device operations stay with the owner.
    if (words.first() == "go") refusal = staged.prepareVisit(words, visit);
    else if (words.first() == "tool") refusal = staged.tools.run(words, sessionSnapshot, result, staged.answer);
    else if (words.first() == "site") refusal = staged.inspectSite(words, sessionSnapshot["clock"].toObject(), result);
    else if (words.first() == "cross") refusal = staged.crossing(staged, words[1] == "resume", plan);
    else if (words.first() == "keep" || words.first() == "snapshot") refusal = staged.prepareExport(words, output);
    else refusal = staged.find(words.first())->run(words, result);
}

bool ProviderJob::finish(Line& line, const QString& from, const QString& pane, const QString& typed, bool cancelled, bool moreEdits) {
    // Publication is the commit point. An interrupt arriving after the
    // rename must not report a successful export as cancelled.
    return line.finish(words, from, pane, typed, cancelled && !output.published ? "Command cancelled." : refusal,
                       [&](QString& said) { return apply(line, said, moreEdits); });
}

QString ProviderJob::apply(Line& line, QString& said, bool moreEdits) {
    const auto& verb = words.first();
    if (verb == "go") return line.travel(visit, said);
    if (verb == "cross") return line.openCrossing(words, said, plan, staged);
    if (verb == "keep" || verb == "snapshot") return line.exportResult(output, said);
    said = std::move(result);
    line.answer = std::move(staged.answer);
    line.news << staged.news;
    if (verb == "find") line.nextPage = std::move(staged.nextPage);
    if (verb == "why" || verb == "find" || verb == "tool" || verb == "site") return {};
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
