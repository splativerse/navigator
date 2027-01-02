#include "ray.h"
#include "terrain_offer.h"
#include "focus_frame.h"
#include "hud_modes.h"
#include "settings.h"
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTimer>
#include <algorithm>
#include <csignal>
#ifdef Q_OS_LINUX
#include <sys/prctl.h>
#endif

std::unique_ptr<QProcess> child(std::function<void(const QString&)> heard, std::function<void(const QString&)> ended) {
    auto process = std::make_unique<QProcess>();
    auto* p = process.get();
    p->setProcessChannelMode(heard ? QProcess::MergedChannels : QProcess::ForwardedChannels);
#ifdef Q_OS_LINUX
    p->setChildProcessModifier([] { prctl(PR_SET_PDEATHSIG, SIGTERM); });
#endif
    if (heard) QObject::connect(p, &QProcess::readyReadStandardOutput, [p, heard] {
        while (p->canReadLine()) heard(QString::fromUtf8(p->readLine()).trimmed());
    });
    QObject::connect(p, &QProcess::errorOccurred, [p, ended](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) ended("could not start: " + p->errorString());
    });
    QObject::connect(p, &QProcess::finished, [p, heard, ended](int code, QProcess::ExitStatus status) {
        if (const auto rest = heard ? QString::fromUtf8(p->readAll()).trimmed() : QString(); !rest.isEmpty()) heard(rest);
        ended(status == QProcess::CrashExit ? "has crashed." : code ? QString("has ended with code %1.").arg(code) : "has ended.");
    });
    return process;
}

void end(QProcess& p) {
    if (p.state() == QProcess::NotRunning) return;
    p.disconnect();
    p.terminate();
    if (!p.waitForFinished(10000)) p.kill(), p.waitForFinished();
}

QString Ray::program, Ray::scenes;

// Ray lists its commands without a window. It is asked once.
struct Told { RayWords words; QString silent; };
static const Told& told() {
    static Told all;
    static bool asked = false;
    if (asked) return all;
    QProcess ray;
    auto quiet = QProcessEnvironment::systemEnvironment();
    quiet.insert("QT_QPA_PLATFORM", "offscreen");
    ray.setProcessEnvironment(quiet);
    ray.start(Ray::program, {"--commands"});
    ray.closeWriteChannel();
    if ((asked = ray.waitForStarted())) { // or it may be there the next time
        if (!ray.waitForFinished(5000)) ray.kill(), ray.waitForFinished();
        all.words = RayWords(QString::fromUtf8(ray.readAllStandardOutput()));
        all.silent = all.words.empty() ? " " + Ray::program + " --commands lists none. An older Ray cannot do that." : QString();
    } else all.silent = " Ray cannot be asked for its words, " + Ray::program + ": " + ray.errorString() + ". --ray names the program.";
    return all;
}

Ray::~Ray() { leave(); }
void Ray::leave() {
    if (process) end(*process);
}

// Ray reads commands only once its scene shows. When it rejects the unknown
// word, the scene is there.
static const QString question = "is-the-scene-there", no = "Rejected scene command: ";
void Ray::probe(bool settings) {
    ready = false, unanswered.append(Receipt{scene, requested});
    // A transferred scene gets another probe after restoration. Leave a
    // program's own optics intact unless the session has saved a choice.
    if (transfer != Transfer::Opening) {
        if (!preferences.value("optics").isEmpty() || !preferences.value("wet-lens").isEmpty()) applySetting("optics");
        if (!preferences.value("windscreen").isEmpty()) applySetting("windscreen");
    }
    process->write(QJsonDocument(QJsonArray{question}).toJson(QJsonDocument::Compact) + "\n");
    if (settings) applySetting("exposure");
}

void Ray::applySetting(const QString& name, bool asked) {
    if (!running()) return;
    if ((name == "optics" || name == "wet-lens") && knows("optics"))
        tell({"optics", Settings::holds("optics", preferences.value("optics")), preferences.value("wet-lens") == "on"});
    if (name == "windscreen" && knows(name)) tell({name, preferences.value(name) == "on"});
    if (name == "pointer-ease" && knows(name)) {
        const auto ms = preferences.value(name);
        tell(ms.isEmpty() ? QJsonArray{name} : QJsonArray{name, ms.toInt()});
    }
    if (name != "exposure") return;
    said_ = Nothing, aloud = asked;
    const auto wanted = preferences.value(name);
    if (wanted.isEmpty()) return;
    QJsonArray command{"exposure", wanted.section(' ', 0, 0)};
    command << (wanted.contains(' ') ? wanted.section(' ', 1).toDouble() : 0.);
    said_ = Modes, tell(command);
}

