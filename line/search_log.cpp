#include "search_log.h"
#include "entries.h"
#include <QCryptographicHash>
#include <QDir>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QThread>

namespace {
constexpr qint64 maxBytes = 4 * 1024 * 1024;
QString revision(const QString& generator) {
    QFile file(generator);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) return {};
    return QString::fromLatin1(hash.result().toHex());
}

bool printable(const QJsonValue& value) {
    static const QRegularExpression control("[\\p{Cc}]");
    return value.isString() && !value.toString().contains(control);
}
}

void SearchLog::capture(const QStringList& words, const QStringList& parts, Answer& answer) {
    auto search = answer.details["search"].toObject();
    search["command"] = QJsonArray::fromStringList(words);
    search["generatorSha256"] = revision(generator);
    search["parts"] = QJsonArray::fromStringList(QStringList{"climate", "places"} + parts);
    search["completed"] = true;
    answer.details["search"] = search;
    latest = {{"version",1}, {"summary",answer.summary}, {"search",search},
              {"columns",answer.details.value("columns").toArray()}, {"rows",answer.details.value("rows").toArray()}};
}

QString SearchLog::fileCommand(const QStringList& args, QString& said, Answer& answer) {
    static const QRegularExpression label("^[A-Za-z0-9][A-Za-z0-9_-]{0,63}\\z");
    if (args.size() != 2 || !label.match(args[1]).hasMatch())
        return "Use find save NAME or find read NAME. Use letters, digits, hyphens and underscores.";
    if (folder.isEmpty()) return "No settings directory for search records.";
    const auto dir = QDir(folder).filePath("searches");
    const auto path = QDir(dir).filePath(args[1] + ".json");
    if (QFileInfo(dir).isSymLink() || QFileInfo(path).isSymLink()) return "Search records cannot use symbolic links.";
    if (args[0] == "save") {
        if (latest.isEmpty()) return "Run a search before saving a result.";
        if (!QDir().mkpath(dir)) return "Cannot create the search directory.";
        const auto bytes = QJsonDocument(latest).toJson(QJsonDocument::Compact);
        if (bytes.size() > maxBytes) return "This result exceeds the search record size limit.";
        QTemporaryFile temp(dir + "/.search-XXXXXX");
        if (!temp.open() || temp.write(bytes) != bytes.size() || !temp.flush()) return "Cannot write the search record.";
        if (QThread::currentThread()->isInterruptionRequested()) return "Command cancelled.";
        if (!temp.rename(path)) return "Cannot save the search. Choose a new name.";
        temp.setAutoRemove(false);
        published = true;
        said = "Saved " + latest["summary"].toString() + " in " + path;
        return {};
    }
    QFile file(path);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly)) return "Cannot open the search record.";
    const auto bytes = file.read(maxBytes + 1);
    const auto record = QJsonDocument::fromJson(bytes).object();
    const auto search = record["search"].toObject();
    const auto columns = record["columns"].toArray(), rows = record["rows"].toArray();
    const auto invalid = QStringLiteral("Invalid or unsupported search record.");
    if (bytes.size() > maxBytes || record["version"] != 1 || !search["completed"].toBool() ||
        !printable(record["summary"]) || !record["rows"].isArray() || !record["columns"].isArray()) return invalid;
    // Never restore saved clicks or dispatch a stored command.
    for (const auto& column : columns) if (!printable(column)) return invalid;
    for (const auto& row : rows) {
        if (!row.isArray() || row.toArray().size() != columns.size()) return invalid;
        for (const auto& cell : row.toArray()) if (!printable(cell)) return invalid;
    }
    const auto command = search["command"].toArray();
    if (command.isEmpty() || command.first() != "find") return invalid;
    for (const auto& word : command) if (!printable(word)) return invalid;
    const auto digest = revision(generator);
    const bool same = !digest.isEmpty() && digest == search["generatorSha256"];
    answer.summary = "Saved result · " + search["command"].toVariant().toStringList().join(' ') + " · " + record["summary"].toString() +
        (same ? "" : " · Generator changed or unavailable.");
    answer.details = {{"columns",columns}, {"rows",rows}, {"search",search}};
    answer.open = true;
    said = Entries::text({{"summary",answer.summary},{"details",answer.details}});
    return {};
}
