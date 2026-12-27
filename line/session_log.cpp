#include <spdlog/logger.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/ostream_sink.h>
#include "session_log.h"
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <sstream>
#include <utility>

namespace {
using namespace spdlog::level;
const QStringList levels{"trace","debug","info","warn","error","critical","off"};
const QStringList sources{"all","session","graph","program","ray","shaders"};
const QString pattern = "%Y-%m-%d %H:%M:%S.%e [%l] %v";
int severity(QString word) {
    return levels.indexOf(word == "warning" ? "warn" : word);
}

struct Message {
    level_enum level;
    QString source, text;
};

Message describe(const QJsonObject& event) {
    const auto from = event["from"].toString();
    const auto key = event["changed"].toString();
    const auto value = event["to"];
    if (event.contains("refused"))
        return {err, sources.contains(from) ? from : "session", event["refused"].toString()};
    if (event.contains("ray")) {
        const auto text = event["ray"].toString();
        const bool shader = text.startsWith("Shaders:") || text.startsWith("Shader for bodies") ||
                            text.startsWith("Shaders are ready") || text.startsWith("Preparing the shaders");
        const auto level = text.startsWith("Fatal",Qt::CaseInsensitive) ? critical :
                           text.startsWith("Error",Qt::CaseInsensitive) ? err :
                           text.startsWith("Warning",Qt::CaseInsensitive) ? warn : shader ? info : debug;
        return {level, shader ? "shaders" : "ray", text};
    }
    if (event["programDone"].toBool()) return {info,"program",event["said"].toString()};
    if (key == "graph") {
        const auto graph = value.toObject();
        if (graph.contains("error")) return {off,{},{}}; // the refusal follows
        if (graph["pending"].toBool()) return {debug,"graph","Query started"};
        return {info,"graph","Query complete"};
    }
    if (key == "running") return {info,"ray",value.toBool() ? "Started" : "Stopped"};
    if (key == "loading") {
        const auto item = value.toObject();
        if (item.contains("done")) return {info,"ray",item["of"].toString() + " " + item["done"].toString()};
        return {debug,"ray","Loading " + item["of"].toString()};
    }
    if (key == "at") return {info,"session","Selected " + value.toString()};
    if (event.contains("confirm")) return {warn,"session",event["said"].toString()};
    // Keep command arguments, full graph payloads and images out of routine diagnostics.
    if (event.contains("line")) return {debug,from == "program" ? "program" : "session",
                                         "Command " + event["line"].toString().section(' ',0,0)};
    return {trace,"session",key.isEmpty() ? QString() : "Changed " + key};
}
}

struct SessionLog::State {
    std::ostringstream buffer;
    spdlog::logger console{"console",std::make_shared<spdlog::sinks::ostream_sink_st>(buffer)};
    std::unique_ptr<spdlog::logger> file;
    QString consoleSource = "all", fileSource = "all", path, failure;
    level_enum threshold = info;
    bool enabled = false;
    State() {
        console.set_pattern("[%l] %v");
        console.set_level(threshold);
    }
};

SessionLog::SessionLog() : state(std::make_unique<State>()) {}
SessionLog::~SessionLog() = default;

QStringList SessionLog::complete(const QStringList& w, const QString&) {
    if (w.size() == 1) return {"level","console","file","off"};
    if (w.size() == 2 && w[1] == "console") return {"on","off"};
    if (w.size() == 2 && w[1] == "file") return {"off"};
    if (w.size() == 2 && w[1] == "level") return levels;
    if (w.size() == 3 && w[1] == "file" && w[2] != "off") return levels.mid(0,off);
    if ((w.size() == 4 && w[1] == "file") || (w.size() == 3 && w[1] == "console" && w[2] == "on")) return sources;
    return {};
}

QString SessionLog::configure(const QStringList& w, QString& answer) {
    auto& s = *state;
    if (w.size() == 2 && w[1] == "off") {
        s.enabled = false;
        s.file.reset();
    } else if (w.size() == 3 && w[1] == "level") {
        const auto level = severity(w[2]);
        if (level < 0) return "Choose " + levels.join(", ") + ".";
        s.enabled = level != off;
        if (s.enabled) s.console.set_level(s.threshold = level_enum(level));
    } else if (w.size() == 3 && w[1] == "console" && w[2] == "off") {
        s.enabled = false;
    } else if ((w.size() == 3 || w.size() == 4) && w[1] == "console" && w[2] == "on") {
        const auto source = w.value(3,"all");
        if (!sources.contains(source)) return "Choose " + sources.join(", ") + ".";
        s.consoleSource = source;
        s.enabled = true;
    } else if (w.size() == 3 && w[1] == "file" && w[2] == "off") {
        s.file.reset();
    } else if (w.size() >= 3 && w.size() <= 5 && w[1] == "file") {
        static const QRegularExpression name(R"(\A[A-Za-z0-9][A-Za-z0-9_-]{0,63}\z)");
        if (!name.match(w[2]).hasMatch() || w[2] == "off") return "Use a short log name without a path or extension.";
        const auto level = severity(w.value(3,levels[s.threshold]));
        const auto source = w.value(4,"all");
        if (level < 0 || level == off) return "Choose " + levels.mid(0,off).join(", ") + ".";
        if (!sources.contains(source)) return "Choose " + sources.join(", ") + ".";
        const QDir root(qEnvironmentVariable("SPLATIVERSE_OUTPUT","output"));
        const QFileInfo folder(root.absoluteFilePath("logs"));
        const QFileInfo path(QDir(folder.filePath()).filePath(w[2]+".log"));
        if (folder.isSymLink() || path.isSymLink() || (path.exists() && !path.isFile()) || !root.mkpath("logs"))
            return "Cannot open " + path.filePath();
        try {
            auto sink = std::make_shared<spdlog::sinks::basic_file_sink_st>(path.filePath().toStdString(),false);
            auto next = std::make_unique<spdlog::logger>("file",sink);
            next->set_pattern(pattern.toStdString());
            next->set_level(level_enum(level));
            next->flush_on(trace);
            next->set_error_handler([&s](const std::string& reason) { s.failure = QString::fromStdString(reason); });
            s.file = std::move(next);
            s.path = path.filePath();
            s.fileSource = source;
        } catch (const spdlog::spdlog_ex& e) {
            return QString::fromUtf8(e.what());
        }
    } else if (w.size() != 1) return "See help log.";
    answer = "Console " + (s.enabled ? levels[s.threshold] + " " + s.consoleSource : QString("off")) +
             " | File " + (s.file ? levels[s.file->level()] + " " + s.fileSource + " " + s.path : QString("off"));
    return {};
}

QString SessionLog::receive(const QJsonObject& event) {
    auto& s = *state;
    if (!s.enabled && !s.file) return {};
    const auto m = describe(event);
    if (m.text.isEmpty()) return {};
    const auto send = [&](spdlog::logger& logger, const QString& source) {
        if ((source != "all" && source != m.source) || !logger.should_log(m.level)) return;
        // Use the plain message overload. The session text is already formatted.
        const auto utf8 = ("[" + m.source + "] " + m.text.simplified()).toUtf8();
        logger.log(m.level,spdlog::string_view_t(utf8.constData(),size_t(utf8.size())));
    };
    if (s.file) send(*s.file,s.fileSource);
    if (!s.failure.isEmpty()) {
        s.file.reset();
        return "File logging stopped. " + std::exchange(s.failure,{});
    }
    if (!s.enabled) return {};
    send(s.console,s.consoleSource);
    const auto text = QString::fromStdString(s.buffer.str()).trimmed();
    s.buffer.str({});
    return text;
}
