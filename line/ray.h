#pragma once
#include "ray_words.h"
#include "session_clock.h"
#include "focus_frame.h"
#include "surface_datum.h"
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QProcess>
#include <QStringList>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// A program with a window, started by this one. What it prints goes to `heard`,
// or to the terminal. If this program is killed, it goes too.
std::unique_ptr<QProcess> child(std::function<void(const QString&)> heard, std::function<void(const QString&)> ended);
void end(QProcess& process);

class Settings;

// Ray as a program to talk to. Everything that is known about it stands in
// ray.cpp: how one asks for its words, and how a command is written for it.
class Ray {
    friend class Passage;
    friend class Observer;
    const Settings& preferences;
    std::function<bool(const QJsonObject&,bool)> checkpoint;
    std::function<void()> restored;
    std::function<void(const QJsonObject&)> coasted;
  public:
    // Where to go in a scene: to one of its places, or to a spot of its planet. Then `name` is a place near it with the right lens.
    struct Goal {
        struct Spot {
            QString planet; // as its addresses begin
            double latitude = 0, longitude = 0, heading = 0, pitch = 0; // degrees
            std::optional<double> height; // meters above the zero level of the planet, or nothing for on the ground
        };
        QString name;
        std::optional<Spot> spot = {};
    };
    static QString program, scenes; // scenes: the folder with its own ones, for Tab
    std::function<void(const QString&)> printed;                          // any line of its output
    std::function<void(const QString&)> said;                             // what somebody at the line wants to know: an answer, or that it ended
    std::function<void(const QString&)> refused;                          // a command
    std::function<void(bool)> runs;                                       // it has started or ended
    std::function<void(const QJsonObject&)> loads;                        // it begins to load a scene, or that is over

    QString endpoint, profile;
    std::function<void(const QString&)> picked;
    std::function<bool(const QJsonObject&)> sampled;
    std::function<void(const QString&)> acknowledged;
    std::function<void(const QJsonObject&)> epochReply;
    qint64 sceneSerial = 0; // from a checked observer packet for this load
    static QString previewScope(bool pair) { return pair ? "directional-light-preview" : "primary-light-preview"; }
    bool canPreview(bool pair) const;
    bool canRotate() const;
    bool canUpdateSheet() const { return sheetEpoch; }
    bool rotateFocus(qint64 ticket, SessionClock before, const FocusFrame& frame, const QJsonObject& update);
    bool confirmFocus(const QJsonObject& view, SessionClock after, const FocusFrame& frame);
    QString resolveFocus(const FocusFrame& current, const QString& file, SessionClock clock, FocusFrame destination);
    bool previewLights(qint64 id, SessionClock before, SessionClock after, const QJsonObject& binding);
    bool confirmSun(const QJsonObject& view, SessionClock target, const SurfaceDatum& datum);
    QString checkFocus(const FocusFrame& current, const QString& file = {}, SessionClock clock = {}, FocusFrame destination = {}, bool requireLight = false,
                       FocusFrame::Mode mode = FocusFrame::Mode::Focus);
    void highlight(const QString& id);
    explicit Ray(const Settings& preferences) : preferences(preferences) {}
    ~Ray();
    bool running() const { return process && process->state() != QProcess::NotRunning; }
    bool transferring() const { return transfer != Transfer::Idle; }
    bool requestFrame(const QString& file);
    // Both start it if it does not run, and return a reason or nothing.
    QString run(const QString& typed);
    QString go(const Goal& to);
    QString fly(const Goal::Spot& destination);
    // A scene file that somebody else wrote, and where in it. With `stay`
    // the camera comes back to where it was, if Ray can say where that is.
    // While Ray loads, only the last of several counts.
    bool upgrade(const QString& file, SurfaceDatum current, SurfaceDatum destination, const QJsonObject& pose);
    void show(const QString& file, const Goal& to, bool stay, SessionClock clock = {}, SurfaceDatum datum = {});
    bool shows(const QString& file) const { return running() && !file.isEmpty() && (next.file.isEmpty() ? scene : next.file) == file; }
    // An edit can retry a rejected refresh on the same ground. It cannot
    // treat that rejected scene as a destination for travel.
    bool follows(const QString& file) const { return shows(file) || (running() && !file.isEmpty() && retry == file); }
    // Nothing, or what it loads and for how many milliseconds: {"of": "p12", "for": 4000}. At the end
    // {"of": "p12", "done": "shows"}, or "refused", or in what way it ended. Several in a row are one.
    QJsonObject loading() const;
    void leave(); // end it, without a word
    void applySetting(const QString& name, bool asked = false);
    // What Ray cannot do at all yet.
    static QString lacks(const QString& setting, const QString& value);

