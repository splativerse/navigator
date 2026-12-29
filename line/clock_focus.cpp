#include "line.h"
#include <QJsonDocument>
#include <QFileInfo>

void Line::attach(QString id, FocusFrame::Mode mode) {
    if (attached == id && attachmentMode == mode) return;
    attachmentMode = mode;
    attached = std::move(id);
    if (clockChanged) clockChanged({});
}

QString Line::setFrame(const QStringList& words, QString& said) {
    const auto mode = FocusFrame::mode(words.value(2));
    if (words.size() != 3 || (words[2] != "world" && !mode))
        return "Use clock frame focus, translating, inertial or world.";
    if (commitFocus) return "Wait for Ray to confirm the focus.";
    if (preview || playback.running()) return "Run clock pause before changing camera frames.";
    if (words[2] == "world") {
        attach({});
        said = "Camera in the world frame.";
        return {};
    }
    if (const auto why = clockBlocked(); !why.isEmpty()) return why;
    if (!clock.epoch)
        return "Set an explicit paused epoch with clock set SECONDS before following a focus.";
    if (!ray || !ray->shows(world.file) || !world.focus.valid(shown,clock))
        return "Open a distant body with a resolved rotating frame in Ray first.";

    if (!world.focus.supports(*mode))
        return "This view lacks the requested reference frame. Use clock frame focus or world.";
    commitFocus = [this, id=shown, selected=*mode] { attach(id,selected); };
    const auto why = ray->checkFocus(world.focus);
    if (!why.isEmpty()) commitFocus = {};
    else said = "Checking the rendered focus of " + shown + ".";
    return why;
}

QString Line::stepFrame(Line& staged, QString& said) {
    const auto current = preview ? FocusFrame{previewBindings.focus[attached].toObject()} : world.focus;
    if (attached != shown || staged.shown != shown || !ray || !ray->shows(world.file) ||
        !current.valid(shown,clock) || !staged.world.focus.valid(shown,staged.clock) ||
        !current.compatible(staged.world.focus) || !staged.world.focus.supports(attachmentMode) ||
        staged.world.file.isEmpty() ||
        (!preview && staged.world.file == world.file) ||
        (preview && (staged.clock != clock || staged.world.focus.data != current.data)))
        return "No matching focus frame at that time and scale. Ray kept the current scene and clock.";

    if (preview && previewBindings.layer.requested() &&
        (!staged.world.layer.available(clock) || staged.world.layer.update() != previewBindings.layer.update() ||
         staged.world.layer.veilOptics() != previewBindings.layer.veilOptics()))
        return "The resolved atmosphere differs from the confirmed frame. Ray kept the preview.";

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
        if (preview) {
            preview = false;
            if (clockChanged) clockChanged({});
        } else adoptClock(time);
        publishChanges(was);
    };
    const auto why = preview ? ray->resolveFocus(current,staged.world.file,staged.clock,staged.world.focus)
                             : ray->checkFocus(current,staged.world.file,staged.clock,staged.world.focus,false,attachmentMode);
    if (!why.isEmpty()) commitFocus = {};
    else said = "Resolving " + shown + " at " + staged.clock.text() + ".";
    return why;
}

QString Line::sheetFolder() const {
    return followingPreview() && world.layer.requested() ? QFileInfo(world.file).absolutePath() : QString{};
}

FocusFrame Line::previewFocus(const Line& sample) const {
    const auto& layer = sample.previewBindings.layer;
    if (world.layer.requested()) {
        const auto& previous = previewBindings.layer.requested() ? previewBindings.layer : world.layer;
        if (!layer.available(sample.clock) || layer.veilOptics() != world.layer.veilOptics() ||
            (previous.sheet.contains("detail") && layer.sheet.contains("detailReason")) ||
            (previous.sheet.contains("taper") && layer.sheet.contains("taperReason"))) return {};
    }
    const FocusFrame frame{sample.previewBindings.focus[shown].toObject()};
    if (attached != shown || !ray || !ray->shows(world.file) || !frame.valid(shown,sample.clock) || !frame.hasLight() ||
        !world.focus.compatible(frame) || frame.data["center"] != world.focus.data["center"]) return {};
    return frame;
}

