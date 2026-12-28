#pragma once
#include "session_clock.h"
#include <QJsonArray>

// Three columns taking current world directions into a loaded angular catalogue.
// Empty if either basis is invalid or the catalogue changed.
QJsonArray loadedSkyAxes(const QJsonObject& loaded, const QJsonObject& current);

// Check the actual mutable fields of every submitted sphere, including
// orbit guides. A partial report cannot confirm the surface frame.
bool confirmedSpheres(const QJsonArray& expected, const QJsonObject& report, SessionClock clock);

// The provider supplies the frame. Navigator changes coordinates without
// deriving rotation from an orbit, spin model, or an object's name.
struct FocusFrame {
    QJsonObject data;
    // An unattached camera keeps the scene's own coordinates ("world").
    enum class Mode { Focus, Translating, Inertial };
    static std::optional<Mode> mode(const QString& name);
    static QString label(Mode mode);
    bool supports(Mode mode) const;
    bool valid(const QString& id, SessionClock clock) const;
    bool compatible(const FocusFrame& next) const;
    static QString previewScope() { return "focus-rotation-preview"; }
    bool sameAttachment(QJsonObject saved, Mode mode = Mode::Focus) const;
    bool hasLight() const;
    bool matches(const QJsonObject& rendered, qint64 serial, SessionClock base = {}, bool requireLight = false) const;
    bool transform(QJsonObject& camera, const FocusFrame& next, Mode mode = Mode::Focus) const;
};
