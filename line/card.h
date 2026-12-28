#pragma once
#include "panes.h"
#include <QPainter>
#include <QRectF>
#include <QString>
#include <vector>

// A small card with what one asks for first about a body, and with the places
// to go to. The figure and the orbits show the same one.
namespace card {
constexpr double kilometers = 149597870.7; // in an au
// Numbers as in the figure (figure/bodies.py).
QString digits(double v);
QString rounded(double v);   // without digits that it does not need
QString distance(double au); // in km, if that is nearer

struct Way {
    QString name, line;
    QRectF box;
    std::function<void(QWidget*, QPoint)> local = {}; // view-only action
    bool submenu = false;
};
struct Drawn { QRectF box; std::vector<Way> ways; };
// Only a destination sends a travel command.
void fillTravel(QMenu& menu, Link& link, const QString& id);
bool partialSea(const Link& link, const QString& id);
std::vector<Way> inspections(const Link& link, const QString& id, const QString& spot);
std::vector<Way> destinations(const Link& link, const QString& id, const QString& spot = {});
// With a place that somebody clicked, `surface` and `orbit` go there.
std::vector<Way> waysOf(Link& link, const QString& id, Link::View from, const QString& spot = {});
// Beside a body that is drawn `at` a place and `size` large, inside of `room`, or below it if the room begins there.
Drawn draw(QPainter& g, const Look& look, const QColor& accent, const QJsonObject& body, QPointF at, double size, const QRectF& room, std::vector<Way> ways = {}, const std::vector<std::pair<QString, QString>>& more = {}, const QImage& portrait = {}); // more: rows about the place that was clicked
} // namespace card
