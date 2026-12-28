#include "passage.h"
#include "line.h"
#include "session_storage.h"
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTemporaryDir>
#include <cmath>

namespace {
QByteArray json(const QJsonObject& o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

bool writeFile(const QString& name, const QByteArray& data) {
    QSaveFile out(name);
    return out.open(QIODevice::WriteOnly) &&
           out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) &&
           out.write(data) == data.size() && out.commit();
}

// Reconstruct numeric arguments, never a command from the saved file.
QJsonArray pose(const QJsonObject& view, double seconds = 0) {
    QJsonArray args{"pose"};
    for (auto key : {"position","forward","up"}) {
        const auto v = view[key].toArray();
        if (v.size()!=3) return {};
        for (const auto& x : v) {
            if (!x.isDouble() || std::abs(x.toDouble()) > (args.size()<=3 ? 1e15 : 2.)) return {};
            args.append(x);
        }
    }
    const auto norm = [&](int k) {
        return std::hypot(args[k].toDouble(),args[k+1].toDouble(),args[k+2].toDouble());
    };
    double dot = 0;
    for (int i=4;i<=6;++i) dot += args[i].toDouble()*args[i+3].toDouble();
    const double lens = view["focalLengthMm"].toDouble();
    if (norm(1)<1 || std::abs(norm(4)-1)>.001 || std::abs(norm(7)-1)>.001 ||
        std::abs(dot)>.001 || lens<5 || lens>500) return {};
    args << lens;
    if (seconds) args << seconds;
    return args;
}
}

Passage::Passage(Line& owner, Ray& viewer, QString directory, QString root, QString profile, Build provider)
    : line(owner), ray(viewer), settings(root) {
    line.words.push_back({"cross","cross start [SECONDS] | stop | resume | continue [SECONDS] | status",
        "Travel from home to a browsed star. Esc or cross stop saves the current crossing. Resume there after restart, then continue.",
        [](const QStringList&){ return Line::Ask{}; },
        [this](const QStringList& w,QString& said){ return command(w,said); },
        [](const QStringList& w,const QString&){ return w.size()==1 ?
            QStringList{"start","stop","resume","continue","status"} : QStringList{}; }});
    // All inputs captured here are safe to use with the detached Line.
    line.crossing = [directory, root, profile, provider](Line& staged, bool resume, Prepared& out) {
        return prepare(staged, resume, directory, root, profile, provider, out);
    };
    line.openCrossing = [this](const QStringList& words, QString& said, const Prepared& prepared, Line& staged) {
        return command(words, said, &prepared, &staged);
    };
    ray.coasted = [this](const QJsonObject& camera) { coast(camera); };
}

void Passage::publish(const QString& state, const QString& message) {
    line.passage = route;
    line.passage["state"] = state;
    line.tell({{"changed","passage"},{"to",line.passage}});
    if (!message.isEmpty()) line.tell({{"said",message},{"from","passage"}});
}

void Passage::coast(const QJsonObject& camera) {
    if (file.isEmpty() || !ray.shows(file) || camera["scene"] != file ||
        line.passage["state"] != "flying" || !line.clock.matches(camera) || pose(camera).isEmpty()) return;
    auto saved = camera;
    saved.remove("scene");
    // Use the home bound at departure even if browsing has moved elsewhere.
    // Keep the last held pose for diagnostics. A completion marker also
    // shadows a legacy crossing that would otherwise reappear on resume.
    const auto directory = session_storage::directory(settings, route["profile"].toString(), route["reality"].toString());
    const bool arrived = saved["arrived"].toBool();
    auto checkpoint = route;
    if (arrived) checkpoint["completed"] = true;
    else checkpoint["camera"] = saved;
    const bool written = !settings.isEmpty() && QDir().mkpath(directory) &&
                         writeFile(directory + "/crossing.json",json(checkpoint));
    route["camera"] = saved;
    if (arrived) {
        QString message = "At " + route["host"].toString() + ". Choose a body and a view with go.";
        if (!written) message += " Could not mark the crossing complete. An older stop may still be available.";
        publish("arrived",message);
        return;
    }
    // The observer's clock does not advance by the light travel time.
    // Persist only a confirmed stop, never a requested or still-loading pose.
    if (!written) {
        publish("held","Stopped in space. Cannot save the crossing.");
        return;
    }
    publish("held","Stopped in space. Saved the crossing. Use cross continue or restart with --resume.");
}

QString Passage::command(const QStringList& w, QString& said, const Prepared* prepared, Line* staged) {
    const auto action = w.value(1);
    const auto stage = line.passage["state"].toString();
    const bool here = !file.isEmpty() && ray.shows(file);
    if (action=="status" && w.size()==2) {
        said = here ? QString::fromUtf8(json(line.passage)) : "No crossing in view.";
        return {};
    }
    if (!Ray::knows("pose")) return "This Ray cannot fly a Cartesian route.";
    if (!ray.loading().isEmpty()) return "Wait for the scene to load.";
    if (action=="stop" && w.size()==2) {
        if (!here || stage!="flying") return "No crossing to stop.";
        return ray.run("stop-flight");
    }
    const bool resume = action=="resume";
    if (w.size()>(resume ? 2 : 3) || (!resume && action!="start" && action!="continue"))
        return "Use cross start [SECONDS], stop, resume, continue [SECONDS] or status.";
    const auto seconds = w.value(2,"12").toDouble();
    if (!std::isfinite(seconds) || seconds<1 || seconds>3600) return "Use 1 to 3600 seconds.";
    if (here && stage=="flying") return "Stop the crossing first.";
    if (action=="continue") {
        if (!here || stage!="held") return "Resume a stopped crossing first.";
        ray.tell(pose(route["end"].toObject(),seconds));
        publish("flying",{});
        said = "Continuing to " + route["host"].toString() + ".";
        return {};
    }
    if (!line.signsOf) return "No neighborhood for this system.";
    if (!resume && line.state.nearby.isEmpty()) return "Browse a neighboring star first, for example near s16-1.";
    if (!resume && (!line.departure || line.departure->origin.home || !ray.shows(line.departure->scene.file)))
        return "Begin in a home-system view in Ray, then browse a neighboring star.";
    if (!prepared || !staged) return "No prepared passage.";
    if (resume && (staged->state.nearby != line.state.nearby || staged->clock != line.clock))
        line.applySystem(*staged, false, false);
    route = prepared->route;
    file = prepared->file;
    line.departure.reset();
    line.shown.clear();
    line.world = {};
    line.observe({});
    ray.show(file,{},false);
    ray.tell(pose(route["camera"].toObject()));
    if (!resume) ray.tell(pose(route["end"].toObject(),seconds));
    publish(resume ? "held" : "flying",{});
    said = (resume ? "Restoring passage to " : "Crossing to ") + route["host"].toString() + " (" +
           QString::number(route["distancePc"].toDouble(),'g',5) + " pc).";
    return {};
}

