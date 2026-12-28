#pragma once
#include <QJsonObject>
#include <QStringList>

struct Answer;

// Value state copied into a provider job. Only a completed job may replace
// the live result. Saved files contain observations, never executable actions.
struct SearchLog {
    QJsonObject latest;
    bool published = false;

    void capture(const QString& generator, const QStringList& words, const QStringList& parts, Answer& answer);
    QString fileCommand(const QString& folder, const QString& generator, const QStringList& args, QString& said, Answer& answer);
};