// Ray's own answer decides what it can do. In a room there is no exposure at all.
bool Ray::exposed(const QString& text) {
    if (said_ == Nothing) return false;
    if (text.startsWith("The exposure is ")) return said_ = Nothing, true;
    if (!text.startsWith(no) || text.contains(question)) return false;
    const auto wanted = preferences.value("exposure");
    if (text.contains(" works only ")) {
        said_ = Nothing;
        if (aloud) said("Ray keeps it for a scene with a sky: " + text.mid(no.size()));
    } else if (said_ == Modes && !wanted.isEmpty()) {
        said_ = Older, tell(QJsonArray{"exposure", wanted.contains(' ') ? wanted.section(' ', 1).toDouble() : 0., !wanted.startsWith("fixed")});
        if (wanted.startsWith("camera")) said("This Ray has no camera of its own, and adapts like the eye.");
    } else return said_ = Nothing, false;
    return true;
}
QString Ray::lacks(const QString& setting, const QString& value) {
    if ((setting == "optics" || setting == "wet-lens") && !knows("optics"))
        return "This Ray has no optics command.";
    if ((setting == "pointer-ease" || setting == "windscreen") && !knows(setting))
        return "This Ray has no " + setting + " command.";
    return setting == "mapping" && !value.isEmpty() && value != "eye" ?
        "Use whereami to check the active profile and any fallback in Ray." : QString();
}

// Ray prints a lot while it starts. An answer is what follows a command.
void Ray::highlight(const QString& id) {
    if (ready && !transferring() && running() && knows("highlight")) tell(id.isEmpty() ? QJsonArray{"highlight"} : QJsonArray{"highlight",id});
}

void Ray::hear(const QString& text) {
    if (text.startsWith("Ray epoch ") && epochReply)
        return epochReply(QJsonDocument::fromJson(text.mid(10).toUtf8()).object());
    if (checkpoint && text.startsWith("Ray final view "))
        return void(checkpoint(QJsonDocument::fromJson(text.sliced(15).toUtf8()).object(),true));
    const bool sampling = transfer == Transfer::Sampling || transfer == Transfer::Checking;
    if ((checkpoint || sampling) && text.startsWith('{') && text.contains("\"rendered\"")) {
        const auto view = QJsonDocument::fromJson(text.toUtf8()).object();
        if (view["sample"] == "rendered") {
            if (sampling) return sampledView(view);
            if (checkpoint && checkpoint(view,false)) return;
        }
    }
    if (sampling && text.startsWith(no))
        return sampledView({});
    if (text == "Ray restored view") {
        if (transfer == Transfer::Restoring) return void(transfer = Transfer::Confirmed);
        if (restored) restored();
    }
    if (text.startsWith("Ray coast ") && coasted)
        return coasted(QJsonDocument::fromJson(text.mid(10).toUtf8()).object());
    if (sampled && text.startsWith('{') && text.contains("\"terrain\"")) {
        const auto sample = QJsonDocument::fromJson(text.toUtf8()).object();
        if (sample.contains("terrain") && sample.contains("camera") && sampled(sample)) return;
    }
    if (text.startsWith("Ray barrier ") && acknowledged) return acknowledged(text.mid(12));
    if (text.startsWith("Ray pick ")) {
        const auto event = QJsonDocument::fromJson(text.mid(9).toUtf8()).array();
        if (ready && picked && event.size() == 1 && event.at(0).isString()) picked(event.at(0).toString());
        return;
    }
    if (text.startsWith(no) && text.contains(question)) {
        if (unanswered.isEmpty()) return;
        const auto receipt = unanswered.takeFirst();
        // A later request may fail. Remember the last successful scene
        // even when the prompt has already sent another request.
        if (!stays) was = receipt.file, active = receipt.clock;
        if (!unanswered.isEmpty()) return void(stays = false);
        if (!stays && transfer == Transfer::Opening) {
            transfer = Transfer::Restoring;
            restore(std::exchange(camera, {}));
            return probe(false); // ordered behind the first restored frame
        }
        if (!stays && transfer == Transfer::Confirmed && focusCheck)
            return requestView(Transfer::Checking);
        const bool failed = transfer == Transfer::Restoring;
        transfer = Transfer::Idle;
        camera.clear();
        ready = true;
        if (failed) refused("Ray did not confirm the replacement camera. Kept the previous save.");
        if (!stays && !failed) said("Ray shows " + QFileInfo(scene).completeBaseName() + ".");
        if (!next.file.isEmpty()) {
            if (stays) scene = was; // sample the actual scene before the next transfer
            show(next.file, next.to, next.stay && !failed, next.clock, next.datum);
        } else finish(stays ? "refused" : failed ? "restore failed" : "shows");
        return;
    }
    // Ray reports clipboard status with the address. Return the address
    // alone so it can go straight into goto, including on Wayland.
    static const QRegularExpression address(R"(^(?:Copied|The address is) (\S+@\S+)$)");
    const auto found = address.match(text);
    // Rejections precede their own probe. They also precede the reply
    // about exposure, which has a compatibility fallback of its own.
    if (!unanswered.isEmpty() && text.startsWith(no) && text.contains(unanswered.first().file)) {
        stays = true;
        return refused(text.mid(no.size()));
    }
    if (text.startsWith("Shaders:") || text.startsWith("Shader for bodies")) return printed(text);
    if (felt(text)) return;
    if (exposed(text)) return printed(text);
    if (text.startsWith(no)) {
        if (text.contains("address") || text.contains("planet")) landing.reset(); // the spot itself was refused
        return refused(text.mid(no.size()));
    }
    if (text.contains("error", Qt::CaseInsensitive)) trouble = text;
    else if (!ready && !text.isEmpty()) last = text;
    printed(text);
    if (asked.isValid() && asked.elapsed() < 1000 && !text.isEmpty()) said(found.hasMatch() ? found.captured(1) : text);
}

