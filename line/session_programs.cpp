#include "session_programs.h"
#include "line.h"
#include "ray.h"

SessionPrograms::SessionPrograms(Line& line, Ray& ray, const QString& directory) : runner(QDir(directory)) {
    line.suspend = [this,&line](const QString& text,const QString& from,const QString& pane,bool script) {
        const auto command = text.simplified().section(' ',0,0);
        if (!line.startup.isEmpty()) {
            // Navigation and terminal input can arrive before there is a system.
            // Only run commands which cannot race either provider job.
            static const QStringList immediate{"help","quit","set","log","navigator","graph"};
            static const QStringList browsing{"at","up","list","tree","where","values","pan","filter"};
            if (immediate.contains(command) || (line.startup.value("phase") == "scene" && browsing.contains(command))) return false;
        } else if (dispatching || !runner.blocking() || command == "run") return false;
        if (held.size()<256) held.enqueue({text,from,pane,script});
        else line.tell({{"refused","Foreground input queue full."},{"from",from}});
        return true;
    };
    line.program = [this](const QStringList& words,QString& said){ return runner.run(words,said); };
    runner.dispatch = [this,&line](const QString& command) {
        dispatching = true;
        const bool ok = line.take(command,"program");
        dispatching = false;
        return ok;
    };
    ray.acknowledged = [this](const QString& reply){ runner.acknowledged(reply); };
    runner.fence = [this,&ray](const QString& token) {
        if (waiting!=Work::None) { pending = token; return; }
        if (!ray.running()) return runner.acknowledged(token);
        if (const auto why = ray.run("barrier "+token); !why.isEmpty()) runner.failed(why);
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

void SessionPrograms::drain(Line& line) {
    // A phase change can release browsing commands and leave others queued.
    // Retry each pending command at most once on this pass.
    for (auto left = held.size(); left > 0 && !held.isEmpty() && !runner.blocking(); --left) {
        const auto input = held.dequeue();
        line.take(input.text,input.from,input.pane,input.script);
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
    if (runner.awaiting() && waiting==Work::None) runner.failed(why);
}
