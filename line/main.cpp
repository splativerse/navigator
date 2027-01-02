// The command line over a generated system, as a program. It reads lines from
// the terminal, from a script and from a local socket, and tells everybody on
// that socket what changed, one JSON object on a line. Windows are programs of
// their own: they can end, or be ended, without this one.
#include "figure.h"
#include "scene_files.h"
#include "surface.h"
#include "graph_query.h"
#include "line.h"
#include "session_programs.h"
#include "passage.h"
#include "observer.h"
#include "survey.h"
#include "ray.h"
#include "screen.h"
#include "startup_report.h"
#include "settings.h"
#include "coordinates.h"
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include "terrain_offer.h"
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QStandardPaths>
#include "session_sockets.h"
#include "session_pose.h"
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QThread>
#include <atomic>
#include <cmath>
#include <csignal>
#include <memory>
#include <mutex>
#include <optional>
#include <unistd.h>

namespace {
QByteArray json(const QJsonObject& o) { return QJsonDocument(o).toJson(QJsonDocument::Compact) + "\n"; }

// Quick offers and full views must agree when an old checkpoint reopens
// a system. Keep the renderer's full capabilities for every other system.
struct PreviousProjection {
    QJsonValue seed;
    QStringList options;

    static QJsonValue systemSeed(const QJsonArray& rows) {
        for (const auto row : rows) {
            const auto body = row.toObject();
            if (body.contains("id") && body["seed"].isDouble()) return body["seed"];
        }
        return {};
    }
    bool select(const QJsonArray& rows, const QStringList& capabilities) {
        options.clear();
        seed = systemSeed(rows);
        if (seed.isNull() || capabilities.value(0) != "--ray-forms") return false;
        auto forms = capabilities.value(1).split('\n');
        for (auto& form : forms) {
            auto words = form.simplified().split(' ');
            if (words.first() == "planet" && words.removeAll("radius-sea-ice")) {
                form = words.join(' ');
                options = {"--ray-forms",forms.join('\n')};
                return true;
            }
        }
        return false;
    }
    bool applies(const QJsonArray& rows) const {
        return !options.isEmpty() && systemSeed(rows) == seed;
    }
};

int wake[2]; // a signal arrives as a byte, since a handler may do little else
void stop(int) { [[maybe_unused]] const auto n = write(wake[1], "", 1); }

// Whether a picture of the one fits the other. What only one of them has does not count.
bool alike(const QJsonObject& now, const QJsonObject& then) {
    if (then.isEmpty()) return false;
    for (const char* name : {"class", "mass", "light", "water", "white", "temperature"}) {
        if (!now[name].isObject() || !then[name].isObject()) continue;
        const auto a = now[name].toObject().value("value"), b = then[name].toObject().value("value");
        const double wide = std::max(.01 * std::abs(b.toDouble()), QString(name) == "white" ? .005 : 1e-12);
        if (a.isDouble() && b.isDouble() ? std::abs(a.toDouble() - b.toDouble()) > wide : a != b) return false;
    }
    return true;
}

// Keep quitting bounded even if an external startup provider is stalled.
bool finished(QProcess& run, int timeout) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!QThread::currentThread()->isInterruptionRequested() && elapsed.elapsed() < timeout) {
        if (run.waitForFinished(100)) return true;
        if (run.error() != QProcess::Timedout) break;
    }
    run.kill();
    run.waitForFinished();
    return false;
}

