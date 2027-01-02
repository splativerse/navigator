#include "session_sockets.h"
#include "session_pose.h"
#include "line.h"
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QTimer>
#include <algorithm>

namespace {
constexpr qint64 backlog = 8 * 1024 * 1024;
QByteArray json(const QJsonObject& event) { return QJsonDocument(event).toJson(QJsonDocument::Compact) + "\n"; }
} // namespace

SessionSockets::SessionSockets(Line& host, SessionPose& live) : line(host), session(live) {
    connect(&control, &QLocalServer::newConnection, this, [this] {
        while (auto* one = control.nextPendingConnection())
            subscribe(one, false);
    });
    connect(&watch, &QLocalServer::newConnection, this, [this] {
        while (auto* one = watch.nextPendingConnection())
            subscribe(one, true);
    });
}

QString SessionSockets::listen(const QString& commands, const QString& observations) {
    control.setSocketOptions(QLocalServer::UserAccessOption);
    watch.setSocketOptions(QLocalServer::UserAccessOption);
    // Qt can rename a temporary socket over an existing endpoint when setting permissions.
    const auto occupied = [](const QString& name) {
        const QFileInfo file(QDir::temp(), name);
        return file.exists() || file.isSymLink();
    };
    if (occupied(commands)) return "Command socket path already exists: " + commands;
    if (!control.listen(commands)) return "Cannot open command socket " + commands + ": " + control.errorString();
    if (!observations.isEmpty() && occupied(observations)) return "Observation socket path already exists: " + observations;
    if (!observations.isEmpty() && !watch.listen(observations)) return "Cannot open observation socket " + observations + ": " + watch.errorString();
    return {};
}

bool SessionSockets::hasNavigator() const {
    return std::any_of(clients.begin(), clients.end(), [](const auto* one) { return one->property("name") == "navigator"; });
}

void SessionSockets::publish(const QByteArray& event) {
    // Slow readers can reconnect for a fresh snapshot.
    const auto recipients = clients;
    for (auto* one : recipients) {
        if (one->bytesToWrite() + event.size() > backlog) QTimer::singleShot(0, one, &QLocalSocket::abort);
        else one->write(event);
    }
}

void SessionSockets::subscribe(QLocalSocket* one, bool observer) {
    clients.push_back(one);
    if (!observer) one->setProperty("name", QString("visitor %1").arg(++visitors));
    one->setReadBufferSize(observer ? 16 : 65536);
    connect(one, &QLocalSocket::disconnected, this, [this, one] {
        std::erase(clients, one);
        if (poseSource == one) {
            poseSource = nullptr;
            session.clear();
        }
        one->deleteLater();
    });
    connect(one, &QLocalSocket::readyRead, this, [this, one, observer] {
        if (observer) readObserver(one);
        else readCommands(one);
    });
    one->write(json(line.everything(session.current())));
}

void SessionSockets::readObserver(QLocalSocket* one) {
    while (one->canReadLine()) {
        if (one->readLine() != "frame\n" || one->bytesToWrite() > backlog) return one->abort();
        if (const auto error = capture(one); !error.isEmpty()) one->write(json({{"frameError", error}}));
    }
    if (one->bytesAvailable() >= 6) one->abort();
}

void SessionSockets::readCommands(QLocalSocket* one) {
    while (one->canReadLine()) {
        const auto raw = QString::fromUtf8(one->readLine());
        const auto text = raw.trimmed();
        if (raw.startsWith('\t')) { // Tab after this text. Only who asked hears the answer
            auto to = raw.mid(1);
            while (to.endsWith('\n') || to.endsWith('\r'))
                to.chop(1);
            const auto [completed, offers] = line.complete(to.toStdString());
            QJsonArray names;
            for (const auto& name : offers)
                names << QString::fromStdString(name);
            one->write(json({{"completed", QString::fromStdString(completed)}, {"of", to}, {"offers", names}}));
            continue;
        }
        // The first line may say who is there.
        if (!one->property("spoken").toBool() && text.startsWith("hello ")) one->setProperty("name", text.mid(6).left(40));
        else if (text == "\x1b") line.cancel(one->property("name").toString());
        else if (text.startsWith("@observer ") && one->property("name") == "ray-viewer") {
            const auto pose = QJsonDocument::fromJson(text.mid(10).toUtf8()).object();
            // Older renderers send only Follow marker coordinates.
            if (!pose.contains("sample")) line.observe(pose);
            else if (session.receive(pose)) {
                poseSource = one;
                line.observe(pose);
            }
        }
        else if (text == "@site-capabilities") {
            if (checkSiteCapabilities) checkSiteCapabilities();
        }
        else if (text == "@selection" || text.startsWith("@selection ")) line.pickBody(text.section(' ',1,1),false,text.section(' ',2));
        else if (text.startsWith("@key ")) {
            const auto action = line.controls.bindings.value(text.mid(5)).toString();
            if (!action.isEmpty() && !action.startsWith(':')) line.take(action,one->property("name").toString());
        }
        else if (text.startsWith('@')) line.take(text.section(' ', 1), one->property("name").toString(), text.section(' ', 0, 0).mid(1));
        else line.enter(text, one->property("name").toString());
        one->setProperty("spoken", true);
    }
    if (one->bytesAvailable() >= 65536) one->abort();
}
