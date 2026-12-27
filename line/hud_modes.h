#pragma once
#include <QStringList>

// The menu and Tab share the words understood by Ray's hud command.
inline QStringList hudModes() { return {"off", "minimal", "full", "maximum", "solid", "translucent"}; }
