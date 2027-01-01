#pragma once
#include "line.h"

// One resolved command. The worker never owns a pointer to the live Line,
// Ray process, sockets, settings, or command history. Its result is applied
// by Line::finish on the session thread, after joining the worker.
class ProviderJob {
  public:
    static bool needed(const Line& line, const QStringList& words);
    static bool supportsShoreline(const decltype(Line::sample)& sample);
    ProviderJob(const Line& line, QStringList words, const QJsonObject& session);
    void prepare();
    void prepareUpgrade(const QString& target);
    Line::Scene takeUpgrade() { return std::move(staged.world); }
    bool finish(Line& line, const QString& from, const QString& pane, const QString& typed, bool cancelled, bool moreEdits);

  private:
    QString apply(Line& line, QString& said, bool moreEdits);
    Line staged;
    Line::Visit visit{};
    Line::Export output;
    Passage::Prepared plan;
    QJsonObject sessionSnapshot;
    QStringList words;
    QString refusal, result;
};
