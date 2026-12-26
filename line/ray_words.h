#pragma once
#include <QJsonArray>
#include <QString>
#include <QStringList>
#include <utility>
#include <vector>

// The words that Ray understands, read from what `ray --commands` prints. They
// serve Tab, the help, and the form of a command. Whether a command is right is
// for Ray to say.
class RayWords {
  public:
    explicit RayWords(const QString& printed = {});
    bool empty() const { return words.empty(); }
    bool knows(const QString& name) const { return find(name); }
    QStringList names() const;
    QString help(const QString& name = {}) const; // of all, or of one
    // A typed line as Ray reads it: ["turn",90]. Or what is wrong with its quotes.
    std::pair<QJsonArray, QString> parse(const QString& line) const;

  private:
    enum Kind { Any, Number, Switch, Text };
    struct Word {
        QString usage, about;
        std::vector<Kind> values;
        QString name() const { return usage.section(' ', 0, 0); }
    };
    std::vector<Word> words;
    const Word* find(const QString& name) const;
    static QJsonValue value(const QString& typed, Kind kind);
};