void Ray::tell(const QJsonArray& command) { process->write(QJsonDocument(command).toJson(QJsonDocument::Compact) + "\n"); }
void Ray::write(const QStringList& words) { tell(QJsonArray::fromStringList(words)); }

bool Ray::requestFrame(const QString& file) {
    if (!running() || !ready || since.isValid()) return false;
    write({"save-image", file});
    return true;
}

bool Ray::validCamera(const QJsonObject& camera) {
    if (camera["sample"]!="rendered" || camera["lastRecordedFrame"].toInteger()<=0 ||
        camera["navigation"]=="journey" || !camera["timeSeconds"].isDouble() || !camera["paused"].isBool() ||
        (camera["frame"]!="world" && camera["frame"]!="scene")) return false;
    for (auto key : {"position","target","forward","up"}) {
        const auto vector = camera[key].toArray();
        if (vector.size()!=3) return false;
        for (auto x : vector) if (!x.isDouble()) return false;
    }
    return true;
}

void Ray::show(const QString& file, const Goal& to, bool stay, SessionClock clock, SurfaceDatum datum) {
    next = {file, to, stay && !landing && (next.file.isEmpty() || next.stay), clock, std::move(datum)};
    if (!running()) return open();
    if (!ready || transferring()) return;
    if (!next.stay) return open();
    if (!knows("view-sample") || !knows("restore-view")) {
        said("This Ray cannot transfer a camera. Returning to the named place.");
        return open();
    }
    requestView(Transfer::Sampling);
}

// Attachment alone checks the displayed sphere. Stepping also checks the
// restored sphere in the replacement scene before publishing its clock.
QString Ray::checkFocus(const FocusFrame& current, const QString& file, SessionClock clock, FocusFrame destination, bool requireLight, FocusFrame::Mode mode) {
    if (!running() || !ready || transferring() || since.isValid() || landing || !next.file.isEmpty() || sceneSerial <= 0)
        return "Wait for Ray's first camera sample before following the focus.";
    if (!knows("view-sample") || !knows("restore-view"))
        return "Following a focus requires a renderer with view-sample and restore-view.";
    focusCheck = FocusCheck{current,std::move(destination),sceneSerial,requireLight,mode};
    if (!file.isEmpty()) next = {file,{},true,clock,{}};
    requestView(Transfer::Sampling);
    return {};
}

bool Ray::upgrade(const QString& file, SurfaceDatum current, SurfaceDatum destination, const QJsonObject& pose) {
    if (!running() || !ready || transferring() || landing || since.isValid() || !next.file.isEmpty() ||
        !knows("scene-view") || !knows("view-sample") || pendingSun ||
        sceneSerial != pose["sceneSerial"].toInteger() || current.referenceRadiusM != destination.referenceRadiusM ||
        current.explicitRadius != destination.explicitRadius || destination.terrain.isEmpty() ||
        destination.terrain == current.terrain) return false;
    upgradeCheck = Upgrade{current,pose};
    next = {file,{},true,active,destination};
    requestView(Transfer::Sampling);
    return true;
}

void Ray::requestView(Transfer step) {
    transfer = step;
    if (!since.isValid()) {
        since.start();
        loads(loading());
    }
    write({"view-sample"});
    QTimer::singleShot(2500, process.get(), [this, id = ++captureId, step] {
        if (id == captureId && transfer == step) sampledView({});
    });
}

