#include "session_programs.h"
#include "session_pose.h"
#include "provider_job.h"
#include <QJsonDocument>
#include <QRegularExpression>
#include "line.h"
#include "ray.h"

SessionPrograms::SessionPrograms(Line& line, Ray& ray, SessionPose& session, const QString& directory) : runner(QDir(directory)) {
    frameLimit.setSingleShot(true);
    frameLimit.setInterval(8000);
    frameLimit.callOnTimeout([this] {
        if (auto finish = std::exchange(awaitingFrame, {})) finish({});
    });
    ray.epochReply = [this](const QJsonObject& reply) {
        if (!awaitingFrame || reply["requestId"].toInteger() != frameRequest) return;
        frameLimit.stop();
        std::exchange(awaitingFrame, {})(reply);
    };
    line.startClockTicks = [this] { ticks.start(); };
    ticks.setInterval(250);
    ticks.setTimerType(Qt::PreciseTimer);
    ticks.callOnTimeout([this,&line] { sampleClock(line); });
    line.suspend = [this,&line](const QString& text,const QString& from,const QString& pane,bool script) {
        const auto command = text.simplified().section(' ',0,0);
        if (stopping) return true;
        if (worker || awaitingFrame || line.upgrading) {
            // Interactive help and exit must remain usable. A piped script
            // keeps strict order, including a final quit after its commands.
            if (!line.upgrading && !script && (text.simplified() == "clock" || command == "help" || command == "man" || command == "quit" ||
                            command == "exit" || command == "log" || (command == "run" && !restored))) return false;
        } else if (!line.startup.isEmpty()) {
            // Navigation and terminal input can arrive before there is a system.
            // Only run commands which cannot race either provider job.
            static const QStringList immediate{"help","quit","set","get","unset","log","navigator","graph"};
            static const QStringList browsing{"at","up","list","tree","where","values","pan","filter"};
            if ((immediate.contains(command) && !text.simplified().section(' ',1,1).startsWith("cache.")) ||
                (line.startup.value("phase") == "scene" && browsing.contains(command))) return false;
        } else if (dispatching || !runner.blocking() || command == "run") return false;
        if (held.size()<256) held.enqueue({text,from,pane,script});
        else line.tell({{"refused","Foreground input queue full."},{"from",from}});
        return true;
    };
    if (!qEnvironmentVariableIsEmpty("SPLATIVERSE_TERRAIN_SESSION")) {
        surveys.callOnTimeout([this,&line,&ray,&session] { pollSurvey(line,ray,session); });
        surveys.start(750);
    }
    line.interrupt = [this] { cancelProvider(); };
    runner.occupied = [this] { return bool(worker) || bool(awaitingFrame); };
    runner.interrupt = [this] { if (waiting == Work::Provider) cancelProvider(); };
    line.submit = [this,&line,&session](const QStringList& words, const QString& from, const QString& pane, const QString& typed) {
        if (!ProviderJob::needed(line,words)) return false;
        auto job = std::make_shared<ProviderJob>(line,words,session.current());
        cancelled = false;
        const bool programmed = dispatching;
        started(Work::Provider);
        worker.reset(QThread::create([job] { job->prepare(); }));
        QObject::connect(worker.get(), &QThread::finished, worker.get(), [this,&line,job,from,pane,typed,programmed] {
            worker->wait();
            worker.release()->deleteLater();
            const auto edit = [](const QString& verb) { return verb == "state" || verb == "undo"; };
            const bool moreEdits = !programmed && edit(line.preparing.value("command").toString()) &&
                !held.isEmpty() && !held.head().script && edit(held.head().text.simplified().section(' ',0,0));
            const auto ok = job->finish(line,from,pane,typed,cancelled,moreEdits);
            if (!ok) line.flushFollow();
            if (!line.playback.running()) ticks.stop();
            line.preparing = {};
            line.tell({{"changed","preparing"},{"to",line.preparing}});
            if (auto next = std::exchange(restored, {}); next && !next(ok)) return;
            if (programmed) {
                waiting = Work::None;
                auto token = std::exchange(pending,{});
                if (runner.awaiting()) {
                    if (!ok) runner.failed("Provider command failed.");
                    else runner.fence(token); // a scene may still need Ray's acknowledgement
                }
            }
            runner.resume();
            drain(line);
            finished();
        }, Qt::QueuedConnection);
        line.preparing = {{"command",words.first()},{"from",from}};
        static const QStringList targeted{"go","at","near","seed"};
        static const QRegularExpression identifier("^[a-zA-Z0-9_.-]{1,64}$");
        if (targeted.contains(words.first()) && identifier.match(words.value(1)).hasMatch())
            line.preparing["target"] = words[1];
        line.tell({{"changed","preparing"},{"to",line.preparing}});
        worker->start();
        return true;
    };
    line.program = [this](const QStringList& words,QString& said){ return runner.run(words,said); };
    runner.dispatch = [this,&line](const QString& command) {
        dispatching = true;
        const bool ok = line.take(command,"program");
        dispatching = false;
        return ok;
    };
    ray.acknowledged = [this,&session](const QString& reply) {
        if (!reply.startsWith("pose-")) return;
        const auto json = reply.indexOf(" {");
        const auto receipt = reply.left(json).mid(5);
        if (!runner.expects(receipt)) return;
        // A capable viewer samples the camera after preceding commands.
        // A script can use that pose before the periodic update arrives.
        if (json >= 0) session.receive(QJsonDocument::fromJson(reply.mid(json+1).toUtf8()).object());
        runner.acknowledged(receipt);
    };
    runner.fence = [this,&ray](const QString& token) {
        if (waiting!=Work::None) { pending = token; return; }
        if (!ray.running()) return runner.acknowledged(token);
        if (const auto why = ray.run("barrier pose-"+token); !why.isEmpty()) runner.failed(why);
    };
    runner.done = [this,&line](QString result,bool failed,bool exitAfter) {
        pending.clear();
        waiting = Work::None;
        line.tell({{failed ? "refused" : "said",result},{"from","program"},{"programDone",true}});
        if (exitAfter) {
            runner.failedExit = failed;
            return line.quit();
        }
        drain(line);
        finished();
    };
}

