#include "automation.h"
#include <QRegularExpression>
#include <QUuid>

Automation::Automation(QDir folder) : root(std::move(folder)) {
    timer.setSingleShot(true);
    timer.setTimerType(Qt::PreciseTimer);
    timer.callOnTimeout([this] {
        if (!token.isEmpty()) {
            token.clear();
            return stop("Timed out waiting for command completion.");
        }
        advance();
    });
}

QString Automation::run(const QStringList& words, QString& said) {
    const auto id = words.value(1);
    if (id.isEmpty() || id=="list") {
        QStringList names;
        for (const auto& f : root.entryInfoList({"*.splat"},QDir::Files|QDir::NoSymLinks))
            names << f.completeBaseName();
        said = names.isEmpty() ? "No programs installed." : names.join("  ");
        return {};
    }
    if (id=="status") {
        said = active() ? QString("%1 (%2), line %3").arg(name,background ? "async" : "sync").arg(current) : "No program running.";
        return {};
    }
    if (id=="stop") {
        if (!active()) return "No program running.";
        cancel();
        said = "Stopping " + name;
        return {};
    }
    if (active()) return name + " is already running.";
    static const QRegularExpression valid("^[a-zA-Z0-9_-]{1,64}$");
    if (!valid.match(id).hasMatch() || words.size()>3 || (words.size()==3 && words[2]!="--exit"))
        return "Use run NAME [--exit], run list, run status or run stop.";
    QFile file(root.filePath(id+".splat"));
    const QFileInfo info(file);
    if (!info.isFile() || info.isSymLink() || info.canonicalPath()!=root.canonicalPath() ||
        info.size()>65536 || !file.open(QIODevice::ReadOnly)) return "No readable program named "+id+".";
    const auto lines = QString::fromUtf8(file.read(65537)).split('\n');
    QQueue<Step> parsed;
    bool mode = false;
    background = false;
    static const QRegularExpression delay(R"(^wait ([0-9]+(?:\.[0-9]+)?)(ms|s)$)");
    for (int i=0;i<lines.size();++i) {
        auto text = lines[i].simplified();
        if (text.isEmpty() || text.startsWith('#')) continue;
        const auto here = id+" line "+QString::number(i+1)+". ";
        const auto verb = text.section(' ',0,0);
        if (verb=="mode") {
            if (mode || !parsed.isEmpty() || (text!="mode async" && text!="mode sync"))
                return here+"Put mode async or mode sync first.";
            mode = true;
            background = text=="mode async";
            continue;
        }
        if (verb=="wait") {
            int ms = 0;
            if (text!="wait ready" && text!="wait idle") {
                const auto m = delay.match(text);
                const double value = m.captured(1).toDouble()*(m.captured(2)=="s" ? 1000 : 1);
                if (!m.hasMatch() || !(value>=1 && value<=3600000)) return here+"Use wait ready, wait idle, wait 250ms or wait 2s (up to one hour).";
                ms = qRound(value);
            }
            parsed.enqueue({i+1,text,ms});
            continue;
        }
        const auto command = verb=="defer" ? text.section(' ',1,1) : verb;
        if (command.isEmpty() || QStringList{"run","quit","exit","defer","wait","mode"}.contains(command))
            return here+"Use a direct session command. Exit is a launch option.";
        parsed.enqueue({i+1,text});
    }
    if (parsed.isEmpty()) return id+" has no commands.";
    name = id;
    exitAfter = words.size()==3;
    current = 0;
    steps.swap(parsed);
    stopping = false;
    problem.clear();
    said = "Running "+name+(background ? " asynchronously." : " in the foreground.");
    timer.start(0);
    return {};
}

void Automation::resume() {
    if (paused) { paused = false; timer.start(0); }
}

void Automation::advance() {
    if (!active()) return;
    // An async program can wake while an operator's provider is busy.
    // Keep the step in the program until it can actually be dispatched.
    if (occupied && occupied()) { paused = true; return; }
    paused = false;
    if (steps.isEmpty()) {
        if (!cleanup.isEmpty()) {
            stopping = true;
            steps.swap(cleanup);
        } else {
            const auto result = problem.isEmpty() ? name+" completed." : name+" line "+QString::number(current)+". "+problem;
            name.clear();
            done(result,!problem.isEmpty(),exitAfter);
            return;
        }
    }
    const auto step = steps.dequeue();
    if (problem.isEmpty()) current = step.line;
    if (step.delay>0) return timer.start(step.delay);
    if (step.delay==0) {
        if (step.text=="wait idle" && !idle.isValid()) idle.start();
        return check();
    }
    if (step.text.startsWith("defer ")) {
        cleanup.prepend({step.line,step.text.mid(6)});
        return timer.start(0);
    }
    if (!dispatch(step.text)) return stop("Command refused. "+step.text);
    check();
}

void Automation::check() {
    if (fence) {
        token = QUuid::createUuid().toString(QUuid::Id128);
        timer.start(120000);
        fence(token);
    } else { idle.invalidate(); timer.start(0); }
}

void Automation::acknowledged(const QString& receipt) {
    if (token.isEmpty() || token!=receipt.section(' ',0,0)) return;
    token.clear();
    if (idle.isValid() && receipt.endsWith(" busy")) {
        if (idle.elapsed()>120000) return stop("Timed out waiting for idle.");
        steps.prepend({current,"wait idle",0});
        return timer.start(150);
    }
    idle.invalidate();
    timer.start(0);
}

void Automation::cancel() { if (active() && !stopping) stop("Stopped."); }
void Automation::failed(const QString& reason) { if (active()) stop(reason); }
void Automation::stop(const QString& reason) {
    if (interrupt) interrupt();
    if (problem.isEmpty()) problem = reason;
    idle.invalidate();
    if (!stopping) steps.clear();
    stopping = true;
    token.clear();
    timer.start(0);
}
