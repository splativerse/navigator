#pragma once
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

// A value can be a scalar, a vector or a structured observation. Use JSON
// for containers to preserve the types and boundaries of nested values.
inline QString valueText(const QJsonValue& v, int precision = 6) {
    if (v.isUndefined()) return "absent";
    if (v.isNull()) return "unknown";
    if (v.isBool()) return v.toBool() ? "true" : "false";
    if (v.isString()) return v.toString();
    if (v.isDouble()) return QString::number(v.toDouble(), 'g', precision);
    const auto document = v.isArray() ? QJsonDocument(v.toArray()) : QJsonDocument(v.toObject());
    return QString::fromUtf8(document.toJson(QJsonDocument::Compact));
}

// Long latitude series must not stretch the inspector across the map.
// Direct queries and the tooltip retain every component.
inline QString valueCell(const QString& text) {
    return text.size() <= 42 ? text : text.left(41) + "…";
}
