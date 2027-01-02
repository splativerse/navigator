#pragma once
#include "edits.h"
#include "entries.h"
#include "filter.h"
#include "mapping.h"
#include "passage.h"
#include "ray.h"
#include "focus_sheet.h"
#include "settings.h"
#include "search_log.h"
#include "session_controls.h"
#include "clock_playback.h"
#include "session_log.h"
#include "session_tools.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QStringList>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

// The command line over a generated system. It holds all there is to know: the
// seed, what somebody stated, the body one looks at, the history. Everybody who
// sends a line is equal, and everybody hears what changed. It opens no window
// and starts no program, that is up to whoever owns it.
class Line {
    friend class ProviderJob;
    friend class SessionPrograms;
    friend class Passage;
    friend class Observer;
    friend class SessionPose;
    QJsonObject lastSite; // immutable input for registered tools, separate from the live camera
    QJsonObject checkpoint;
    QJsonObject passage;
    std::function<QString(Line&,bool,Passage::Prepared&)> crossing;
    std::function<QString(const QStringList&,QString&,const Passage::Prepared&,Line&)> openCrossing;
    friend class Survey;
  public:
    SessionClock clock;
    ClockPlayback playback;
    bool preview = false; // incomplete scene until clock pause resolves the full snapshot
    QString previewSheetFolder; // only during a scoped focus observation
    QString previewOnly; // detached playback query only. Empty for discovery, "-" for browsing
    bool terrainTransfer() const { return upgrading.has_value(); }
    void previewLoaded(const QString& status);
    bool confirmPreview(const QJsonObject& view, SessionClock target);
    QJsonObject previewLights(const Line& sample) const;
    struct { QJsonObject lights, focus; FocusSheet layer = {}; } previewBindings; // quick offers, separate from physical data
    std::function<void()> startClockTicks;
    QString sheetFolder() const;
    bool followingPreview() const { return preview && !attached.isEmpty(); }
    FocusFrame previewFocus(const Line& sample) const;
    QJsonObject clockState() const;
    QString clockText() const;
    void adoptSample(Line& staged, const QJsonObject& frame = {});
    QStringList systemParts; // optional generator parts, fixed for the session
    SearchLog searchLog;
    QString settingsFolder, generatorPath, pinnedOrbit;
    void readPin();
    std::function<void(const QJsonObject&)> clockChanged;
    QJsonObject debris; // bounded member samples by belt, separate from catalogue rows
    QJsonObject positions; // epoch-specific orbital positions for published snapshots
    SessionLog diagnostics;
    SessionTools tools;
    struct Ran { int code = 0; QByteArray out, error; };
    std::function<Ran(const QStringList&, const QByteArray&)> generate; // system of splativerse/bodies, with these arguments and this input
    std::function<Ran(const QStringList&, const QByteArray&)> sample; // point provider for the selected system
    std::optional<bool> canSampleShore; // unknown until a map needs footprint actions
    QJsonObject graph, startup, preparing;
    std::function<bool(const QStringList&,const QString&,const QString&,const QString&)> submit;
    std::function<void()> interrupt;
    std::function<QString(const QStringList&)> query;
    std::function<QString(const QString&)> walkGround;
    Ray* ray = nullptr;                                 // without it, its words are refused
    std::function<QString(const QStringList&,QString&)> program;
    std::function<bool(const QString&,const QString&,const QString&,bool)> suspend;
    std::function<void()> quit;                         // ends all
    std::function<QString()> openNavigator;             // the same for another window
    std::function<QString()> frame;                     // request a picture from a running Ray
    std::function<void(const QJsonObject&)> tell;       // one change
    // What lies beyond the system of an invented star, by its seed: names, directions, distances.
    struct Neighborhood {
        static constexpr int maxPc = 500, maxHosts = 128;
        QJsonArray signs;
        QJsonObject sample; // sent to views
        // The full catalogue stays with the session, in its original frame.
        struct Host { QJsonObject system; QJsonArray point; double distance; };
        QMap<QString, Host> hosts;
        QString revision;
        double completePc = 0;
    };
    std::function<Neighborhood(quint64 seed)> beyond;
    Settings* settings = nullptr;                       // what lasts. Without it, set is refused
    std::function<Mappings()> readMappings;             // the files as they are now
    void keepMappings(const QString& folder) { edits.folder = folder, news << edits.load(); } // where the user's own ones stand
    std::function<void()> keep;                         // the settings have changed
    std::function<bool()> watched;                      // whether a window says that Ray loads
    SessionControls controls;
    QJsonObject illumination, observer, placeNotes, worlds;
    void observe(const QJsonObject& pose);
    void pickBody(const QString& id, bool fromRay, const QString& spot = {});
    bool hasStandpoint() const;
    void showing(bool browsing = false);                                     // Ray shows something else, or nothing
    QString systems;                                    // the folder with the kept ones, for load
    QString shown;                                      // the body that Ray shows, or will show first
    // What Ray can show of a body, as a file for it that is new whenever something in it is.
    struct Scene {
        QString file, ground; // ground: is the same as long as somebody can stay where they stand
        QStringList places, said;
        QString refused; // why there is nothing to see
        QJsonArray lights = {};
        std::optional<Ray::Goal> spot = {}; // if the place is not one of these
        SurfaceDatum datum = {};
        FocusFrame focus = {};
        FocusSheet layer = {};
        QJsonObject previewLights = {}; // full scene's numeric offer
        QString visitId = {}; // session-local producer receipt, never persisted
        QJsonArray directionalLights = {}; // slots present in the loaded scene
    };
    std::function<Scene(const QJsonArray& bodies, const QString& of, const QString& place, SessionClock)> scene; // the hour can depend on the place
    std::function<decltype(scene)()> workerScene; // freeze renderer capabilities on the session thread
    std::function<QString(Line&,const QJsonArray& bodies)> places; // the same for all bodies without files: the places by body, where one can go
    // A folder with pictures of the bodies that have one now, as ID.png, or
    // nothing. same: those that are as they were before anybody stated anything.
    std::function<QString(const QString& seed, const QJsonArray& bodies, const QStringList& same)> pictures;
    // Draws the figure of a body from all that is known now. A reason, or nothing and the file.
    using Snapshot = std::function<QString(const QJsonObject& now, const QString& of, QString& png)>;
    std::function<Snapshot()> snapshot;
    // What the map of a surface is based on, in sentences. A reason why there is none, or nothing.
    std::function<QString(const QJsonArray& bodies, const QString& of, QString& said, QJsonObject& details)> surface;
    std::function<QJsonObject(const QJsonArray& bodies, const QString& of, double latitude, double longitude)> mapCell;
    // Draws a body large, and tells when it is there. A reason, or nothing.
    std::function<QString(const QJsonArray& bodies, const QString& of)> paint;