QString Passage::prepare(Line& line, bool resume, const QString& scratch, const QString& settings, const QString& profile,
                         const Build& build, Prepared& out) {
    if (!line.signsOf || scratch.isEmpty()) return "No neighborhood for this system.";
    const auto& home = line.state.home ? *line.state.home : line.state;
    if (!home.stated.isEmpty()) return "Crossings require the unedited home catalogue.";
    const auto seed = *line.signsOf;
    const auto reality = session_storage::sourceId(home.file,home.seed,line.systemParts);
    const auto originalClock = line.clock;
    QJsonObject previous;
    QString host = line.state.nearby;
    if (resume) {
        if (settings.isEmpty()) return "No settings directory for crossing recovery.";
        const auto path = session_storage::directory(settings,profile,reality) + "/crossing.json";
        // A legacy save knows no graph profile. Only the original default
        // can use it, and only while the keyed slot has never been written.
        const QFileInfo slot(path);
        const bool legacy = profile == "local" && line.systemParts.isEmpty() && !slot.exists() && !slot.isSymLink();
        QFile in(legacy ? QDir(settings).filePath("crossing.json") : path);
        if (!QFileInfo(in).isFile() || !in.open(QIODevice::ReadOnly))
            return "No crossing saved for this home and profile.";
        const auto bytes = in.read(65537);
        if (bytes.size() > 65536) return "Invalid crossing file.";
        previous = QJsonDocument::fromJson(bytes).object();
        const auto expected = legacy ? session_storage::digest(home.file.isEmpty() ? home.seed.toUtf8() : home.file) : reality;
        host = previous["host"].toString();
        if ((legacy ? previous.contains("profile") : previous["profile"] != profile) ||
            previous["reality"] != expected || previous["catalogue"] != QString::number(seed) ||
            previous["revision"] != 1)
            return "Invalid crossing or different home reality.";
        if (previous.contains("completed")) return "This crossing is complete. Start a new crossing.";
        const auto epoch = previous.value("epochSeconds");
        line.clock = {};
        if (!epoch.isUndefined()) {
            if (legacy || !epoch.isDouble() || !SessionClock::valid(epoch.toDouble())) return "Invalid crossing epoch.";
            line.clock.epoch = epoch.toDouble();
        }
        if (previous["clockSeconds"] != line.clock.epoch.value_or(0)) return "Invalid crossing clock.";
        const auto camera = previous["camera"].toObject();
        if (!line.clock.matches(camera) || pose(camera).isEmpty()) return "Invalid crossing camera.";
    }
    const auto system = line.catalogue.hosts.value(host).system;
    if (!system["seed"].isDouble())
        return "Browse a neighboring star first, for example near s16-1.";
    auto plan = build(seed,host,line.clock);
    if (line.clock.epoch && (!line.clock.matches(plan) || !plan["epochBound"].toBool()))
        return "This crossing requires epoch support in the provider and Ray.";
    if (plan["revision"]!=1 || plan["host"]!=host || plan["catalogue"]!=QString::number(seed) ||
        plan["systemSeed"]!=QString::number(system["seed"].toInteger()) ||
        pose(plan["start"].toObject()).isEmpty() || pose(plan["end"].toObject()).isEmpty())
        return "No compatible passage from the provider.";
    const auto key = session_storage::digest(json(plan));
    if (resume && previous["provider"] != key) return "The saved crossing uses a different sky.";
    const auto scene = plan.take("scene").toString().toUtf8();
    const auto sky = plan.take("lights").toString().toUtf8();
    QTemporaryDir folder(QDir(scratch).filePath("passage-XXXXXX"));
    if (scene.isEmpty() || sky.isEmpty() || !folder.isValid() ||
        !writeFile(folder.filePath("passage.scene"),scene) ||
        !writeFile(folder.filePath("passage.lights"),sky)) return "Cannot prepare the passage.";
    if (resume && (host != line.state.nearby || line.clock != originalClock)) {
        QString description;
        if (const auto error = line.visitNeighbor({"near",host},description); !error.isEmpty()) return error;
    }
    auto& route = out.route;
    route = plan;
    route["profile"] = profile;
    if (!line.systemParts.isEmpty()) route["systemParts"] = QJsonArray::fromStringList(line.systemParts);
    route["reality"] = reality;
    route["provider"] = key;
    route["clockSeconds"] = line.clock.epoch.value_or(0);
    route["camera"] = resume ? previous.value("camera") : plan.value("start");
    out.file = folder.filePath("passage.scene");
    folder.setAutoRemove(false); // owned by the session scratch directory
    return {};
}