void SessionPrograms::cancelProvider() {
    if (awaitingFrame) {
        frameLimit.stop();
        return std::exchange(awaitingFrame,{})({{"reason","Preview interrupted."}});
    }
    if (!worker) return;
    cancelled = true;
    worker->requestInterruption();
}

// This read-only probe has no dependency on the current catalogue or the
// foreground provider cache. A slow sampler must not queue navigation.
void SessionPrograms::checkSiteCapabilities(Line& line) {
    if (stopping || siteCheck || line.canSampleShore) return;
    auto supported = std::make_shared<bool>(false);
    siteCheck.reset(QThread::create([sample=line.sample,supported] {
        *supported = ProviderJob::supportsShoreline(sample);
    }));
    QObject::connect(siteCheck.get(), &QThread::finished, siteCheck.get(), [this,&line,supported] {
        siteCheck->wait();
        siteCheck.release()->deleteLater();
        line.canSampleShore = *supported;
        line.tell({{"changed","canSampleShore"},{"to",*supported}});
    }, Qt::QueuedConnection);
    siteCheck->start();
}

void SessionPrograms::shutdown() {
    stopping = true;
    surveys.stop();
    ticks.stop();
    frameLimit.stop();
    awaitingFrame = {};
    if (siteCheck) {
        siteCheck->requestInterruption();
        siteCheck->wait();
        siteCheck.reset();
    }
    if (!worker) return;
    cancelProvider();
    worker->wait();
    worker.reset();
}

void SessionPrograms::drain(Line& line) {
    // A phase change can release browsing commands and leave others queued.
    // Retry each pending command at most once on this pass.
    for (auto left = held.size(); left > 0 && !held.isEmpty() && !runner.blocking() && !worker && !awaitingFrame && !line.upgrading && !stopping; --left) {
        const auto input = held.dequeue();
        line.take(input.text,input.from,input.pane,input.script);
        if (!worker) line.flushFollow();
    }
}

void SessionPrograms::started(Work kind) {
    if (dispatching) waiting = kind;
}

void SessionPrograms::completed(Work kind, const QString& failure) {
    if (waiting!=kind) return;
    waiting = Work::None;
    const auto token = std::exchange(pending,{});
    if (!failure.isEmpty()) runner.failed(failure);
    else if (!token.isEmpty()) runner.acknowledged(token);
}

void SessionPrograms::rendererFailed(const QString& why) {
    if (awaitingFrame) {
        frameLimit.stop();
        std::exchange(awaitingFrame,{})({{"reason",why}});
    }
    if (runner.awaiting() && waiting==Work::None) runner.failed(why);
}