    Line();
    // Only the first system is computed in isolation. Publish it on the
    // session thread, retaining clients, settings and terminal history.
    void adopt(Line& initial);
    QJsonArray data() const;
    QJsonArray sceneData() const; // retain the catalogue's draw policy when rebuilding a graph
    QString begin(const QString& system); // a seed or a file. Returns a reason, or nothing
    // Only split typed input. Programs, pane actions and queued commands stay atomic.
    void enter(const QString& text, const QString& from, bool script = false);
    // A line from somebody. True unless it was refused. pane: which one sent it, if nobody typed it.
    bool take(const QString& text, const QString& from, const QString& pane = {}, bool script = false);
    bool takePrepared(const QString& text);
    void flushFollow();
    void cancel(const QString& from); // the command that waits for an answer
    void aside(const QString& text) { if (runs) asides << text; } // what Ray says while a command runs belongs to its entry
    QString here() const { return bodies.empty() || state.at == bodies[0].id ? QString() : state.at; } // where one is, but for the star
    QString prompt() const; // the question of the command that waits, with its options
    // What Tab makes of a line, and the names that are possible if there are several.
    std::pair<std::string, std::vector<std::string>> complete(const std::string& text) const;
    QJsonObject everything(const QJsonObject& session = {}) const; // for somebody who has just come
    void renew(); // more pictures of bodies are there
    QJsonObject remembered() const; // the settings
    void remember(const QStringList& remarks); // the settings have been read, and this was wrong with them

