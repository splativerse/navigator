#pragma once
#include <QJsonObject>
#include <QStringList>

// Shared by all clients of this session. Key events carry a chord. Only
// this module maps the chord to a command and resolves the live selection.
struct SessionControls {
    QString selection, spot; // canonical surface coordinates when the pick was on a map
    void clear() { selection.clear(); spot.clear(); }
    QJsonObject bindings{{"`",":compact"},{"~",":expand"}};
    void load(const QString& folder);
    QString bind(const QString& chord, const QString& line);
    QString listing() const;
    QJsonValue property(const QString& id, const QJsonObject& body, const QString& name) const;
    QString expand(QStringList& words, const QJsonObject& body, const QStringList& places) const;
};
