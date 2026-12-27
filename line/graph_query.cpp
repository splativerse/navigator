#include "graph_query.h"
#include "line.h"
#include <QJsonDocument>

GraphQuery::GraphQuery(Line& session, const QString& host, const QString& profile) : line(session) {
    if (host.isEmpty()) return;
    line.graph = {{"profile", profile}, {"pending", false}};
    deadline.setSingleShot(true);
    deadline.callOnTimeout([this] { process.kill(); });
    QObject::connect(&process, &QProcess::errorOccurred, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) report(process.errorString());
    });
    QObject::connect(&process, &QProcess::finished, [this](int code, QProcess::ExitStatus status) {
        if (!deadline.isActive()) return report("Graph query timed out.");
        if (status != QProcess::NormalExit || code) {
            const auto message = QString::fromUtf8(process.readAllStandardError()).trimmed();
            return report(message.isEmpty() ? QString("Graph query failed.") : message);
        }
        report();
    });
    process.setStandardInputFile(QProcess::nullDevice());
    line.query = [this, host, profile](const QStringList& args) -> QString {
        if (active()) return "A graph query is already running.";
        const auto action = args.value(0);
        QStringList command{"graph", "--profile", profile, "--" + action};
        command << args.mid(1);
        line.graph = {{"profile", profile}, {"query", args.join(' ')}, {"pending", true}};
        if (line.tell) line.tell({{"changed", "graph"}, {"to", line.graph}});
        deadline.start(20000);
        process.start(host, command);
        return {};
    };
}

GraphQuery::~GraphQuery() {
    if (!active()) return;
    process.blockSignals(true);
    process.kill();
    process.waitForFinished();
}

void GraphQuery::report(const QString& error) {
    deadline.stop();
    const auto data = QJsonDocument::fromJson(process.readAllStandardOutput());
    line.graph["pending"] = false;
    QJsonObject message{{"from", "graph"}};
    if (!error.isEmpty() || data.isNull()) {
        line.graph["error"] = error.isEmpty() ? QString("Invalid graph response.") : error;
        message["refused"] = line.graph["error"];
    } else {
        line.graph["result"] = QJsonValue::fromVariant(data.toVariant());
        const auto result = data.object();
        if (result["focus"].isObject() && result.contains("childrenCount")) {
            const auto focus = result["focus"].toObject();
            message["said"] = QString("%1  /  %2  /  children %3  /  peers %4").arg(focus["id"].toString(),
                focus["kind"].toString()).arg(result["childrenCount"].toInt()).arg(result["siblingsCount"].toInt());
        } else message["said"] = QString::fromUtf8(data.toJson(QJsonDocument::Compact));
    }
    if (line.tell) {
        line.tell({{"changed", "graph"}, {"to", line.graph}});
        line.tell(message);
    }
    if (done) done();
}