void Ray::sampledView(QJsonObject view) {
    const auto step = std::exchange(transfer, Transfer::Idle);
    const auto upgrade = std::exchange(upgradeCheck, {});
    if (upgrade) {
        if (!validCamera(view) || !active.matches(view) || !terrain_offer::high(upgrade->current,view) ||
            !terrain_offer::held(upgrade->pose,view)) {
            next = {};
            return finish("deferred");
        }
        // Only the height source changes. Keep full precision XYZ and lens.
        view["address"] = next.datum.terrain + '@' + view["address"].toString().section('@',1);
    }
    if (focusCheck) {
        const auto& check = *focusCheck;
        const bool valid = view["scene"] == scene && validCamera(view) && active.matches(view);
        if (step == Transfer::Checking) {
            ready = true;
            const auto serial = view["sceneSerial"].toInteger();
            if (!valid || serial == check.serial || !check.destination.matches(view,serial,{},check.requireLight)) {
                refused("Ray could not confirm the replacement focus. Kept the previous save.");
                return finish("restore failed");
            }
            sceneSerial = serial;
            if (!check.serial && restored) restored(); // validated restart in a different Ray process
            return finish("shows");
        }
        if (!valid || !check.current.matches(view,check.serial,{},check.requireLight) ||
            (!next.file.isEmpty() && !check.current.transform(view,check.destination,check.mode))) {
            was = scene;
            next = {};
            refused("Rendered focus or camera did not match. Ray kept the previous scene and clock.");
            return finish("refused");
        }
        if (next.file.isEmpty()) {
            focusView = view;
            return finish("shows");
        }
    }
    if (!next.stay) return open(); // a newer explicit destination won
    const auto terrain = view.value("terrain");
    // A failed tick can leave an endpoint or a partially displayed
    // segment. Recover only the camera during the full scene reload.
    // Never commit this intermediate time as a resolved provider sample.
    const auto seconds = view.value("epochSeconds");
    const auto span = view.value("epochInterval").toObject();
    const bool intermediate = pendingSun && !pendingSun->spheres.isEmpty() && active.epoch &&
        span["requestId"].toInteger() == pendingSun->request && span["from"] == *active.epoch &&
        span["to"] == pendingSun->seconds && seconds.isDouble() &&
        seconds.toDouble() > std::min(*active.epoch,pendingSun->seconds) &&
        seconds.toDouble() < std::max(*active.epoch,pendingSun->seconds);
    const bool pending = pendingSun && (seconds == pendingSun->seconds || intermediate) &&
        view["sceneSerial"].toInteger() == sceneSerial && sceneSerial > 0 &&
        view["epochScope"] == pendingSun->scope && requested.epoch &&
        view["sceneEpochSeconds"] == *requested.epoch && terrain.toObject()["epochSeconds"] == seconds;
    // Reloading the same file at the same epoch creates a different
    // camera owner. Older viewers may never have supplied a serial.
    const bool matched = (!sceneSerial || view["sceneSerial"].toInteger() == sceneSerial) &&
        active.matches(view) && (!terrain.isObject() || active.matches(terrain.toObject()));
    if (view["scene"] != scene || !(matched || pending) || !validCamera(view) || !next.datum.matches(view)) {
        retry = next.file;
        next = {};
        was = scene;
        refused("No matching rendered camera. Ray kept the previous scene.");
        return finish("refused");
    }
    // For a direct clock change in an orbital view, send the sampled
    // lens and pose with the scene, before Ray can present its default view.
    const bool orbitalJump = view["distant"].toObject()["focusSubmitted"].toBool() &&
        active.epoch && next.clock.epoch && *active.epoch != *next.clock.epoch;
    // The new scene owns its physical epoch and terrain. timeSeconds and
    // paused are local track state, independent of the physical clock.
    // A full moving sphere receipt can exceed the camera token budget.
    // The destination supplies its own sky and sphere bindings.
    for (const auto key : {"scene","epochSeconds","terrain","sceneSerial","epochScope","sceneEpochSeconds","distant","farLights","epochInterval","epochSegment"})
        view.remove(key);
    // Preserve just the datum for Ray to validate against the new scene.
    const auto radius = terrain.toObject().value("referenceRadiusM");
    if (radius.isDouble()) view["terrain"] = QJsonObject{{"referenceRadiusM",radius}};
    camera = QJsonDocument(view).toJson(QJsonDocument::Compact);
    transfer = Transfer::Opening;
    open(orbitalJump || upgrade.has_value());
}

