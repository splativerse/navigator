#include "session_tools.h"
#include "entries.h"
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QThread>
#ifdef Q_OS_UNIX
#include <csignal>
#include <unistd.h>
#endif

namespace {
// Keep requests off argv. Only the runner's structured response enters
// session history, never Python tracebacks or raw process output.
QString exchangeJson(const QString& runner, const QByteArray& request, QJsonObject& response) {
    constexpr int limit = 65536;
    const bool listing = request.isEmpty();
    const int deadline = listing ? 3000 : 60000;
    QElapsedTimer elapsed;
    elapsed.start();
    QProcess process;
    process.setStandardErrorFile(QProcess::nullDevice());
#ifdef Q_OS_UNIX
    // Keep the runner and its samplers in a separate process group.
    process.setChildProcessModifier([] { if (::setpgid(0, 0) < 0) ::_exit(1); });
#endif
    process.start("python3", {"-I", runner, listing ? "--list" : "--run"});
    if (!process.waitForStarted(2000)) return "Cannot start the tool runner.";
#ifdef Q_OS_UNIX
    const auto group = pid_t(process.processId());
#endif
    if (!listing) process.write(request);
    process.closeWriteChannel();
    QByteArray output;
    while (process.state() != QProcess::NotRunning) {
        process.waitForReadyRead(50);
        output += process.read(limit + 1 - output.size());
        const bool cancelled = QThread::currentThread()->isInterruptionRequested();
        if (cancelled || elapsed.elapsed() >= deadline || output.size() > limit) {
#ifdef Q_OS_UNIX
            if (group > 1) ::kill(-group, SIGKILL);
#endif
            process.kill();
            process.waitForFinished(1000);
            if (cancelled) return "Command cancelled.";
            return output.size() > limit ? "Tool response exceeds 64 KiB." : "Tool timed out.";
        }
    }
    output += process.read(limit + 1 - output.size());
    if (output.size() > limit) return "Tool response exceeds 64 KiB.";
    response = QJsonDocument::fromJson(output).object();
    if (process.exitStatus() != QProcess::NormalExit) return "Tool runner stopped unexpectedly.";
    if (process.exitCode() || response.contains("error")) {
        const auto why = response["error"].toString().simplified().left(512);
        return why.isEmpty() ? "Tool failed." : why;
    }
    return response.isEmpty() ? "Invalid tool response." : QString();
}
}

void SessionTools::discover(const QString& file) {
    if (file.isEmpty()) return;
    QJsonObject result;
    failure = exchangeJson(file, {}, result);
    if (!failure.isEmpty()) return;
    failure = "Invalid tool registry.";
    if (!result["tools"].isArray()) return;
    static const QRegularExpression valid(R"(^[a-z][a-z0-9_-]{0,63}\z)");
    QMap<QString, QJsonObject> found;
    for (const auto& item : result["tools"].toArray()) {
        const auto spec = item.toObject();
        const auto name = spec["name"].toString();
        const auto usage = spec["usage"].toString().simplified();
        const auto summary = spec["summary"].toString().simplified();
        if (!valid.match(name).hasMatch() || found.contains(name) || usage.section(' ',0,0) != name ||
            summary.isEmpty() || usage.size() > 256 || summary.size() > 512) return;
        found.insert(name, {{"name",name},{"usage",usage},{"summary",summary}});
    }
    registered = std::move(found);
    runner = file;
    failure.clear();
}

QString SessionTools::describe(const QString& name) const {
    const auto item = registered.value(name);
    if (item.isEmpty()) return {};
    return "tool " + item["usage"].toString() + "  " + item["summary"].toString();
}

QString SessionTools::list(QString& said, Answer& answer) const {
    if (!failure.isEmpty()) return failure;
    if (registered.isEmpty()) return said = "No tools registered.", QString();
    QJsonArray tools;
    QStringList rows;
    for (const auto& item : registered) {
        rows << describe(item["name"].toString());
        tools.append(item);
    }
    said = rows.join('\n');
    answer.summary = "Registered tools";
    answer.open = true;
    answer.details = {{"tools",tools},{"text",said}};
    return {};
}

QString SessionTools::run(const QStringList& words, const QJsonObject& session, QString& said, Answer& answer) const {
    if (!failure.isEmpty()) return failure;
    const auto name = words.value(1);
    if (!registered.contains(name)) return "Unregistered tool. Use tool to list the available names.";
    const auto args = words.mid(2);
    if (args.size() > 32 || args.join(QString()).toUtf8().size() > 4096) return "Use at most 32 tool arguments and 4096 bytes.";
    const QJsonObject request{{"name",name}, {"args",QJsonArray::fromStringList(args)}, {"session",session}};
    const auto input = QJsonDocument(request).toJson(QJsonDocument::Compact) + "\n";
    if (input.size() > 128 * 1024) return "Tool request exceeds 128 KiB.";
    QJsonObject result;
    if (const auto why = exchangeJson(runner, input, result); !why.isEmpty()) return why;
    const auto summary = result["summary"].toString().simplified();
    const auto details = result["details"].toObject();
    if (summary.isEmpty() || !result["details"].isObject()) return "Invalid tool result.";
    said = answer.summary = summary;
    answer.details = details;
    // A diagnostic is data. It cannot install clickable commands in a reply.
    for (auto key : {"commands","clicks","rows","columns","tools"}) answer.details.remove(key);
    QStringList lines;
    if (details["text"].isString()) lines << details["text"].toString();
    for (const auto report : details["reports"].toArray())
        if (report.isString()) lines << "Report  " + report.toString();
    if (details["data"].isString()) lines << "Data    " + details["data"].toString();
    if (!answer.details.isEmpty() && lines.isEmpty())
        lines << QString::fromUtf8(QJsonDocument(answer.details).toJson(QJsonDocument::Compact));
    if (!lines.isEmpty()) answer.details["text"] = lines.join('\n');
    if (!details["reports"].toArray().isEmpty()) said += "\n" + answer.details["text"].toString();
    return {};
}