  private:
    QString clockBlocked() const;
    QString attached;
    FocusFrame::Mode attachmentMode = FocusFrame::Mode::Focus;
    std::function<void()> commitFocus;
    QString setFrame(const QStringList& words, QString& said);
    QString playFrame(QString& said);
    QString stepFrame(Line& staged, QString& said);
    void attach(QString id, FocusFrame::Mode mode = FocusFrame::Mode::Focus);
    QJsonObject savedClock() const;
    QString prepareClock(const QStringList&, QString&);
    void adoptClock(SessionClock);
    struct State {
        QString seed = "1", at, sort = "well"; // seed: or the name of a file
        QByteArray file; // what stood in it
        QMap<QString, QString> stated; // "p3.mass" and "2 jupiter"
        QString nearby;
        QJsonObject frame;
        std::shared_ptr<const State> home;
        std::optional<quint64> catalogue;
        bool operator==(const State&) const = default;
    };
    struct Body { QString id, parent, kind; QJsonObject data; };
    QString what(const Body& body) const; // rock planet, star of class G
    struct Ask { QString question, kind; QStringList options; }; // kind: body, property, value, place, or nothing
    enum class Takes { Nothing, Body, Value, Place }; // what a name after it can be
    struct Word {
        QString name, usage, help;
        // What is missing from the words so far, or a question that is empty.
        std::function<Ask(const QStringList&)> missing;
        std::function<QString(const QStringList&, QString& said)> run; // a reason, or nothing
        // What Tab offers though nothing is missing, after these words and the beginning of the next.
        std::function<QStringList(const QStringList&, const QString& start)> more = {};
        Takes takes = Takes::Nothing;
    };
    // Names that people know from a shell, each for words of ours. They are put in before
    // anything else reads a line, and never hide a word of Ray's.
    struct Alias { QString name, words, alone; }; // alone: what follows if nobody says more
    static const std::vector<Alias>& aliases();
    static void unalias(QStringList& all);
    static QString helpOf(const Word& word);  // with its other names
    std::vector<Word> words;
    const Word* find(const QString& name) const;
    State state;
    // What undo takes back: another state, or what somebody did with a mapping.
    struct Past { State state; std::optional<MappingEdits::Step> mapping = {}; };
    std::vector<Past> before;
    // How everybody looks at it. It changes nothing, so undo leaves it alone.
    Filter filter;
    QStringList passing; // the bodies that the filter lets through
    double from = 0;     // columns of the figure before the ones that show
    QString look(const std::function<void()>& other, QString& said); // change it, and tell what is new
    void letThrough();
    QString table(const State& of, const QString& at) const;
    QStringList allProperties() const;
    std::vector<Body> bodies;
    QJsonArray about;                      // lines of the data that speak of the whole system
    QMap<QString, QMap<QString, QJsonObject>> first; // by seed: the bodies before anybody stated anything
    Neighborhood neighborhood, catalogue;
    struct SearchPage {
        QString revision, center;
        QStringList arguments;
        int offset = 0;
    };
    std::optional<SearchPage> nextPage;
    QString findNearby(QStringList arguments, QString& said);
    QString inspectSite(const QStringList& words, const QJsonObject& clock, QString& said);
    QString hostState(const QString& id, State& target) const;
    QString visitNeighbor(const QStringList& words, QString& said);
    void centerNeighborhood();
    std::optional<quint64> signsOf;        // the seed that they belong to
    QString plates;
    bool canCross = false;
    QString toldFile; // the scene hour can change without changing the body
    QString told;  // the body that Ray shows, as everybody has heard
    // The live scene can belong to a different system from the one being browsed.
    struct Departure {
        State origin;
        Scene scene;
        QString body, place;
        bool matches(const State& other) const {
            return origin.seed == other.seed && origin.file == other.file && origin.stated == other.stated &&
                   origin.nearby == other.nearby && origin.frame == other.frame && origin.catalogue == other.catalogue;
        }
    };
    std::optional<Departure> departure;
    Scene world;   // of the body that Ray can show
    std::optional<Scene> resolvingPreview;
    // Only explicit visits opt into live updates. Saved cameras and named
    // scenes remain pinned, even if a newer prediction becomes available.
    struct SurveyVisit {
        QString source, target, request;
        std::optional<Scene> prepared;
    } surveyVisit;
    std::optional<Scene> upgrading;
    QString place; // the last one that somebody went to
    Ray::Goal goal() const; // that place in the scene
    QMap<QString, QStringList> been; // by seed and body: the spots that somebody went to, the last one first
    Mappings mappings; // also those that are not saved
    MappingEdits edits;
    Mappings savedMappings;
    QJsonObject spectralProfile;
    void publishMapping();
    void choose(const QString& mapping);
    void findMappings();
    QStringList explained; // what was said about it
    QStringList news;      // for people, once a command is done
    void explain();        // what is new about it
    struct Export { QString file, png, body, label; bool published = false; };
    QString prepareExport(const QStringList& words, Export& output) const;
    QString exportResult(const Export& output, QString& said);
    QString exportNow(const QStringList& words, QString& said);
    struct Visit { QString body, to; bool spot, fly; Scene scene; };
    QString prepareVisit(const QStringList& words, Visit& visit) const;
    QString travel(const Visit& visit, QString& said);
    void adoptData(Line& source);
    void applySystem(Line& staged, bool undo, bool moreEdits);
    bool switchSystem(const State& next);
    std::optional<Scene> deferredScene;
    void follow(Scene next);
    void follow();         // Ray shows the world as it is now
    void findPlates();
    QMap<QString, QStringList> properties; // by kind
    QStringList history, waiting; // waiting: the words of a command that lacks something
    QString question, last;
    Ask asked;