// A program that gets some lines, answers, and ends.
Line::Ran ran(const QString& program, const QStringList& arguments, const QByteArray& input = {}, int timeout = 20000) {
    if (QThread::currentThread()->isInterruptionRequested()) return {1, {}, "Cancelled."};
    QProcess run;
    run.start(program, arguments);
    if (!run.waitForStarted()) return {1, {}, (program + ": " + run.errorString()).toUtf8()};
    run.write(input);
    run.closeWriteChannel();
    if (!finished(run, timeout)) return {1, {}, (program + " takes too long.").toUtf8()};
    const bool good = run.exitStatus() == QProcess::NormalExit && !run.exitCode();
    return {good ? 0 : 1, run.readAllStandardOutput(), run.readAllStandardError()};
}
// Beside this program, or in the repository beside this one, as it is built there.
QString nearby(const QString& name, const QString& built) {
    const auto here = QCoreApplication::applicationDirPath() + "/" + name;
    return QFileInfo(here).isFile() ? here : QDir::cleanPath(QStringLiteral(NAVIGATOR_ROOT "/../") + built + "/" + name);
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QCommandLineParser options;
    options.setApplicationDescription("A command line over a generated system. Type help. It works alone, and with the navigator and Ray in windows of their own.");
    options.addHelpOption();
    options.addPositionalArgument("system", "The system to begin with: a seed, or a file.", "[system]");
    const auto beside = QCoreApplication::applicationDirPath() + "/";
    options.addOptions({{"generator", "The program that makes a system: system of splativerse/bodies.", "file", nearby("system", "bodies/build/bin")},
                        {"sampler", "Inspect a point through the system provider. Defaults to sample beside the generator.", "file"},
                        {"looks", "The program that says how Ray shows a body: looks of splativerse/bodies.", "file", nearby("looks", "bodies/build/bin")},
                        {"regions", "The program that says where the climates of a body meet, for the window: regions of splativerse/bodies.", "file", nearby("regions", "bodies/build/bin")},
                        {"neighborhood", "The program that makes up the stars around one: neighborhood of splativerse/bodies. Without it there are none.", "file", nearby("neighborhood", "bodies/build/bin")},
                        {"graph-host", "Application supplying the graph subcommand.", "file"},
                        {"tools", "Absolute path to the application's trusted Python tool runner.", "file"},
                        {"profile", "Graph profile to inspect in this session.", "name", "local"},
                        {"startup-report", "Report selected parts and observed loads. Use auto, quiet or verbose.", "mode", "auto"},
                        {"with", "Enable an optional system generator part for this session. Repeat for more parts.", "part"},
                        {"programs", "Folder of session command files.", "folder", "programs"},
                        {"run", "Start a named command file.", "name"},
                        {"exit-after", "Exit when the startup program and its deferred commands finish."},
                        {"headless", "Serve clients without reading stdin or opening windows at startup. Requires --socket."},
                        {"navigator", "Open the navigator's window at once."},
                        {"start-orbit", "Open the --shown body in orbit after Navigator connects."},
                        {"scene", "Open Ray with this scene at once.", "name"},
                        {"restore", "Restore a compatible observer before choosing the opening orbit."},
                        {"fresh", "Skip saved observer state for this launch."},
                        {"no-session", "Disable reading and writing ordinary observer checkpoints."},
                        {"resume", "Restore the last interrupted crossing for this home system."},
                        {"shown", "The body that Ray will show first. What changes there is told from the beginning.", "id"},
                        {"plates", "A folder with pictures of the bodies, as ID.png, or with one such folder for each system, named by its number.", "folder"},
                        {"settings", "The folder with what lasts from one time to the next: the file navigator, and mappings.", "folder", Settings::usual()},
                        {"plate", "The program that draws a picture of a body that has none (plate of splativerse/bodies).", "file"},
                        {"socket", "Where other programs can connect.", "file"},
                        {"watch-socket", "Offer local session events and frame requests without command access.", "file"},
                        {"json", "Print the lines that go to the socket, and not those for people."},
                        {"log", "Write session events as JSON lines to a new file.", "file"},
                        {"draw", "The program that draws the figure.", "file", QStringLiteral(NAVIGATOR_ROOT "/figure/navigator.py")},
                        {"letters", "How large the letters in the navigator's history and line are.", "small,large", "1,2"},
                        {"window", "The program of the navigator's window.", "file", beside + "ray_navigator"},
                        {"ray", "The program of Ray.", "file", nearby("ray", "ray/build")},
                        {"systems", "The folder with kept systems, which load takes by their short names.", "folder", QDir::cleanPath(QStringLiteral(NAVIGATOR_ROOT "/../bodies/system"))},
                        {"scenes", "The folder scenes of Ray. Without it, the one beside the folder of --ray.", "folder"}});
    options.process(app);

    if (options.isSet("exit-after") && !options.isSet("run"))
        return fprintf(stderr,"--exit-after requires --run NAME.\n"),1;
    const bool orbit = options.isSet("start-orbit");
    if (orbit && (!options.isSet("navigator") || options.value("shown").isEmpty() ||
                  options.isSet("scene") || options.isSet("run") || options.isSet("resume")))
        return fprintf(stderr, "--start-orbit requires --navigator and --shown, without --scene, --run or --resume.\n"), 1;
    if (orbit && options.value("shown").contains(QRegularExpression("[\\s/]")))
        return fprintf(stderr, "--start-orbit needs a single body ID.\n"), 1;
    const bool headless = options.isSet("headless");
    const auto toolRunner = options.value("tools");
    if (options.isSet("tools") && (!QDir::isAbsolutePath(toolRunner) || !QFileInfo(toolRunner).isFile()))
        return fprintf(stderr, "--tools needs an absolute path to the application runner.\n"),1;
    if (options.isSet("restore") && (headless || options.isSet("fresh") || options.isSet("no-session")))
        return fprintf(stderr,"--restore excludes --fresh, --no-session and --headless.\n"),1;
    if (headless && (options.value("socket").isEmpty() || options.isSet("navigator") || options.isSet("scene"))) {
        fprintf(stderr, "--headless requires --socket FILE and excludes --navigator and --scene.\n");
        return 1;
    }
    QFile log(options.value("log"));
    if (options.isSet("log") && !log.open(QIODevice::WriteOnly | QIODevice::NewOnly, QFile::ReadOwner | QFile::WriteOwner)) {
        fprintf(stderr, "Cannot create log %s: %s\n", qPrintable(log.fileName()), qPrintable(log.errorString()));
        return 1;
    }
    const auto reportMode = options.value("startup-report");
    if (reportMode != "auto" && reportMode != "quiet" && reportMode != "verbose")
        return fprintf(stderr, "--startup-report expects auto, quiet or verbose.\n"),1;
    Screen screen(!headless);
    Line line;
    const bool plain = options.isSet("json");
    const bool interactive = screen.typing && !plain;
    bool refused = false, over = false; // over: nothing more comes on standard input
    line.shown = options.value("shown");
    Settings settings(options.value("settings"));
    StartupReport report{screen, reportMode == "verbose" ||
        (interactive && reportMode == "auto" && !options.isSet("exit-after") && settings.value("lines") != "quiet"),
        reportMode == "verbose", interactive};
    line.settings = &settings;
    line.controls.load(settings.folder());
    line.systems = options.value("systems");
    line.keepMappings(settings.folder() + "/mappings");
    line.readMappings = [&] { return Mappings(QStringLiteral(NAVIGATOR_ROOT "/line/mappings"), settings.folder() + "/mappings"); };
    // Soon after a change, and at the end.
    QTimer writing;
    writing.setSingleShot(true), writing.setInterval(400);
    const auto write = [&] {
        const auto was = settings.all();
        if (const auto why = settings.write(); !why.isEmpty() && line.tell) line.tell({{"said", "The settings are not kept: " + why}, {"from", "settings"}});
        if (settings.all() == was) return;
        // Somebody has edited the file meanwhile, and that counts from now on.
        if (line.tell) line.tell({{"changed", "settings"}, {"to", line.remembered()}});
        if (line.ray)
            for (const auto& k : Settings::known())
                if (settings.value(k.name) != was.value(k.name)) line.ray->applySetting(k.name);
    };
    writing.callOnTimeout(write);
    line.keep = [&] { writing.start(); };
    // The nearest stars, the brightest ones, and the center of the galaxy, from what the program prints.
    line.beyond = [program=options.value("neighborhood")](quint64 seed) {
        QProcess run;
        run.start(program, {QString::number(seed)});
        if (!finished(run, 5000) || run.exitStatus() != QProcess::NormalExit || run.exitCode()) return Line::Neighborhood{};
        std::vector<QJsonObject> stars, chosen;
        QJsonArray signs;
        const auto sign = [&](const QString& name, const char* kind, const QJsonObject& of) { signs << QJsonObject{{"id", of["id"]}, {"name", name}, {"kind", kind}, {"toward", of["toward"]}, {"distance", of["distance"]}, {"unit", "pc"}, {"origin", "made up"}}; };
        Line::Neighborhood result;
        const auto source = run.readAllStandardOutput();
        result.revision = QString::fromLatin1(QCryptographicHash::hash(source, QCryptographicHash::Sha256).toHex().left(16));
        for (const auto& text : source.split('\n')) {
            const auto o = QJsonDocument::fromJson(text).object();
            if (o["units"].toObject()["distance"] == "pc") result.completePc = o["close"].toDouble();
            if (o["kind"] == "galaxy center") sign("center of the galaxy", "galaxy", o);
            else if (o["kind"] == "star") {
                const auto id = o["id"].toString();
                const auto v = o["toward"].toArray();
                const double pc = o["distance"].toDouble();
                if (id.isEmpty() || v.size() != 3 || pc <= 0) continue;
                auto host = o["system"].toObject();
                if (!host.isEmpty())
                    for (auto key : {"temperature","class","giant"}) host[key] = o[key];
                result.hosts.insert(id, {host, {id,pc*v[0].toDouble(),pc*v[1].toDouble(),pc*v[2].toDouble()}, pc});
                stars.push_back(o);
            }
        }
        const auto first = [&](const char* by) { // the three with the least of it
            const auto end = stars.begin() + std::min<std::ptrdiff_t>(3, std::ssize(stars));
            std::partial_sort(stars.begin(), end, stars.end(), [&](const auto& a, const auto& b) { return a[by].toDouble() < b[by].toDouble(); });
            for (auto s = stars.begin(); s != end; ++s)
                if (std::none_of(chosen.begin(), chosen.end(), [&](const auto& c) { return c["id"] == (*s)["id"]; })) chosen.push_back(*s);
        };
        first("magnitude"), first("distance");
        for (const auto& s : chosen) sign(s["class"].toString() + (s["giant"].toBool() ? " giant " : " star ") + s["id"].toString(), "star", s);
        // Preserve the original 256 nearest + brightest sample as a prefix.
        // Fill new slots with the closest stars missing from that sample.
        constexpr size_t prefix = 2048, limit = 4096;
        QJsonArray points;
        QJsonObject hosts;
        const auto include = [&](const QJsonObject& star) {
            const auto id = star["id"].toString();
            const auto& host = *result.hosts.constFind(id);
            if (!host.system.isEmpty()) hosts[id] = host.system;
            points << host.point;
        };
        const auto near = stars.begin() + std::min<std::ptrdiff_t>(256, std::ssize(stars));
        const auto bright = stars.begin() + std::min<std::ptrdiff_t>(prefix, std::ssize(stars));
        const auto end = stars.begin() + std::min<std::ptrdiff_t>(limit, std::ssize(stars));
        const auto closer = [](const auto& a, const auto& b) { return a["distance"].toDouble() < b["distance"].toDouble(); };
        std::partial_sort(stars.begin(), near, stars.end(), closer);
        std::partial_sort(near, bright, stars.end(), [](const auto& a, const auto& b) { return a["magnitude"].toDouble() < b["magnitude"].toDouble(); });
        std::partial_sort(bright, end, stars.end(), closer);
        std::for_each(stars.begin(), end, include);
        result.signs = signs;
        result.sample = {{"unit","pc"}, {"points",points}, {"hosts",hosts}, {"current","home"}, {"count",int(stars.size())}};
        if (!hosts.isEmpty())
            result.sample["search"] = QJsonObject{{"maxPc",Line::Neighborhood::maxPc}, {"maxHosts",Line::Neighborhood::maxHosts},
                                                   {"completePc",result.completePc}, {"revision",result.revision}};
        return result;
    };
    // The provider validates part names. Keep this selection independent of
    // the separate graph profile used for local scene and atlas queries.
    line.systemParts = options.values("with");
    line.systemParts.removeAll("climate");
    line.systemParts.removeAll("places");
    line.systemParts.removeDuplicates();
    line.systemParts.sort();
    report.say("Graph profile · " + options.value("profile") + "   Generator parts · " +
               (QStringList{"climate","places"} + line.systemParts).join(", "));
    QStringList selected{"--with", "climate", "--with", "places"};
    for (const auto& part : line.systemParts) selected << "--with" << part;
    line.generate = [program=options.value("generator"),selected](const QStringList& arguments, const QByteArray& input) {
        return ran(program, arguments + selected, input);
    };
    const auto source = QStandardPaths::findExecutable(options.value("generator"));
    line.settingsFolder = settings.folder();
    line.generatorPath = source;
    line.readPin();
    const auto sampler = options.isSet("sampler") ? options.value("sampler")
        : source.isEmpty() ? QString() : QFileInfo(source).absoluteDir().filePath("sample");
    // The map and a selected point can ask concurrently. Share one lazy
    // schema reply for this fixed provider without blocking the session.
    struct SampleSchema { std::mutex mutex; std::optional<Line::Ran> result; };
    line.sample = [sampler,&app,&report,land=line.systemParts.contains("biosphere"),schema=std::make_shared<SampleSchema>()](const QStringList& arguments, const QByteArray& input) -> Line::Ran {
        if (!QFileInfo(sampler).isExecutable()) return {1, {}, "Point sampling is unavailable. Check the Bodies sample executable."};
        const auto request = land ? QStringList{"--with=biosphere"} + arguments : arguments;
        if (arguments.first() != "--schema") return ran(sampler, request, input);
        const std::lock_guard lock(schema->mutex);
        if (schema->result) return *schema->result;
        const auto result = ran(sampler, request, input, 2000);
        if (!QThread::currentThread()->isInterruptionRequested()) {
            schema->result = result;
            if (report.enabled) QMetaObject::invokeMethod(&app, [&report,result] {
                if (result.code) report.say("Sampler · schema query failed");
                else report.schema("Sampler", QJsonDocument::fromJson(result.out).object());
            }, Qt::QueuedConnection);
        }
        return result;
    };

    QTemporaryDir own; // figures, and what belongs to them
    QDir(own.path()).mkdir("plates"), QDir(own.path()).mkdir("maps");
    const auto pictures = options.isSet("plates") ? QDir(options.value("plates")).absolutePath() : QString();
    // Either one folder, or below it one or more for a system: 190 and 190-dim
    // for one with that number in its name.
    const auto foldersOf = [&](const QString& seed) {
        QStringList all;
        const auto number = QRegularExpression("\\d+").match(QFileInfo(seed).completeBaseName()).captured();
        if (!number.isEmpty())
            for (const auto& name : QDir(pictures).entryList({number, number + "-*"}, QDir::Dirs, QDir::Name)) all << pictures + "/" + name;
        return all.isEmpty() ? QStringList{pictures} : all;
    };
    // A folder says in its system.jsonl how the bodies were that it shows. A
    // picture fits a body that is like that now, to 1 %. Without such a file it
    // fits the bodies of which nobody has stated anything.
    // Draw the selected search result first. Ray can still be in another system.
    QProcess drawer;
    QByteArray before; // the bodies of the last time. Looking elsewhere changes none
    QObject::connect(&drawer, &QProcess::readyReadStandardOutput, [&] {
        drawer.readAllStandardOutput();
        line.tell({{"changed", "plates"}, {"to", own.filePath("plates")}});
    });
    line.pictures = [&](const QString& seed, const QJsonArray& bodies, const QStringList& same) {
        if (pictures.isEmpty() && !options.isSet("plate")) return QString();
        const QDir to(own.filePath("plates"));
        QByteArray data;
        for (const auto& b : bodies) data += json(b.toObject());
        if (std::exchange(before, data) == data) return to.path();
        if (drawer.state() != QProcess::NotRunning) { // or it puts old pictures among the new ones
            drawer.blockSignals(true), drawer.kill(), drawer.waitForFinished();
            drawer.readAllStandardOutput(), drawer.blockSignals(false);
        }
        for (const auto& old : to.entryList(QDir::Files | QDir::System)) QFile::remove(to.filePath(old));
        for (const auto& from : pictures.isEmpty() ? QStringList() : foldersOf(seed)) {
            QMap<QString, QJsonObject> shown;
            QFile file(from + "/system.jsonl");
            const bool says = file.open(QIODevice::ReadOnly);
            while (says && !file.atEnd())
                if (const auto o = QJsonDocument::fromJson(file.readLine()).object(); o.contains("id")) shown[o["id"].toString()] = o;
            for (const auto& b : bodies) {
                const auto now = b.toObject();
                const auto id = now["id"].toString();
                const QFileInfo picture(from + "/" + id + ".png");
                if (id.isEmpty() || id.contains('/') || !picture.isFile() || (says ? !alike(now, shown.value(id)) : !same.contains(id))) continue;
                QFile::link(picture.filePath(), to.filePath(id + ".png")); // the first one stays
            }
        }
        QStringList missing;
        const auto selected = line.here();
        const auto first = selected.isEmpty() ? line.shown : selected;
        for (const auto& b : bodies) {
            const auto row = b.toObject();
            const auto id = row["id"].toString();
            if (id.isEmpty() || row["kind"] == "ring" || id.contains('/') || to.exists(id + ".png")) continue;
            if (id == first) missing.prepend(id);
            else missing.append(id);
        }
        if (!headless && options.isSet("plate") && !missing.isEmpty()) {
            drawer.start(options.value("plate"), QStringList{"--fill", to.path()} + missing);
            drawer.write(data), drawer.closeWriteChannel();
        }
        return to.path();
    };
    // looks says what a body looks like, in the words of a scene file for Ray.
    const auto scenes = options.isSet("scenes") ? options.value("scenes") : QDir::cleanPath(QFileInfo(options.value("ray")).absolutePath() + "/../scenes");
    std::optional<QStringList> capabilities;
    PreviousProjection previous;
    bool scopedPreview = false;
    Ray ray(settings);
    const auto looks = [&capabilities, &previous, &scopedPreview, &ray, scenes, renderer=options.value("ray"), provider=options.value("looks")]
                       (const QJsonArray& bodies, QStringList asked, const QString& previewOnly = {}) {
        if (!capabilities) {
            const auto forms = ray.forms(renderer);
            // Current adapters select their own supported forms. Keep older looks usable.
            const auto help = ran(provider, {"--help"});
            scopedPreview = !help.code && help.out.contains("--preview-only");
            if (!help.code && help.out.contains("--ray-forms"))
                capabilities = QStringList{"--ray-forms", forms};
            else
                capabilities = QStringList{"--can", Ray::legacyForms(forms).join(',')};
        }
        if (scopedPreview && !previewOnly.isEmpty()) asked << "--preview-only" << previewOnly;
        QByteArray lines;
        for (const auto& b : bodies) lines += json(b.toObject());
        const auto& forms = previous.applies(bodies) ? previous.options : *capabilities;
        return ran(provider, QStringList{"--scenes", scenes} + forms + asked, lines);
    };
    const auto places = [looks](Line& session, const QJsonArray& bodies) -> QString {
        auto args = QStringList{"--quick"} + session.clock.arguments();
        if (!session.previewSheetFolder.isEmpty()) args << "--preview-sheet" << session.previewSheetFolder;
        const auto reply = looks(bodies, args, session.previewOnly);
        FocusSheet layer;
        const auto unavailable = QString("This provider could not resolve the selected epoch.");
        if (reply.code && session.clock.epoch) return unavailable;
        QJsonObject worlds, notes, lights, positions, debris, offers, focus;
        for (const auto& row : reply.out.split('\n')) {
            if (row.trimmed().isEmpty()) continue;
            const auto o = QJsonDocument::fromJson(row).object();
            const auto id = o["id"].toString();
            if (session.clock.epoch && (id.isEmpty() || !session.clock.matches(o))) return unavailable;
            if (!o["places"].toArray().isEmpty()) worlds[id] = o["places"];
            if (o.contains("placeNotes")) notes[id] = o["placeNotes"];
            const bool bindings = session.previewOnly.isEmpty() || id == session.previewOnly;
            if (!session.previewSheetFolder.isEmpty() && id == session.previewOnly)
                layer = {o["previewSheet"].toObject(),o["previewVeil"].toObject()};
            if (bindings && o["previewFocus"].isObject()) focus[id] = o["previewFocus"];
            if (o.contains("illumination")) {
                auto sources = o["illumination"].toArray();
                for (qsizetype i = 0; i < sources.size(); ++i) {
                    auto light = sources.at(i).toObject();
                    if (light.contains("epochSeconds") && !session.clock.matches(light)) return unavailable;
                    // Older providers may send a whole sky for each surface.
                    // Keep their physical samples without broadcasting all those lists.
                    if (!bindings && (light.contains("previewSky") || light.contains("previewSun"))) {
                        light.remove("previewSky");
                        light.remove("previewSun");
                        sources[i] = light;
                    }
                }
                lights[id] = sources;
                if (bindings && o["previewLights"].isObject()) offers[id] = o["previewLights"];
            }
            const auto sample = o["debris"].toObject();
            if (sample["frame"] == "parent" && sample["seconds"] == session.clock.epoch.value_or(0)
                && sample["members"].isArray() && sample["members"].toArray().size() <= 256)
                debris[id] = sample;
            if (session.clock.epoch && o["place"].isObject()) positions[id] = o["place"];
        }
        if (session.clock.epoch && reply.out.trimmed().isEmpty()) return unavailable;
        session.worlds = worlds;
        session.illumination = lights;
        session.previewBindings = {offers,focus,layer};
        session.placeNotes = notes;
        session.debris = debris;
        session.positions = positions;
        return {};
    };
    line.places = places;
    // The HUD and selected sites use one immutable region map. The provider
    // gets no camera or sample coordinates, only the body and catalogue.
    struct Chart {
        QString body;
        QByteArray rows;
        globe::Surface surface;
    };
    const auto chart = [regions=options.value("regions"), last=std::make_shared<std::atomic<std::shared_ptr<const Chart>>>()]
        (const QJsonArray& bodies, const QString& of, int timeout) -> std::shared_ptr<const Chart> {
        QByteArray rows;
        for (const auto& b : bodies) if (b.toObject().contains("id")) rows += json(b.toObject());
        if (const auto saved = last->load(); saved && saved->body == of && saved->rows == rows) return saved;
        const auto reply = ran(regions, {of}, rows, timeout);
        const auto source = QJsonDocument::fromJson(reply.out).object();
        if (reply.code || source["body"] != of) return {};
        const auto layer = globe::Surface::displayLayer(source);
        if (layer["body"] != of) return {};
        auto next = std::make_shared<Chart>(Chart{of, std::move(rows), globe::Surface::read(layer,true)});
        last->store(next);
        return next;
    };
    line.mapCell = [chart](const QJsonArray& bodies, const QString& of, double latitude, double longitude) {
        if (const auto map = chart(bodies, of, 2000)) return map->surface.mapCell({longitude, latitude});
        return QJsonObject{{"status","missing"}, {"none","The region provider did not return a map for this body."}};
    };
    SceneFiles written;
    const auto prepareScene = [looks, chart, &written, plate=options.value("plate"),
                               folder=own.path()](const QJsonArray& bodies, const QString& of, const QString& place, bool overlay, SessionClock clock) -> Line::Scene {
        const auto refuse = [](const QString& why) { return Line::Scene{{}, {}, {}, {}, why}; };
        QStringList asked{of};
        if (const auto at = Coordinates::read(place)) asked << QString("--at=%1,%2%3").arg(at->latitude, 0, 'g', 10).arg(at->longitude, 0, 'g', 10).arg(at->orbit ? ",orbit" : "");
        else if (!place.isEmpty()) asked << "--place" << place;
        if (!plate.isEmpty()) asked << "--plate" << plate << "--maps" << QDir(folder).filePath("maps"); // for the bodies in its sky
        const auto priorVisit = terrain_offer::visit();
        const auto answer = looks(bodies, asked + clock.arguments());
        const auto o = QJsonDocument::fromJson(answer.out).object();
        if (answer.code || o.isEmpty()) return refuse("looks does not answer: " + QString::fromUtf8(answer.error).trimmed());
        if (const auto why = o["refused"].toString(); !why.isEmpty()) return refuse(why);
        if (clock.epoch && (!clock.matches(o) || !o["epochBound"].toBool()))
            return refuse("The scene provider and Ray must both support the requested epoch. Use clock reset for authored lighting.");
        const auto datum = SurfaceDatum::read(o);
        if (!datum) return refuse("The scene provider returned an inconsistent terrain identifier or reference radius.");
        const auto list = [&](const char* key) { return o[key].toVariant().toStringList(); };
        auto files = o["files"].toObject();
        // Surface guides share the same provider and spherical coordinates
        // as the map. A space portrait has a different coordinate frame.
        const bool ground = o["scene"].toString().contains("(planet ") && !o["scene"].toString().contains("(ground off)");
        if (const auto map = overlay && ground ? chart(bodies, of, 20000) : nullptr) {
            const auto& surface = map->surface;
            QJsonArray paths;
            for (const auto* kind : {&surface.borders, &surface.coasts})
                for (const auto& edge : *kind) {
                    QJsonArray points;
                    for (auto p : edge.points) points.append(QJsonArray{p.x(),p.y()});
                    paths.append(points);
                }
            const auto raster = surface.raster(true);
            if (!paths.isEmpty() || !raster.isEmpty()) {
                QJsonObject guide{{"body",of},{"layer",surface.layer},{"paths",paths},{"lights",o["illumination"]}};
                if (clock.epoch) guide["epochSeconds"] = *clock.epoch;
                if (!raster.isEmpty()) guide["regions"] = raster;
                files[of + ".scene.standpoint.json"] = QString::fromUtf8(QJsonDocument(guide).toJson(QJsonDocument::Compact));
            }
        }
        // Each scene-N directory sits beside maps. Keep the content-derived
        // map name in the recipe, without this process's temporary root.
        // Ray resolves picture files relative to the containing scene.
        auto scene = o["scene"].toString();
        scene.replace(QDir(folder).filePath("maps/"), QStringLiteral("../maps/"));
        files[of + ".scene"] = scene;
        QString error;
        const auto file = written.write(folder, of + ".scene", files, error);
        if (file.isEmpty()) return refuse(error);
        Line::Scene out{file, o["ground"].toString(), list("places"), list("said"), {},o["illumination"].toArray()};
        out.datum = *datum;
        if (auto id = terrain_offer::visit(); id != priorVisit) out.visitId = id;
        if (ground) {
            out.previewLights = o["previewLights"].toObject();
            out.directionalLights = o["directionalLights"].toArray();
        }
        if (!ground && clock.epoch) {
            const auto render = o["render"].toObject()[of].toObject();
            out.focus.data = render["focusFrame"].toObject();
            out.layer = {render["sheet"].toObject(),render["veil"].toObject()};
        }
        if (const auto s = o["stand"].toObject(); !s.isEmpty())
            out.spot = Ray::Goal{"there", Ray::Goal::Spot{s["planet"].toString(), s["latitude"].toDouble(), s["longitude"].toDouble(), s["heading"].toDouble(), s["pitch"].toDouble(), s.contains("height") ? std::optional(s["height"].toDouble()) : std::nullopt}};
        return out;
    };
    line.scene = [&](const QJsonArray& bodies, const QString& of, const QString& place, SessionClock clock) {
        return prepareScene(bodies, of, place, Ray::knows("overlay"), clock);
    };
    line.workerScene = [prepareScene] {
        return [prepareScene,overlay=Ray::knows("overlay")](const QJsonArray& bodies, const QString& of, const QString& place, SessionClock clock) {
            return prepareScene(bodies, of, place, overlay, clock);
        };
    };
    // What the words under a map say in short.
    line.surface = [regions=options.value("regions")](const QJsonArray& bodies, const QString& of, QString& said, QJsonObject& details) -> QString {
        QByteArray lines;
        for (const auto& b : bodies) lines += json(b.toObject());
        const auto answer = ran(regions, {of}, lines);
        const auto o = QJsonDocument::fromJson(answer.out).object();
        if (o.isEmpty()) return "The map cannot be read: " + QString::fromUtf8(answer.error).trimmed();
        QStringList rows;
        const auto info = o["standpoint"].toObject();
        if (!info.isEmpty()) {
            details["standpoint"] = info;
            rows << info["summary"].toString();
            QStringList layers;
            for (const auto layer : info["layers"].toArray()) layers << layer.toString();
            if (!layers.isEmpty()) rows << "Map layers include " + layers.join(", ") + ".";
            for (const auto limit : info["limitations"].toArray()) rows << limit.toString();
        }
        if (info.isEmpty() || !info["layers"].toArray().isEmpty())
            for (const auto& r : o[o["reasons"].toArray().isEmpty() ? "says" : "reasons"].toArray()) rows << r.toString();
        rows.removeDuplicates();
        said = rows.join('\n');
        return {};
    };
    int snapshots = 0;
    line.snapshot = [&] {
        return [folder=own.path(),serial=++snapshots,draw=options.value("draw"),
                width=screen.pictures ? screen.width() : 1280](const QJsonObject& now, const QString& of, QString& png) -> QString {
            const auto name = QDir(folder).filePath(QString("%1-%2").arg(serial).arg(QString(of).replace('/', '_')));
            if (const auto why = figure::write(name + ".jsonl", now, of); !why.isEmpty()) return why;
            QProcess run;
            run.start("python3", figure::arguments(draw, name + ".jsonl", now, of, "dark", width, name));
            if (!finished(run, 20000)) return "The figure cannot be drawn: " + run.errorString();
            QFile::remove(name + ".jsonl"), QFile::remove(name + ".jsonl.back");
            if (run.exitStatus() != QProcess::NormalExit || run.exitCode()) {
                const auto why = QString::fromUtf8(run.readAllStandardError()).trimmed().section('\n', -1);
                return why.isEmpty() ? QString("The figure cannot be drawn.") : why;
            }
            png = name + "-dark.png";
            return {};
        };
    };

    // A body drawn large takes some seconds, and nobody waits for it.
    int paintings = 0;
    std::vector<std::unique_ptr<QProcess>> painters; // they end with this program
    if (options.isSet("plate")) line.paint = [&](const QJsonArray& bodies, const QString& of) -> QString {
        const auto png = own.filePath(QString("picture-%1.png").arg(++paintings));
        std::erase_if(painters, [](const auto& p) { return p->state() == QProcess::NotRunning; });
        auto* run = painters.emplace_back(std::make_unique<QProcess>()).get();
        run->setStandardOutputFile(png);
        QObject::connect(run, &QProcess::finished, [&line, run, png, of](int code, QProcess::ExitStatus how) {
            const auto words = QString::fromUtf8(run->readAllStandardError()).trimmed();
            if (code || how != QProcess::NormalExit) line.tell({{"refused", "The picture of " + of + " cannot be drawn. " + words.section('\n', -1)}, {"from", "picture"}});
            else line.tell({{"picture", png}, {"of", of}, {"plate", true}, {"text", (of + " " + words).trimmed()}});
        });
        run->start(options.value("plate"), {of, "900"});
        if (!run->waitForStarted()) return "The picture cannot be drawn: " + run->errorString();
        for (const auto& b : bodies) run->write(json(b.toObject()));
        run->closeWriteChannel();
        return {};
    };

    SessionPose session(line);
    SessionSockets sockets(line, session);
    const auto amount = [&] { return settings.value("lines").isEmpty() ? QString("summary") : settings.value("lines"); };
    // What a pane does shows once the hand rests, since a line that stands here stays.
    QTimer rests;
    rests.setSingleShot(true), rests.setInterval(700);
    QJsonObject moving;
    QString wrote;  // what somebody typed for the entry that begins, if it says something shorter
    QString inside; // the entry whose command speaks now: typed, or of a pane
    const auto print = [&](const QJsonObject& e) {
        const auto by = e["by"].toString();
        const bool faulty = e.contains("refused");
        if (!by.isEmpty() && !faulty && (amount() == "quiet" || (e["view"].toBool() && amount() != "all"))) return;
        // Leave report paths in terminal output even when a program exits.
        const bool expand = e["open"].toBool() || amount() == "all" || !e["details"].toObject()["reports"].toArray().isEmpty();
        auto text = !faulty && expand && e.contains("details") ? Entries::text(e) : Entries::line(e);
        if (!faulty && e.contains("details") && !expand) text += QString("   show %1").arg(e["id"].toInt());
        if (!by.isEmpty()) {
            const auto source = screen.color && !faulty ? "\x1b[33m" + by + "\x1b[0m" : by;
            text = source + ": " + text;
        }
        for (const auto& n : e["notes"].toArray()) text += (text.isEmpty() ? "" : "\n") + n.toString();
        if (!text.isEmpty()) screen.say(text, faulty);
    };
    rests.callOnTimeout([&] { print(std::exchange(moving, {})); });
    const auto answers = [&](const QJsonObject& e) {
        if (!e["done"].toBool()) return;
        if (!moving.isEmpty() && moving["id"] != e["id"]) rests.stop(), print(std::exchange(moving, {}));
        if (e["by"].toString().isEmpty()) return print(e);
        moving = e, rests.start();
    };
    const auto hear = [&](const QJsonObject& change) {
        if (sockets.connected() || plain || log.isOpen()) {
            const auto event = json(change);
            sockets.publish(event);
            if (plain) printf("%s", event.constData()), fflush(stdout);
            if (log.isOpen() && (log.write(event) != event.size() || !log.flush())) {
                screen.say("Logging stopped: " + log.errorString(), true);
                log.close();
            }
        }
        if (const auto text = line.diagnostics.receive(change); !text.isEmpty()) {
            const auto record = json({{"diagnostic",text}});
            sockets.publish(record);
            if (plain) printf("%s",record.constData()), fflush(stdout);
            else if (!headless) screen.say(text);
        }
        if (change.contains("refused")) refused = true;
        if (change["changed"] == "at" || change["changed"] == "bodies") screen.where = line.here(); // before all that is printed below
        if (plain || headless) return;
        const auto from = change["from"].toString();
        // At a terminal, entries stand for all that commands say. A script gets every answer whole.
        if (screen.typing && change.contains("entry")) {
            const auto e = change["entry"].toObject();
            wrote = e["typed"].toString();
            inside = e["done"].toBool() ? QString() : e["by"].toString().isEmpty() ? "typed" : "pane";
            return answers(e);
        }
        if (screen.typing && (change.contains("said") || change.contains("refused")) && (!inside.isEmpty() || (amount() == "quiet" && !change.contains("refused") && !change["confirm"].toBool()))) return;
        if (screen.typing && change.contains("line") && inside == "pane") return;
        if (change.contains("line") && (from != "terminal" || !screen.typing)) screen.say("> " + change["line"].toString() + (from == "terminal" ? QString() : "   (" + from + ")"));
        else if (change.contains("line")) screen.say("> " + (wrote.isEmpty() ? change["line"].toString() : wrote));
        if (change.contains("said")) screen.say(change["said"].toString());
        if (change.contains("refused")) screen.say(change["refused"].toString(), true);
        if (change.contains("picture")) {
            const auto png = change["picture"].toString();
            if (screen.pictures) screen.show(png);
            else screen.say(change["text"].toString() + "\n" + png);
        }
        if (change.contains("prompt")) !line.prompt().isEmpty() ? screen.say(line.prompt()) : screen.draw();
    };
    line.tell = hear;
    GraphQuery graph(line, options.value("graph-host"), options.value("profile"));

    std::vector<std::unique_ptr<QProcess>> windows;
    line.ray = &ray;
    SessionPrograms programs(line,ray,session,options.value("programs"));
    sockets.checkSiteCapabilities = [&] { programs.checkSiteCapabilities(line); };
    Survey survey(line,ray,programs,session);
    Passage passage(line,ray,own.path(),settings.folder(),options.value("profile"),[looks](quint64 seed,const QString& host,SessionClock clock) {
        const auto result = looks({}, QStringList{"--crossing",QString::number(seed),host} + clock.arguments());
        return result.code ? QJsonObject{} : QJsonDocument::fromJson(result.out).object();
    });
    auto& automation = programs.runner;
    ray.program = options.value("ray"), ray.scenes = scenes;
    ray.profile = settings.folder();
    const bool remember = !headless && !options.isSet("no-session") && !options.isSet("run") &&
        (screen.typing || options.isSet("navigator") || options.isSet("restore"));
    const bool restore = remember && !options.isSet("scene") && !options.isSet("resume") &&
        !options.isSet("fresh") && (orbit || options.isSet("restore")) && Ray::knows("restore-view");
    Observer observer(line,ray,settings.folder(),options.value("profile"),remember);
    ray.picked = [&](const QString& id) { line.pickBody(id,true); };
    const auto alone = [&] { // when the last window goes, and nobody can type
        const auto open = [](const auto& p) { return p && p->state() != QProcess::NotRunning; };
        return over && line.startup.isEmpty() && line.preparing.isEmpty() && !automation.active() && !graph.active() && !ray.running() && std::none_of(windows.begin(), windows.end(), open);
    };
    const auto done = [&] {
        if (alone()) QTimer::singleShot(0, &app, &QCoreApplication::quit);
    };
    programs.finished = done;
    if (line.query) line.query = [&,query=line.query](const QStringList& words) {
        const auto why = query(words);
        if (why.isEmpty()) programs.started(SessionPrograms::Work::Graph);
        return why;
    };
    graph.done = [&] {
        const auto error = line.graph.value("error").toString();
        if (report.enabled && line.graph.value("query") == "schema")
            report.schema("Graph", line.graph.value("result").toObject(), error);
        programs.completed(SessionPrograms::Work::Graph,error);
        done();
    };
    ray.printed = [&](const QString& text) { hear({{"ray", text}}); };
    ray.said = [&](const QString& text) { line.aside(text), hear({{"said", text}, {"from", "ray"}}), done(); };
    ray.refused = [&](const QString& why) { programs.rendererFailed(why); line.aside(why), hear({{"refused", why}, {"from", "ray"}}); };
    ray.loads = [&](const QJsonObject& how) {
        if (!report.shown && how["done"] == "shows") {
            report.say("Ray · loaded " + how["of"].toString());
            report.shown = true;
        }
        const bool upgrade = line.terrainTransfer();
        if (!how.contains("done")) session.clear();
        else line.previewLoaded(how["done"].toString());
        if (how["done"] != "deferred") observer.loading(how);
        if (upgrade && how.contains("done")) QTimer::singleShot(0, &app, [&] { programs.drain(line); });
        hear({{"changed", "loading"}, {"to", how}});
        line.showing();
    };
    ray.runs = [&](bool now) {
        if (!now) report.shown = false;
        if (!now) {
            session.clear();
            observer.ended();
            programs.rendererFailed("Ray closed.");
        }
        hear({{"changed", "running"}, {"to", now}});
        line.showing();
    };
    line.watched = [&] { return sockets.hasNavigator(); };
    line.quit = [&] { programs.shutdown(); observer.quit(); };

    // Ray publishes PNGs by atomic rename. Keep the input loop free while the
    // renderer reads back a frame. Only the session chooses a capture path.
    QTimer capture;
    QElapsedTimer requested;
    QPointer<QLocalSocket> recipient;
    QString pending;
    QStringList recent;
    int serial = 0;
    bool local = false;
    sockets.capture = [&](QLocalSocket* client) -> QString {
        if (!own.isValid()) return "No temporary folder for a frame.";
        if (capture.isActive() || (requested.isValid() && requested.elapsed() < 1000)) return "Frame capture busy.";
        const auto file = own.filePath(QString("frame-%1.png").arg(++serial));
        if (!ray.requestFrame(file)) return "Ray has no view ready.";
        requested.start();
        pending = file;
        recipient = client;
        local = !client;
        if (local) programs.started(SessionPrograms::Work::Frame);
        capture.start(50);
        return {};
    };
    capture.callOnTimeout([&] {
        const bool saved = QFileInfo::exists(pending);
        if (!saved && ray.running() && requested.elapsed() < 10000) return;
        capture.stop();
        if (saved) {
            recent.append(pending);
            if (recent.size() > 4) QFile::remove(recent.takeFirst());
        }
        const QString failure = "Ray did not return a frame.";
        if (local) {
            programs.completed(SessionPrograms::Work::Frame,saved ? QString() : failure);
            if (saved) hear({{"picture", pending}, {"of", "Ray frame"}, {"text", "Ray frame"}, {"rendered", true}, {"from", "ray"}});
            else hear({{"refused", failure}, {"from", "ray"}});
        } else if (recipient) {
            recipient->write(json(saved ? QJsonObject{{"frame", pending}} : QJsonObject{{"frameError", failure}}));
        }
    });
    line.frame = [&] { return sockets.capture(nullptr); };
    line.openNavigator = [&]() -> QString {
        if (sockets.endpoint().isEmpty()) return "There is no command socket.";
        windows.push_back(child({}, [&](const QString& how) { hear({{"said", "The navigator " + how}, {"from", "navigator"}}), done(); }));
        windows.back()->start(options.value("window"), {"--socket", sockets.endpoint(), "--draw", options.value("draw"), "--letters", options.value("letters"), "--regions", options.value("regions")});
        return {};
    };
    QFileSystemWatcher arrivals; // pictures may come one after another
    QTimer soon;
    soon.setSingleShot(true), soon.setInterval(150);
    soon.callOnTimeout([&] { before.clear(), line.renew(); });
    if (!pictures.isEmpty()) {
        arrivals.addPath(pictures);
        for (const auto& one : QDir(pictures).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) arrivals.addPath(pictures + "/" + one);
    }
    QObject::connect(&arrivals, &QFileSystemWatcher::directoryChanged, &soon, [&] { soon.start(); });

    const auto folder = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const auto name = options.isSet("socket") ? options.value("socket") : folder + QString("/ray-line-%1").arg(QCoreApplication::applicationPid());
    if (options.isSet("watch-socket") && options.value("watch-socket").isEmpty())
        return fprintf(stderr, "Use a separate observation socket.\n"), 1;
    if (const auto error = sockets.listen(name, options.value("watch-socket")); !error.isEmpty()) {
        fprintf(stderr, "%s\n", qPrintable(error));
        if (options.isSet("socket") || options.isSet("watch-socket") || options.isSet("navigator")) return 1;
    }

    ray.endpoint = sockets.endpoint();
    line.remember(settings.read());

    QByteArray typed;
    std::optional<QSocketNotifier> keyboard;
    screen.prompt.complete = [&](const std::string& text) { return line.complete(text); };
    screen.prompt.interrupt = [&] { if (automation.active()) automation.cancel(); else line.cancel("terminal"), screen.say("^C"); };
    const bool script = !isatty(STDIN_FILENO);
    const auto one = [&](const QString& text) {
        if (!text.trimmed().startsWith('#')) line.enter(text, "terminal", script);
    };
    const auto readInput = [&] {
        char bytes[4096];
        const auto n = read(STDIN_FILENO, bytes, sizeof bytes);
        if (n <= 0) {
            keyboard->setEnabled(false), over = true;
            if (screen.typing || alone()) app.quit();
            return;
        }
        if (screen.typing) {
            if (n == 1 && bytes[0] == 4) return screen.say("Type quit yes to close the session and its windows.");
            if (n == 1 && bytes[0] == 27) return line.cancel("terminal");
            if (n == 1 && bytes[0] == 12) return printf("\x1b[H\x1b[2J"), screen.draw(); // Ctrl+L
            for (const auto& text : screen.prompt.type({bytes, size_t(n)})) one(QString::fromStdString(text));
            if (!screen.prompt.offers.empty()) {
                QStringList names;
                for (const auto& o : screen.prompt.offers) names << QString::fromStdString(o);
                screen.say(names.join("  "));
            }
            return screen.draw();
        }
        typed.append(bytes, n);
        for (int end; (end = int(typed.indexOf('\n'))) >= 0;) {
            const auto text = QString::fromUtf8(typed.left(end));
            typed.remove(0, end + 1);
            one(text);
        }
    };
    if (!headless) {
        keyboard.emplace(STDIN_FILENO, QSocketNotifier::Read);
        QObject::connect(&*keyboard, &QSocketNotifier::activated, readInput);
    }
    if (pipe(wake)) return 1;
    QSocketNotifier signals_(wake[0], QSocketNotifier::Read);
    QObject::connect(&signals_, &QSocketNotifier::activated, &app, &QCoreApplication::quit);
    for (const int s : {SIGINT, SIGTERM, SIGHUP}) signal(s, stop);
    signal(SIGPIPE, SIG_IGN);

    const auto system = options.positionalArguments().value(0, "1");
    const auto target = orbit ? line.shown : QString();
    const auto phase = [&](const QString& name) {
        line.startup = name.isEmpty() ? QJsonObject{} : QJsonObject{
            {"phase", name}, {"system", QFileInfo(system).fileName()}, {"target", target}};
        hear({{"changed", "startup"}, {"to", line.startup}});
    };
    const auto startProgram = [&] {
        if (options.isSet("scene") && !line.take("scene " + options.value("scene"), "start")) return false;
        if (options.isSet("run")) {
            const auto name = options.value("run");
            if (name.contains(QRegularExpression("\\s")) || name.isEmpty() ||
                !line.take("run "+name+(options.isSet("exit-after") ? " --exit" : ""),"start") || !automation.active())
                return fprintf(stderr,"Cannot start the requested program.\n"),false;
        }
        return true;
    };

    const auto start = [&] {
        if (options.isSet("resume") && !options.isSet("scene")) {
            if (!line.take("cross resume","start")) return false;
            if (!line.preparing.isEmpty()) {
                programs.restored = [&](bool ok) {
                    if (ok && startProgram()) return true;
                    app.exit(1);
                    return false;
                };
                return true;
            }
        }
        return startProgram();
    };

    // The event loop owns the live Line, its clients and all child windows.
    // Each provider job has exclusive use of the provider cache until it
    // finishes. Commands which need it wait in the normal foreground queue.
    std::unique_ptr<QThread> systemJob, sceneJob;
    std::unique_ptr<Line> initial;
    QString failure;
    Line::Scene opening;
    const auto ready = [&] {
        phase({});
        if (!start()) return app.exit(1);
        programs.drain(line);
        done();
    };
    if (screen.typing || options.isSet("navigator") || remember) {
        phase("system");
        if (options.isSet("navigator")) line.take("navigator", "start");
        initial = std::make_unique<Line>();
        initial->systemParts = line.systemParts;
        initial->generate = line.generate;
        initial->beyond = line.beyond;
        initial->places = places;
        systemJob.reset(QThread::create([&,overlay=restore && Ray::knows("overlay")] {
            failure = initial->begin(system);
            if (failure.isEmpty()) initial->tools.discover(toolRunner);
            if (failure.isEmpty()) observer.prepare(*initial,restore,[&](const QJsonArray& bodies,const QString& id,const QString& view, SessionClock clock) {
                return prepareScene(bodies,id,view,overlay,clock);
            }, [&](const QJsonArray& rows) { return previous.select(rows,*capabilities); });
        }));
        QObject::connect(systemJob.get(), &QThread::finished, &app, [&] {
            if (!failure.isEmpty()) {
                fprintf(stderr, "%s\n", qPrintable(failure));
                hear({{"refused", failure}, {"from", "start"}});
                return app.exit(1);
            }
            line.tools = std::move(initial->tools);
            line.adopt(*initial);
            report.system(line.tools, !toolRunner.isEmpty());
            initial.reset();
            if (observer.open() || !orbit) return ready();
            phase("scene");
            programs.drain(line);
            sceneJob.reset(QThread::create([&, bodies=line.sceneData(), overlay=Ray::knows("overlay"), clock=line.clock] {
                opening = prepareScene(bodies, target, "orbit", overlay, clock);
            }));
            QObject::connect(sceneJob.get(), &QThread::finished, &app, [&] {
                // Use the ordinary go command for validation, history and
                // dispatch, supplying its already prepared scene exactly once.
                line.startup = {};
                auto normal = std::exchange(line.scene, [&](const QJsonArray&, const QString&, const QString&, SessionClock) { return opening; });
                line.takePrepared("go " + target + " orbit");
                line.scene = std::move(normal);
                ready();
            });
            sceneJob->start();
        });
        systemJob->start();
    } else {
        // A service or a piped script expects a complete first snapshot.
        if (const auto why = line.begin(system); !why.isEmpty()) return fprintf(stderr, "%s\n", qPrintable(why)), 1;
        line.tools.discover(toolRunner);
        report.system(line.tools, !toolRunner.isEmpty());
        if (!start()) return 1;
    }
    if (!screen.early.isEmpty())
        for (const auto& text : screen.prompt.type(screen.early.toStdString())) one(QString::fromStdString(text));
    screen.draw();
    const auto status = app.exec();
    programs.shutdown();
    for (auto* job : {systemJob.get(),sceneJob.get()})
        if (job) { job->requestInterruption(); job->wait(); }
    for (auto& w : windows) end(*w);
    if (drawer.state() != QProcess::NotRunning) {
        drawer.blockSignals(true);
        drawer.kill();
        drawer.waitForFinished();
    }
    for (auto& p : painters) p->blockSignals(true), p->kill(), p->waitForFinished(); // nobody hears of them any more
    ray.leave();
    write();
    return status || automation.failedExit || (refused && !headless && !screen.typing) ? 1 : 0;
}
