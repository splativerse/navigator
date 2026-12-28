#pragma once
#include "nearby.h"
#include "panes.h"
#include <QElapsedTimer>
#include <QHash>
#include <QPointF>
#include <QPolygonF>
#include <array>
#include <cmath>
#include <optional>

#include "spatial_frame.h"

namespace orbits {
// An ellipse with what it goes around in one focus, at the origin, and half of its long axis as
// the unit of length. Where it lies, where the body is and how that leans, the bodies say: the
// generator prints it (system/README.md of splativerse/bodies, "Where the bodies stand"). Here nothing is made up.
struct Path {
    double eccentricity = 0;
    Vec nearest{1, 0, 0}, ahead{0, 0, -1}; // the ways to its nearest point and onward from there, of length 1
    Vec body{1, 0, 0};                     // where the body stands
    Vec axis{0, 1, 0};                     // around which it turns itself, toward its north
    bool known = true;                     // without it nobody knows where the body stands
    Vec at(double turn) const { return nearest * (std::cos(turn) - eccentricity) + ahead * (std::sqrt(1 - eccentricity * eccentricity) * std::sin(turn)); }
};
Path pathOf(const QJsonObject& body); // as the data have it
std::vector<Vec> around(const Vec& axis, double radius, double up, int pieces = 48); // a circle of latitude, or a ring, from the middle of the body

struct Side { const char* name; double yaw, pitch; };
extern const std::array<Side, 7> sides;
} // namespace orbits

// The orbits of the system in three dimensions, to spin and to travel in. The
// pointer brings up a card with what one asks for first, a click keeps it and
// offers the places to go to. Each is a word of the line, and the view goes to
// wherever the line is.
class OrbitsPane : public QWidget {
  public:
    OrbitsPane(Link& link, const Look& look);
    std::function<void(QMenu&)> more;
    std::function<void(const QString&)> send; // a line. As long as nobody says otherwise, to the command line
    void front(bool is);
    void focusScope(int level);
    std::function<void(int)> scopeChanged;
    void active(bool is) { awake = is, update(); } // only the pane that gets the keys has its accent

  private:
    struct Body {
        QString id, parent, kind;
        double radius = 1, even = 0, truly = 0; // the size of its orbit in both scales, 1 for the outermost of the star
        double au = 0;
        QJsonObject data;
        orbits::Path path;
        bool air = false;
    };
    // Countless bodies around a star. Some dots stand for them, each on a path of its own.
    struct Belt {
        struct Dot { orbits::Vec way; double even, truly; }; // unit direction and distance in each scale
        QString id, parent, kind;
        double from = 0, to = 0; // au
        QJsonObject data;
        std::vector<Dot> dots;
        std::vector<QPointF> drawn; // where they were in the last picture
        QJsonObject evidence{}; // supplied member identity and epoch for the link
    };
  public:
    enum Step { Alone, Main, All, Cloud, Bounds }; // how much of a body shows: itself with its rings, the main group of what circles it, all of that, or up to the end of a belt
    struct State {
        orbits::View view;
        orbits::Vec away{};
        double mix = 0;
        bool centred = true; // only an explicit pan or release detaches the view
        double radiusPc = 0; // zero follows half the field width
    };
    struct Camera {
        State state;
        QString at, stand, cloud;
        Step shows;
        bool fitted;
        int level;
        orbits::Plane plane;
    };
    std::optional<Camera> camera() const;
    void restore(const Camera& camera);
    Nearby nearby;
    void openFramed(const QString& id);
    void highlight(const QString& id) { held = id; under.clear(); update(); }
    std::function<void(const QString&)> selected;