    const Body* body(const QString& id) const;
    QStringList ids() const;
    QStringList near(const QString& of) const; // what circles it, by short names
    QStringList idsFromHere() const;      // and then all
    QStringList reachable() const;        // the bodies that Ray can show
    // One lookup for all words, and for Tab. A whole name (p4.m1, p12.water) means the same
    // everywhere. Any other goes from the body one looks at: a value of it, what circles it,
    // a place there. "." is the body itself, ".." what it circles, and / goes on from there.
    QString step(const QString& from, const QString& name) const;
    QString reach(const QString& name) const; // the body, or nothing
    bool has(const QString& id, const QString& property) const;
    bool mapped(const QString& id) const; // it has a map, so why BODY.map has an answer
    QString whole(QStringList& all) const;    // puts the whole names in. A reason, or nothing
    QStringList offers(Takes takes, const QString& start) const;
    QStringList names() const;            // of all commands, those of Ray too
    QMap<QString, QString> kept() const;  // the files in systems, by a short name
    std::vector<QJsonObject> values() const;
    // Lists (lists.cpp). offered: the names of a kind, for the list and for Tab alike.
    static const std::vector<std::pair<QString, QString>>& lists(); // each with what it is
    QStringList offered(const QString& what, const QString& at = {}) const;
    QStringList listsHere() const;        // those first that have something here
    QString list(const QString& of, QString& said);
    std::vector<std::pair<QString, QString>> kinds() const; // find.cpp: names for conditions
    QStringList pinTargets() const;
    QString configurePin(const QStringList&, QString&, bool& published);
    QString findBodies(QStringList asked, QString& said);
    QString around(const QString& id, QString& said);
    QString allValues(const QString& id, QString& said);
    QString walkBody(const QString& name, const QString& property, QString& said);
    QString tree(const QString& id, bool all, QString& said);
    QString search(const QString& text, QString& said);
    static bool major(const Body& body); // has a line of its own in a tree
    // Rows as the answer. A click on one sends the command of the same place in clicks.
    void rowsAre(const QString& summary, const QStringList& columns, const std::vector<QStringList>& rows, const QStringList& clicks, int first, QString& said);
    void focusOn(const QString& id);
    QString focus(const QString& id, QString& said);
    void publishChanges(const QJsonObject& was, bool switchHost = false);
    QString change(const State& next, QString& said, bool describe = true); // works it out, and keeps it if that went well
    Ran make(const State& of, const QStringList& more = {}) const;
    static QString read(State& to, const QString& file);
    static QStringList split(const QString& text);
    static QString text(const Body& of, const QString& property, bool withOrigin = true);
    QString now(const QString& id, const QString& property) const;
    // What one asks for first, where these bodies have another value than before.
    QStringList differences(const std::vector<Body>& old, const QStringList& of, const QString& without = {}) const;
    QStringList causes(const QString& id, const QString& property) const;
    QJsonObject json() const;
    void ask(const Ask& next);
    // typed: what somebody wrote, unless it answered a question. trouble: why it cannot be done.
    bool finish(const QStringList& all, const QString& from, const QString& pane, const QString& typed, const QString& trouble,
                const std::function<QString(QString&)>& prepared = {});
    Entries entries;
    Answer answer; // of the command that runs
    bool runs = false;
    QStringList asides;
    QString outline() const; // the system in a few words
    QString help(const QStringList& about) const;
};
