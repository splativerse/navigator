#include "ray_words.h"
#include <QMap>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

// A command stands behind two spaces, and what it does below it behind six:
//   turn DEGREES
//       Turn the camera on the spot, in degrees to the left.
//       DEGREES is a number from -360 to 360.
// What has no command but only a key stands in brackets.
RayWords::RayWords(const QString& printed) {
    static const QRegularExpression command(R"(^  ([a-z][^\s]*( .*)?)$)");
    bool inside = false;
    for (const auto& line : printed.split('\n')) {
        if (const auto m = command.match(line); m.hasMatch()) words.push_back({m.captured(1), {}, {}}), inside = true;
        else if (inside && line.startsWith("      ")) words.back().about += (words.back().about.isEmpty() ? "" : " ") + line.trimmed();
        else inside = false;
    }
    // "X, Y and Z are numbers from ..." says what is typed for these names.
    static const QRegularExpression says(R"(\b([A-Z]+(?:, [A-Z]+)*(?: and [A-Z]+)?) (?:is|are) ([^.]*))"), name("[A-Z]+");
    for (auto& word : words) {
        QMap<QString, Kind> kinds;
        for (auto all = says.globalMatch(word.about); all.hasNext();) {
            const auto m = all.next();
            const auto what = m.captured(2);
            const auto kind = what.contains(QRegularExpression("\\bnumbers?\\b")) ? Number : what.startsWith("on or off") ? Switch : Text;
            for (auto each = name.globalMatch(m.captured(1)); each.hasNext();) kinds.insert(each.next().captured(), kind);
        }
        for (auto value : word.usage.split(' ').mid(1)) {
            value.remove('[').remove(']');
            word.values.push_back(value == "on/off" ? Switch : kinds.value(value, Text));
        }
    }
}

const RayWords::Word* RayWords::find(const QString& name) const {
    const auto it = std::find_if(words.begin(), words.end(), [&](const Word& w) { return w.name() == name; });
    return it == words.end() ? nullptr : &*it;
}
QStringList RayWords::names() const {
    QStringList all;
    for (const auto& w : words) all << w.name();
    return all;
}

static QString wrapped(const QString& text, int indent, int width = 100) {
    QString out, line;
    for (const auto& word : text.split(' ', Qt::SkipEmptyParts)) {
        if (!line.isEmpty() && indent + line.size() + 1 + word.size() > width) out += QString(indent, ' ') + line + "\n", line.clear();
        line += (line.isEmpty() ? "" : " ") + word;
    }
    return out + QString(indent, ' ') + line;
}
QString RayWords::help(const QString& name) const {
    if (name.isEmpty()) return wrapped(names().join(' '), 0) + "\nscene NAME opens one of Ray's own scenes. help NAME explains a word, such as help exposure.";
    const auto* w = find(name);
    return w ? w->usage + "\n" + wrapped(w->about, 2) : QString();
}

// A word can stand where a number usually does, as in exposure camera -1, and
// moves what follows. So what does not fit is taken for what it looks like.
QJsonValue RayWords::value(const QString& typed, Kind kind) {
    if (kind == Text) return typed;
    const auto low = typed.toLower();
    if (kind != Number || low == "on" || low == "off") {
        if (low == "on" || low == "true") return true;
        if (low == "off" || low == "false") return false;
    }
    bool number = false;
    const double v = typed.toDouble(&number);
    return number && std::isfinite(v) ? QJsonValue(v) : QJsonValue(typed);
}

std::pair<QJsonArray, QString> RayWords::parse(const QString& line) const {
    QStringList typed;
    QChar quote;
    bool open = false; // a word that may still be empty
    for (const QChar c : line) {
        if (quote.isNull() && c.isSpace()) { open = false; continue; }
        if (!open) typed << QString(), open = true;
        if (c == quote) quote = {};
        else if (quote.isNull() && (c == '"' || c == '\'')) quote = c;
        else typed.last() += c;
    }
    if (typed.isEmpty()) return {};
    if (!quote.isNull()) return {{}, QString("A quote is still open: ") + quote};
    const auto* w = find(typed[0]);
    QJsonArray args{typed[0]};
    for (int i = 1; i < typed.size(); ++i) args << value(typed[i], w && size_t(i) <= w->values.size() ? w->values[size_t(i) - 1] : typed[0] == "scene" ? Text : Any);
    return {args, {}};
}
