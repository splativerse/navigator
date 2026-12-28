#pragma once
#include "session_clock.h"

// The provider supplies the frame. Navigator changes coordinates without
// deriving rotation from an orbit, spin model, or an object's name.
struct FocusFrame {
    QJsonObject data;
    bool valid(const QString& id, SessionClock clock) const;
    bool compatible(const FocusFrame& next) const;
    bool matches(const QJsonObject& rendered, qint64 serial) const;
    bool transform(QJsonObject& camera, const FocusFrame& next) const;
};