QString Line::playFrame(QString& said) {
    if (!ray || !ray->shows(world.file) || attached != shown || !ray->canRotate() ||
        !world.focus.valid(attached,clock) || !world.focus.hasLight() || previewBindings.focus[attached] != world.focus.data)
        return "This view lacks a matching rotation preview. Use clock set for full steps.";
    if (world.layer.requested() && (!ray->canUpdateSheet() || !world.layer.available(clock)))
        return "No live optical layer for this view. Use clock set for full steps.";
    // Capture the current camera again. It may have moved since attachment.
    // This is also the recovery point if the very first receipt is lost.
    commitFocus = [this] {
        preview = true;
        playback.play(*clock.epoch);
        if (startClockTicks) startClockTicks();
        if (clockChanged) clockChanged({});
    };
    const auto why = ray->checkFocus(world.focus,{}, {}, {},true);
    if (!why.isEmpty()) commitFocus = {};
    else said = "Checking the camera before following the rotation of " + shown + ".";
    return why;
}

bool Ray::canRotate() const {
    return focusEpoch && knows("epoch-focus") && knows("restore-view") && knows("view-sample");
}

bool Ray::rotateFocus(qint64 ticket, SessionClock before, const FocusFrame& frame, const QJsonObject& update) {
    if (!canRotate() || !running() || !ready || transferring() || since.isValid() || !next.file.isEmpty() ||
        !before.epoch || active != before || !requested.epoch || sceneSerial <= 0 ||
        focusView["sceneSerial"].toInteger() != sceneSerial || !before.matches(focusView)) return false;
    const auto& data = frame.data;
    QJsonArray command{"epoch-focus",ticket,sceneSerial,*before.epoch,data["epochSeconds"],data["id"]};
    for (const auto value : data["center"].toArray()) command.append(value);
    command.append(data["radius"]);
    command.append(data["metresPerUnit"]);
    for (const auto value : data["axis"].toArray()) command.append(value);
    command.append(data["turnDeg"]);
    for (const auto value : data["lightTowardWorld"].toArray()) command.append(value);
    command.append(data["lightStrength"]);
    if (!update.isEmpty()) {
        if (!canUpdateSheet()) return false;
        const auto token = QJsonDocument(update).toJson(QJsonDocument::Compact)
            .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
        command.append(QString::fromLatin1(token));
    }
    tell(command);
    return true;
}

bool Ray::confirmFocus(const QJsonObject& view, SessionClock after, const FocusFrame& frame) {
    auto check = view;
    if (!running() || !ready || transferring() || since.isValid() || view["scene"] != scene ||
        !requested.epoch || !after.matches(view) || !frame.matches(view,sceneSerial,requested) ||
        !validCamera(view) || !(view["focalLengthMm"].toDouble() > 0) ||
        !frame.transform(check,frame)) return false;
    active = after;
    focusView = view;
    return true;
}

QString Ray::resolveFocus(const FocusFrame& current, const QString& file, SessionClock clock, FocusFrame destination) {
    // An interrupted request may have rotated Ray one tick further. Only
    // transfer the camera paired with the last confirmed graph sample.
    auto view = focusView;
    if (!running() || !ready || transferring() || since.isValid() || !next.file.isEmpty() ||
        active != clock || view["scene"] != scene || !requested.epoch ||
        !current.matches(view,sceneSerial,view.contains("epochScope") ? requested : SessionClock{},true) ||
        !current.transform(view,destination))
        return "No confirmed focus camera for this instant. Close Ray to leave the preview.";
    for (const auto key : {"scene","epochSeconds","sceneSerial","epochScope","sceneEpochSeconds"}) view.remove(key);
    camera = QJsonDocument(view).toJson(QJsonDocument::Compact);
    focusCheck = FocusCheck{current,std::move(destination),sceneSerial,true};
    next = {file,{},true,clock,{}};
    transfer = Transfer::Opening;
    since.start();
    loads(loading());
    open();
    return {};
}
