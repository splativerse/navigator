#include "line.h"

void Line::attach(QString id) {
    if (attached == id) return;
    attached = std::move(id);
    if (clockChanged) clockChanged({});
}

QString Line::setFrame(const QStringList& words, QString& said) {
    if (words.size() != 3 || (words[2] != "world" && words[2] != "focus"))
        return "Use clock frame focus or clock frame world.";
    if (commitFocus) return "Wait for Ray to confirm the focus.";
    if (words[2] == "world") {
        attach({});
        said = "Camera in the world frame.";
        return {};
    }
    if (const auto why = clockBlocked(); !why.isEmpty()) return why;
    if (preview || playback.running() || !clock.epoch)
        return "Set an explicit paused epoch with clock set SECONDS before following a focus.";
    if (!ray || !ray->shows(world.file) || !world.focus.valid(shown,clock))
        return "Open a distant body with a resolved rotating frame in Ray first.";

    commitFocus = [this, id=shown] { attach(id); };
    const auto why = ray->checkFocus(world.focus);
    if (!why.isEmpty()) commitFocus = {};
    else said = "Checking the rendered focus of " + shown + ".";
    return why;
}

QString Line::stepFrame(Line& staged, QString& said) {
    if (attached != shown || staged.shown != shown || !ray || !ray->shows(world.file) ||
        !world.focus.valid(shown,clock) || !staged.world.focus.valid(shown,staged.clock) ||
        !world.focus.compatible(staged.world.focus) || staged.world.file.isEmpty() || staged.world.file == world.file)
        return "No matching focus frame at that time and scale. Ray kept the current scene and clock.";

    // Hold the resolved graph until Ray confirms the camera and geometry
    // in the replacement scene. A refusal discards the whole pending step.
    commitFocus = [this, scene=staged.world, time=staged.clock,
                   places=std::move(staged.worlds), notes=std::move(staged.placeNotes),
                   lights=std::move(staged.illumination), bodies=std::move(staged.positions),
                   offers=std::move(staged.previewBindings), members=std::move(staged.debris)]() mutable {
        const auto was = json();
        world = std::move(scene);
        worlds = std::move(places);
        placeNotes = std::move(notes);
        illumination = std::move(lights);
        previewBindings = std::move(offers);
        positions = std::move(bodies);
        debris = std::move(members);
        adoptClock(time);
        publishChanges(was);
    };
    const auto why = ray->checkFocus(world.focus,staged.world.file,staged.clock,staged.world.focus);
    if (!why.isEmpty()) commitFocus = {};
    else said = "Following " + shown + " to " + staged.clock.text() + ".";
    return why;
}
