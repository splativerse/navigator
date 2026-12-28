#pragma once
#include "session_clock.h"
#include <QJsonArray>

// Three columns taking current world directions into a loaded angular catalogue.
// Empty if either basis is invalid or the catalogue changed.
QJsonArray loadedSkyAxes(const QJsonObject& loaded, const QJsonObject& current);

// The provider supplies the frame. Navigator changes coordinates without
// deriving rotation from an orbit, spin model, or an object's name.
struct FocusFrame {
    QJsonObject data;
    bool valid(const QString& id, SessionClock clock) const;
    bool compatible(const FocusFrame& next) const;
    static QString previewScope() { return "focus-rotation-preview"; }
    bool sameAttachment(const QJsonObject& saved) const;
    bool hasLight() const;
    bool matches(const QJsonObject& rendered, qint64 serial, SessionClock base = {}, bool requireLight = false) const;
    bool transform(QJsonObject& camera, const FocusFrame& next) const;
};
