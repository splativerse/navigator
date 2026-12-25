#include "ray.h"
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcessEnvironment>
#include <QRegularExpression>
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

// Ray reads commands only once its scene shows. So the first one is a word that
// it does not know, and when it says so, the scene is there.
static const QString question = "is-the-scene-there", no = "Rejected scene command: ";
void Ray::probe() {
    ready = false, ++unanswered;
    process->write(QJsonDocument(QJsonArray{question}).toJson(QJsonDocument::Compact) + "\n");
    expose();
}

void Ray::expose(bool asked) {
    said_ = Nothing, aloud = asked;
    const auto wanted = running() && exposure ? exposure() : QString();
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
    const auto wanted = exposure ? exposure() : QString();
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
    return setting == "mapping" && !value.isEmpty() && value != "eye" ? "Ray cannot draw other light yet, and shows what an eye sees." : QString();
}

// Ray prints a lot while it starts. An answer is what follows a command.
void Ray::hear(const QString& text) {
    if (text.startsWith(no) && text.contains(question)) {
        if (--unanswered > 0) return; // another scene comes after this one
        ready = true;
        if (!stays) said("Ray shows " + QFileInfo(scene).completeBaseName() + ".");
        if (!next.file.isEmpty()) show(next.file, next.place, next.stay);
        else finish(stays ? "refused" : "shows");
        return;
    }
    if (locating) {
        static const QRegularExpression address("^(?:Copied|The address is) (.+)$");
        const auto found = address.match(text);
        if (found.hasMatch() || text.startsWith(no)) return open(found.captured(1));
    }
    if (exposed(text)) return printed(text);
    if (text.startsWith(no)) {
        if (!ready && text.contains(scene)) stays = true;
        return refused(text.mid(no.size()));
    }
    if (text.contains("error", Qt::CaseInsensitive)) trouble = text;
    else if (!ready && !text.isEmpty()) last = text;
    printed(text);
    if (asked.isValid() && asked.elapsed() < 1000 && !text.isEmpty()) said(text);
}

void Ray::tell(const QJsonArray& command) { process->write(QJsonDocument(command).toJson(QJsonDocument::Compact) + "\n"); }
void Ray::write(const QStringList& words) { tell(QJsonArray::fromStringList(words)); }

void Ray::show(const QString& file, const QString& place, bool stay) {
    // Once it is lost where somebody stands, it stays lost.
    next = {file, place, stay && (next.file.isEmpty() || next.stay)};
    if (!running()) return open();
    if (!ready || locating) return;
    if (!next.stay) return open();
    locating = true;
    write({"copy-address"});
}

QJsonObject Ray::loading() const {
    return since.isValid() ? QJsonObject{{"of", QFileInfo(scene).completeBaseName()}, {"for", since.elapsed()}} : QJsonObject();
}
void Ray::begin(const QString& file) {
    if (!since.isValid()) since.start();
    scene = file, was.clear(), stays = false;
    loads(loading());
}
void Ray::finish(const QString& how) {
    if (!since.isValid()) return;
    auto end = loading();
    end.remove("for"), end["done"] = how;
    if (how == "refused" && !was.isEmpty()) scene = was; // it still shows that one
    was.clear();
    since.invalidate();
    loads(end);
}

// Without an address the camera goes to the named place.
void Ray::open(const QString& address) {
    const auto [file, place, stay] = std::exchange(next, {});
    locating = false;
    begin(file);
    if (running()) write({"scene", scene}), probe();
    else start();
    address.isEmpty() ? write({"viewpoint", place}) : write({"goto", address});
}

void Ray::start() {
    asked.invalidate(), locating = false, trouble.clear(), last.clear(), unanswered = 0;
    process = child([this](const QString& text) { hear(text); }, [this](const QString& how) {
        if (trouble.isEmpty() && !ready) trouble = last;
        said("Ray " + how + (how.contains("code") && !trouble.isEmpty() ? " It said: " + trouble : QString()));
        next = {}, locating = false;
        finish(how);
        if (!ready && !QFileInfo(scene).isFile()) scene.clear(); // a name that Ray may not know
        runs(false);
    });
    process->start(program, {"--control-stdin", scene});
    probe();
    said("Ray starts.");
    runs(true);
}

QString Ray::run(const QString& typed) {
    said_ = Nothing; // what comes now answers this
    const auto [args, wrong] = told().words.parse(typed);
    if (!wrong.isEmpty()) return wrong;
    const bool other = args[0] == "scene" && args.size() > 1;
    if (other) { // Ray itself knows its scenes by name, and says so if there is none
        next = {}, locating = false;
        const auto before = running() ? scene : QString();
        begin(args[1].toString());
        was = before;
        if (!running()) return start(), QString();
    }
    if (scene.isEmpty()) return "Ray is not here. scene NAME starts it.";
    // It reads what waits for it once the scene shows.
    const bool here = running();
    if (!here) begin(scene), start();
    if (here && !ready) said("Ray does this once it has loaded.");
    else if (!other) asked.start();
    tell(args);
    if (other) probe();
    return {};
}

// A jump. A flight there would only need another word here.
QString Ray::go(const QString& place) {
    if (!next.file.isEmpty()) next.place = place;
    return run("viewpoint " + place);
}

bool Ray::knows(const QString& word) { return word == "scene" || told().words.knows(word); }
QStringList Ray::words() { return told().words.names(); }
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

// What Tab makes of a line for Ray: its words, and what it can choose from after scene and exposure.
std::pair<std::string, std::vector<std::string>> Ray::complete(const std::string& typed) {
    const auto line = QString::fromStdString(typed), before = line.left(line.indexOf(' ') + 1), start = line.mid(before.size());
    const std::pair<std::string, std::vector<std::string>> nothing{typed, {}};
    if (start.contains(' ')) return nothing;
    const auto word = before.trimmed();
    const bool names = word.isEmpty() || word == "help";
    const auto all = names ? words() : word == "scene" ? scenesHere() : word == "exposure" && help(word).contains("exposure eye") ? QStringList{"eye", "camera", "fixed"} : QStringList();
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