  private:
    void pick(const QString& id) {
        highlight(id);
        if (selected) selected(id);
    }
    struct Sign { QString name, far, kind; orbits::Vec way; bool made; QString target; double parsecs = 0; };
    struct SignHit { QPolygonF area; QString id; bool peer; };
    std::vector<SignHit> signHits;
    const SignHit* signAt(QPointF p) const;
    void chooseSign(SignHit sign, bool open);
    struct Spot { QString id, word, line; QPointF middle; double size = 0; QRectF box; std::function<void(QWidget*, QPoint)> local = {}; }; // line: what a click sends
    Link& link;
    const Look& look;
    QTimer soon, moving;
    bool seen = false, fresh = true; // fresh: another system, or none so far
    std::vector<Body> bodies;
    QHash<QString, size_t> index;
    struct Ring { double from, to; QString kind; }; // in radii of the Earth
    QHash<QString, std::vector<Ring>> rings;        // by the body they lie around
    std::vector<Belt> belts;
    QString cloud;   // the belt that the view shows
    double most = 1; // au for a length of 1 in the true scale
    QHash<QString, std::vector<std::pair<double, double>>> steps; // au and the even size, for what circles a body
    // The view stands at a body, and `away` from it once somebody has moved it.
    // That is the one where the line is, until somebody zooms to another. mix: 0 for even orbits, 1 for the true scale.
    QString at, stand, frameOnOpen;
    State now, from, to;
    bool fitted = true; // as `fit` says, until somebody zooms or moves it
    Step shows = Main;
    QElapsedTimer clock;
    int lasts = 300;
    std::vector<Spot> spots;
    std::optional<QPointF> pressed, last;
    bool dragging = false, awake = true;
    QString under, held, told; // the body below the mouse, and the one whose card stays
    QElapsedTimer closing;     // of the reticle

    std::optional<int> requestedLevel;
    int lastLevel = 12;
    struct Neighbor { QString id; orbits::Vec position; bool signedHost; };
    std::vector<Neighbor> stars;
    double metresAcross() const;
    void reportScope();
    orbits::Plane plane;
    struct Grid {
        orbits::Vec origin, middle;
        double cell, extent;
        std::vector<std::pair<QString, double>> heights;
        bool contains(orbits::Vec p) const;
    } grid{};
    void drawPlaneTools(QPainter& g);
    void markPlane(QPointF at);
    double radiusMetres() const;
    std::vector<size_t> bodyOrder; // parent followed by its children in orbit order
    int firstBody = 0, visibleBodies = 0;
    int bookmarkHeight() const;
    void scrollBodies(int by);
    void drawBookmarks(QPainter& g);
    void controls(QPainter& g);
    QJsonArray reportedPlaces() const;
    void outerView(QPainter& g, double span);
    void read();   // the bodies, from what the line says
    void readMembers(Belt& belt) const;
    const Belt* beltAt(const QString& id) const;
    std::vector<std::pair<double, double>> sizesOf(const QString& id, double mix) const; // of the orbits and belts around a body, and the farthest point of each
    void follow(); // the line is somewhere, or knows something new
    double sizeOf(const Body& b, double mix) const;
    orbits::Vec placeOf(const QString& id, double mix) const;
    double lengthOf(const QString& parent, double au, double mix) const; // a distance from a body, as orbits of that size are drawn
    double ownSize(const Body& b, double mix) const; // the radius of the body itself, as orbits close to it are drawn
    double reachOf(const QString& id, double mix, bool all) const;       // of the orbits around it, or of the main group of them
    double postsAt(const QString& id, double mix) const;                 // how far from a body the signs stand: just outside of the main group
    std::vector<Sign> signsOf(const QString& id) const;
    QJsonArray drawSigns(QPainter& g, const std::vector<Sign>& signs); // and what it drew, for the test
    void drawReturn(QPainter& g, QJsonArray& posts, bool outer);
    mutable QHash<QString, bool> turned; // the signs whose words run against the arrow
    double extents(const State& s) const;                                // the scale that shows the whole system
    double scaleFor(double reach, double pitch, bool ball = false) const;
    int strip() const { return 14 + int(std::lround(48 * letters::unit(look.small, look.scale))); } // for the words at the top
    int foot() const { return bookmarkHeight() + 8 + int(std::lround(17 * letters::unit(look.small, look.scale))); }   // and for the line below
    double fit(const State& s, const QString& id, Step step) const; // the scale that shows so much of a body
    void visit(const QString& id, Step step = Main);
    QString inView(const Spot* spot) const; // the body that one means: below the pointer, or nearest to the middle of a moved view
    void stepOut(const QString& body);
    void glide(const State& there, int milliseconds);
    void step();
    void act(const QString& word);
    const Spot* hit(QPointF p) const;
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override; // Esc closes the card
    void wheelEvent(QWheelEvent*) override;
    void leaveEvent(QEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
};