    // What the scenes of this program can hold. It says so itself, and an older one does not know the question.
    QString forms(const QString& program);
    // Compatibility with earlier versions of looks that only accept --can.
    static QStringList legacyForms(const QString& forms);
    // Whether one can walk and fly there from the start. Such a Ray has to be told, since a program steers it.
    static bool walks(const QString& program);
    // Its words, which Ray itself lists, also while it does not run.
    static bool knows(const QString& word);
    static QStringList words(); // that can be typed
    static QString help(const QString& about = {});
    static QString silent(); // a sentence more if it does not say them
    static QStringList scenesHere(); // by the names that scene takes
    static std::pair<std::string, std::vector<std::string>> complete(const std::string& typed);

  private:
    std::optional<bool> walking;
    std::atomic_bool launchViewpoint{false}, launchRestore{false}; // forms can be read on the provider worker
    QString retry;
    QString scene, was;     // was: the one that shows while another one loads by name
    QString trouble, last;  // the last error that it printed, and the last line before its scene came
    bool stays = false;     // it has refused the scene, and shows the one before
    struct Receipt { QString file; SessionClock clock; };
    QList<Receipt> unanswered; // scene requests in probe order
    SessionClock requested, active;
    std::atomic_bool pairedEpoch{false}, focusEpoch{false}, sheetEpoch{false}, skyEpoch{false}, sphereEpoch{false};
    QJsonObject focusView; // latest confirmed camera for a rotation, never an unsolicited live pose
    struct LightRequest { qint64 request; double seconds; QString scope; QJsonArray sky, spheres; };
    std::optional<LightRequest> pendingSun;
    QElapsedTimer since;    // it loads
    void begin(const QString& file, SessionClock clock = {});
    void finish(const QString& how);
    std::unique_ptr<QProcess> process;
    bool ready = false; // its scene shows, so it does what one asks
    struct Next { QString file; Goal to; bool stay = false; SessionClock clock; SurfaceDatum datum; } next; // waits until Ray has loaded, or has said where the camera is
    // A replacement must be accepted before sending it the previous camera.
    enum class Transfer { Idle, Sampling, Opening, Restoring, Confirmed, Checking };
    Transfer transfer = Transfer::Idle;
    struct FocusCheck { FocusFrame current, destination; qint64 serial; bool requireLight = false;
                        FocusFrame::Mode mode = FocusFrame::Mode::Focus; };
    std::optional<FocusCheck> focusCheck;
    struct Upgrade { SurfaceDatum current; QJsonObject pose; };
    std::optional<Upgrade> upgradeCheck;
    void requestView(Transfer step);
    quint64 captureId = 0;
    QByteArray camera;
    QJsonArray barrier;
    static bool validCamera(const QJsonObject& camera);
    void sampledView(QJsonObject view);
    void restore(const QByteArray& view);
    void open(bool orbitalJump = false);
    // Legacy renderers without goto ADDRESS [LANDING] report the ground
    // through a series of probes from below the reference surface.
    struct Landing { Goal::Spot at; double probe = 0, rough = 0; std::optional<double> surface = {}; bool sea = false; };
    std::optional<Landing> landing;
    int probing = 0; // questions about the ground that have no answer yet
    void arrive(const Goal& to);
    void feel(double height); // for the ground
    void land();
    bool felt(const QString& text); // whether this line of Ray belongs to it
    void write(const QStringList& words);
    void probe(bool settings = true);
    // How far Ray has understood the exposure. One without the three modes gets it in the
    // older words, which know only whether it adapts.
    enum { Nothing, Modes, Older } said_ = Nothing;
    bool aloud = false;
    bool exposed(const QString& text); // whether this line of Ray answers it
    void tell(const QJsonArray& command);
    QElapsedTimer asked; // since the last command that can have an answer
    void hear(const QString& text);
    void start(const QByteArray& restoredCamera = {}, FocusFrame restoredFrame = {}, const QString& initial = {});
};