static QString viewToken(const QByteArray& view) {
    return QString::fromLatin1(view.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

void Ray::restore(const QByteArray& view) {
    tell({"restore-view",viewToken(view)});
}

QJsonObject Ray::loading() const {
    return since.isValid() ? QJsonObject{{"of", QFileInfo(scene).completeBaseName()}, {"for", since.elapsed()}} : QJsonObject();
}
void Ray::begin(const QString& file, SessionClock clock) {
    pendingSun.reset();
    focusView = {};
    sceneSerial = 0;
    requested = clock;
    if (!since.isValid()) since.start();
    // Keep the last accepted file while a replacement is being probed.
    // A refusal leaves the renderer anchored to that previous scene.
    if (!running()) was.clear();
    else if (ready && !stays) was = scene;
    retry.clear();
    scene = file;
    if (unanswered.isEmpty()) stays = false;
    if (transfer != Transfer::Opening) loads(loading());
}
void Ray::finish(const QString& how) {
    if (!since.isValid()) return;
    focusCheck.reset();
    upgradeCheck.reset();
    auto end = loading();
    end.remove("for"), end["done"] = how;
    if (how != "refused") retry.clear();
    if (how == "refused") scene = was; // it still shows that one
    was.clear(), stays = false;
    since.invalidate();
    const auto fence = std::exchange(barrier, {});
    if (!fence.isEmpty() && how == "shows") tell(fence);
    loads(end);
}

void Ray::open(bool orbitalJump) {
    const auto [file, to, stay, clock, datum] = std::exchange(next, {});
    landing.reset();
    begin(file,clock);
    if (stay && !was.isEmpty()) retry = file;
    if (!running()) start({}, {}, to.name);
    else if (transfer == Transfer::Opening && (focusCheck || orbitalJump) && knows("scene-view")) {
        // Wait for the first restored frame. An attached observer also
        // needs a matching focus receipt before the new pose can be saved.
        transfer = Transfer::Restoring;
        write({"scene-view", scene, viewToken(std::exchange(camera, {}))});
        probe(false);
    } else {
        write({"scene", scene});
        probe(transfer == Transfer::Idle);
    }
    if (transfer == Transfer::Idle) arrive(to);
}

void Ray::start(const QByteArray& restoredCamera, FocusFrame restoredFrame, const QString& initial) {
    asked.invalidate(), transfer = Transfer::Idle, landing.reset(), trouble.clear(), last.clear(), unanswered.clear(), probing = 0;
    stays = false;
    process = child([this](const QString& text) { hear(text); }, [this](const QString& how) {
        if (trouble.isEmpty() && !ready) trouble = last;
        said("Ray " + how + (how.contains("code") && !trouble.isEmpty() ? " It said: " + trouble : QString()));
        next = {}, transfer = Transfer::Idle, camera.clear();
        finish(how);
        if (!ready && !QFileInfo(scene).isFile()) scene.clear(); // a name that Ray may not know
        runs(false);
    });
    if (!walking) walking = walks(program);
    // Control replies include Qt warnings. Without a controlling terminal
    // Qt can route them to journald, leaving the first-frame probe waiting.
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("QT_FORCE_STDERR_LOGGING", "1");
    for (const auto& option : Settings::known()) {
        if (option.rayVariable.isEmpty()) continue;
        const auto value = preferences.value(option.name);
        if (!value.isEmpty())
            env.insert(option.rayVariable, value == "on" ? "1" : value == "off" ? "0" : value);
    }
    env.insert("QT_MESSAGE_PATTERN", "%{message}");
    env.insert("RAY_LOG_SHADERS","1");
    if (checkpoint) env.insert("SPLATIVERSE_FINAL_SAMPLE","1");
    if (!endpoint.isEmpty()) env.insert("SPLATIVERSE_CONTROL",endpoint);
    if (!profile.isEmpty()) env.insert("SPLATIVERSE_SETTINGS",profile);
    process->setProcessEnvironment(env);
    QStringList arguments{"--control-stdin"};
    if (*walking) arguments << "--walk";
    // Select the initial tile footprint before the first draw. The queued
    // viewpoint and any subsequent landing still confirm ordinary arrival.
    const bool restoreAtLaunch = launchRestore && !restoredCamera.isEmpty();
    if (restoreAtLaunch) arguments << "--restore-view" << viewToken(restoredCamera);
    else if (launchViewpoint && !initial.isEmpty()) arguments << "--viewpoint" << initial;
    process->start(program, arguments << scene);
    // Ray queues the readiness probe behind the restored camera frame.
    if (!restoredFrame.data.isEmpty()) {
        focusCheck = FocusCheck{{},std::move(restoredFrame),0};
        transfer = Transfer::Restoring;
    }
    if (!restoreAtLaunch && !restoredCamera.isEmpty()) restore(restoredCamera);
    if (!preferences.value("pointer-ease").isEmpty()) applySetting("pointer-ease");
    probe(restoredCamera.isEmpty());
    said("Ray starts.");
    runs(true);
}

QString Ray::run(const QString& typed) {
    said_ = Nothing; // what comes now answers this
    const auto [args, wrong] = told().words.parse(typed);
    if (!wrong.isEmpty()) return wrong;
    if (args[0] == "scene-view") return "Use clock pause to resolve the attached camera.";
    if (args[0] == "epoch-sun" || args[0] == "epoch-lights" || args[0] == "epoch-spheres" || args[0] == "epoch-focus") return "Use clock play to keep the session and Ray at the same instant.";
    if (transferring()) {
        // A script must observe the new camera, including the asynchronous
        // interval before its scene command can be sent.
        if (args[0] == "barrier" && barrier.isEmpty()) { barrier = args; return {}; }
        return "Wait for the camera to finish moving to the replacement scene.";
    }
    if (args[0] == "goto" || args[0] == "fly-to" || args[0] == "viewpoint" || args[0] == "scene") landing.reset(); // somebody wants to be elsewhere
    const bool other = args[0] == "scene" && args.size() > 1;
    if (other) { // Ray itself knows its scenes by name, and says so if there is none
        next = {};
        begin(args[1].toString());
        if (!running()) return start(), QString();
    }
    if (scene.isEmpty()) return "Ray is not here. scene NAME starts it.";
    // It reads what waits for it once the scene shows.
    const bool here = running();
    if (!here) begin(scene,active), start();
    if (here && !ready) said("Ray does this once it has loaded.");
    else if (!other) asked.start();
    tell(args);
    if (other) probe();
    return {};
}

// A direct jump, also supported by older renderers.
QString Ray::go(const Goal& to) {
    if (!next.file.isEmpty()) next.to = to;
    if (!to.spot) return run("viewpoint " + to.name);
    if (!next.file.isEmpty()) return {};
    if (!ready) said("Ray does this once it has loaded.");
    said_ = Nothing, arrive(to);
    return {};
}

static const QString ground = "is-this-the-ground";
constexpr double eye = 2, overSea = 30, sure = .2; // meters
static QString addressOf(const Ray::Goal::Spot& at, double height) {
    return at.planet + QString("@%1,%2,%3,%4,%5").arg(at.latitude, 0, 'f', 7).arg(at.longitude, 0, 'f', 7).arg(height, 0, 'f', 2).arg(at.heading, 0, 'f', 2).arg(at.pitch, 0, 'f', 2);
}

void Ray::arrive(const Goal& to) {
    landing.reset();
    if (!to.name.isEmpty()) write({"viewpoint", to.name});
    if (!to.spot) return;
    const auto& at = *to.spot;
    if (at.height) return write({"goto", addressOf(at, *at.height)});
    if (help("goto").startsWith("goto ADDRESS [LANDING]"))
        return write({"goto", addressOf(at, 0), "surface"});
    // Earlier renderers report terrain clearance only from below.
    landing = Landing{at};
    feel(-1000);
}

QString Ray::fly(const Goal::Spot& at) {
    if (!knows("fly-to")) return "This renderer supports a direct jump only. Omit fly.";
    if (!running() || !ready || since.isValid() || !next.file.isEmpty() || transferring() || landing)
        return "Wait for the current view to finish loading before flying.";
    // Keep the existing sky and lens. A viewpoint or ground probe would
    // teleport the camera before the flight had even begun.
    QStringList words{"fly-to", addressOf(at, at.height.value_or(0))};
    if (!at.height) words << "surface";
    write(words);
    return {};
}

void Ray::feel(double height) {
    landing->probe = height, landing->surface.reset(), ++probing;
    write({"goto", addressOf(landing->at, height)}), write({ground});
}

bool Ray::felt(const QString& text) {
    static const QRegularExpression deep("^This address is ([\\d.]+) (m|km) below the (ground|surface of the sea)");
    if (text.startsWith(no) && text.contains(ground)) {
        const bool last = --probing == 0;
        if (landing) last ? land() : landing->surface.reset(); // what was said before was about another spot
        return true;
    }
    const auto m = deep.match(text);
    if (!m.hasMatch() || !probing) return false;
    if (!landing) return true; // somebody went elsewhere meanwhile
    const double unit = m.captured(2) == "km" ? 1000 : 1;
    landing->surface = landing->probe + m.captured(1).toDouble() * unit, landing->sea = m.captured(3) != "ground";
    landing->rough = m.captured(1).contains('.') ? unit / 10 : unit;
    return true;
}

void Ray::land() {
    const auto at = landing->at;
    const auto surface = landing->surface;
    if (!surface) {
        landing.reset(), write({"goto", addressOf(at, 9000)});
        return said("Ray does not say how high the ground is there, so the camera stands above all mountains.");
    }
    if (landing->rough > sure) return feel(std::max(-1000., *surface - 500)); // from nearby it says more digits
    const bool sea = landing->sea;
    landing.reset(), write({"goto", addressOf(at, *surface + (sea ? overSea : eye))});
    if (sea) said(QString("There is sea. The camera is %1 m above the water.").arg(overSea));
}

QString Ray::forms(const QString& program) {
    launchViewpoint = false;
    launchRestore = false;
    pairedEpoch = false;
    skyEpoch = false;
    sphereEpoch = false;
    focusEpoch = false;
    sheetEpoch = false;
    QProcess ask;
    ask.start(program, {"--forms"});
    if (!ask.waitForStarted(2000)) return {};
    ask.closeWriteChannel();
    if (!ask.waitForFinished(3000)) return ask.kill(), ask.waitForFinished(), QString{};
    if (ask.exitStatus() != QProcess::NormalExit || ask.exitCode()) return {};
    const auto advertised = QString::fromUtf8(ask.readAllStandardOutput());
    for (const auto& line : advertised.split('\n')) {
        const auto words = line.simplified().split(' ');
        if (words.first() == "directional" && words.contains("epoch-lights")) pairedEpoch = true;
        if (words.first() == "far-lights" && words.contains("epoch-axes")) skyEpoch = true;
        if (words.first() == "distant" && words.contains("epoch-spheres")) sphereEpoch = true;
        if (words.first() == "distant" && words.contains("epoch-focus")) focusEpoch = true;
        if (words.first() == "distant" && words.contains("epoch-sheet")) sheetEpoch = true;
        if (words.first() == "viewpoint" && words.contains("launch")) launchViewpoint = true;
        if (words.first() == "camera" && words.contains("launch-restore")) launchRestore = true;
    }
    return advertised;
}

QStringList Ray::legacyForms(const QString& forms) {
    bool light = false, far = false, bare = false, toward = false, air = false;
    for (const auto& line : forms.split('\n')) {
        const auto words = line.split(' ', Qt::SkipEmptyParts);
        light |= words.value(0) == "distant" && words.contains("light"), far |= words.value(0) == "far-lights";
        toward |= words.value(0) == "sun" && words.contains("toward");
        air |= words.value(0) == "planet" && words.contains("air");
        bare |= words.value(0) == "planet" && words.contains("bare") && words.contains("ice");
    }
    QStringList out;
    if (light && far) out << "sky";
    if (bare) out << "bare";
    if (air) out << "air";
    if (toward) out << "toward";
    return out;
}

bool Ray::walks(const QString& program) {
    QProcess ask;
    ask.start(program, {"--help"});
    if (!ask.waitForStarted(2000)) return false;
    ask.closeWriteChannel();
    if (!ask.waitForFinished(3000)) return ask.kill(), ask.waitForFinished(), false;
    static const QRegularExpression option("^\\s*--walk\\b", QRegularExpression::MultilineOption);
    return !ask.exitCode() && option.match(QString::fromUtf8(ask.readAllStandardOutput())).hasMatch();
}

bool Ray::knows(const QString& word) { return word == "scene" || told().words.knows(word); }
QStringList Ray::words() {
    auto names = told().words.names();
    names.removeAll("epoch-sun"); // private transport, advertised by the standalone viewer
    names.removeAll("epoch-lights");
    names.removeAll("epoch-spheres");
    names.removeAll("epoch-focus");
    return names;
}
QString Ray::help(const QString& about) { return about.isEmpty() && words().isEmpty() ? silent().trimmed() : told().words.help(about); }
QString Ray::silent() { return told().silent; }

QStringList Ray::scenesHere() {
    QStringList names;
    for (const auto& folder : QDir(scenes).entryList(QDir::Dirs | QDir::NoDotDot)) // with the folder itself, as "."
        if (folder != "assets" && folder != "lib")
            for (const auto& file : QDir(scenes + "/" + folder).entryInfoList({"*.scene"}, QDir::Files)) names << file.completeBaseName();
    names.sort(), names.removeDuplicates();
    return names;
}

// What Tab makes of a line for Ray: its words, and what it can choose from after scene, hud and exposure.
std::pair<std::string, std::vector<std::string>> Ray::complete(const std::string& typed) {
    const auto line = QString::fromStdString(typed), before = line.left(line.indexOf(' ') + 1), start = line.mid(before.size());
    const std::pair<std::string, std::vector<std::string>> nothing{typed, {}};
    if (start.contains(' ')) return nothing;
    const auto word = before.trimmed();
    const bool names = word.isEmpty() || word == "help";
    const auto all = names ? words() : word == "scene" ? scenesHere() : word == "hud" && knows(word) ? hudModes() : word == "exposure" && help(word).contains("exposure eye") ? QStringList{"eye", "camera", "fixed"} : QStringList();
    QStringList fit;
    for (const auto& name : all)
        if (name.startsWith(start)) fit << name;
    const auto offers = [&] {
        std::vector<std::string> list;
        for (const auto& name : fit) list.push_back(name.toStdString());
        return list;
    };
    if (fit.isEmpty() && !names) { // a part of a name does as well
        fit = all.filter(start, Qt::CaseInsensitive);
        if (fit.size() > 1) return {typed, offers()};
    }
    if (fit.isEmpty()) return nothing;
    if (fit.size() == 1) return {(before + fit[0] + (word.isEmpty() ? " " : "")).toStdString(), {}};
    auto common = fit[0];
    for (const auto& name : fit)
        while (!name.startsWith(common)) common.chop(1);
    return {(before + common).toStdString(), common == start ? offers() : std::vector<std::string>()};
}

bool Ray::canPreview(bool pair) const {
    return knows("restore-view") && knows("view-sample") &&
        (pair ? pairedEpoch && knows("epoch-lights") : knows("epoch-sun"));
}

bool Ray::previewLights(qint64 id, SessionClock before, SessionClock after, const QJsonObject& binding) {
    const bool pair = binding.contains("directional");
    if (!running() || !ready || transferring() || since.isValid() || !next.file.isEmpty() ||
        sceneSerial <= 0 || active != before || !before.epoch || !after.epoch || !canPreview(pair)) return false;
    QJsonArray command{pair ? "epoch-lights" : "epoch-sun",id,sceneSerial,*before.epoch,*after.epoch};
    const auto append = [&](const QJsonObject& source) {
        for (const auto key : {"towardWorld","color"}) {
            const auto values = source[key].toArray();
            if (values.size() != 3) return false;
            for (const auto v : values) command.append(v);
        }
        command.append(source["intensity"]);
        return true;
    };
    const auto sun = binding["primary"].toObject();
    if (!append(sun)) return false;
    for (const auto key : {"ambient","radiusDeg"}) command.append(sun[key]);
    if (pair && !append(binding["directional"].toObject())) return false;
    const auto sky = binding["loadedFromWorld"].toArray();
    if (binding.contains("loadedFromWorld")) {
        if (!skyEpoch || sky.size() != 9 || !requested.epoch || binding["sceneEpochSeconds"] != *requested.epoch)
            return false;
        command.append(*requested.epoch);
        for (const auto& v : sky) command.append(v);
    }
    for (qsizetype i = 5; i < command.size(); ++i)
        if (!command[i].isDouble() || !std::isfinite(command[i].toDouble())) return false;
    const auto spheres = binding["spheres"].toArray();
    if (!spheres.isEmpty()) {
        if (sky.isEmpty() || !sphereEpoch || !knows("epoch-spheres")) return false;
        QJsonArray lighting;
        for (qsizetype i=5;i<command.size();++i) lighting.append(command[i]);
        QJsonObject packet{{"epochSeconds",*after.epoch},{"lighting",lighting},{"spheres",spheres}};
        // Leave time in the 250 ms service period for generation, display
        // and acknowledgement. The renderer can decline a long angular arc.
        packet["blendMs"] = Settings::holds("clock-blend", preferences.value("clock-blend")).toInt();
        const auto token = QJsonDocument(packet).toJson(QJsonDocument::Compact).toBase64(QByteArray::Base64UrlEncoding);
        if (token.size() > 128 * 1024) return false;
        command = {"epoch-spheres",id,sceneSerial,*before.epoch,*after.epoch,QString::fromLatin1(token)};
    }
    pendingSun = LightRequest{id,*after.epoch,previewScope(pair),sky,spheres};
    tell(command);
    return true;
}

bool Ray::confirmSun(const QJsonObject& view, SessionClock target, const SurfaceDatum& datum) {
    if (!running() || !ready || transferring() || since.isValid() || view["scene"] != scene ||
        view["frame"] != "world" || !datum.matches(view) || !requested.epoch ||
        view["sceneEpochSeconds"] != *requested.epoch || !pendingSun || pendingSun->seconds != target.epoch ||
        sceneSerial <= 0 || view["sceneSerial"].toInteger() != sceneSerial ||
        view["epochScope"] != pendingSun->scope || !validCamera(view) || !target.matches(view) ||
        !target.matches(view["terrain"].toObject())) return false;
    if (pendingSun->scope == previewScope(true) &&
        view["terrain"].toObject()["sceneEpochSeconds"] != *requested.epoch) return false;
    if (!pendingSun->sky.isEmpty()) {
        const auto sky = view["farLights"].toObject();
        if (!target.matches(sky) || sky["sceneEpochSeconds"] != *requested.epoch ||
            sky["loadedFromWorld"].toArray() != pendingSun->sky || !sky["submitted"].toBool()) return false;
    }
    if (!pendingSun->spheres.isEmpty() &&
        !confirmedSpheres(pendingSun->spheres,view["distant"].toObject(),target)) return false;
    active = target;
    pendingSun.reset();
    return true;
}
