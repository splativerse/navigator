// Keep the generated sample in its original frame. Changing the current
// system translates a copy, so a round trip never accumulates error.
#include "line.h"
#include <cmath>

QString Line::visitNeighbor(const QStringList& w, QString& said) {
    const auto hosts = catalogue.sample["hosts"].toObject();
    if (w.size() < 2 || w.size() > 3) return "Use near STAR or near home.";
    const auto id = w[1];
    State next;
    if (id == "home") next = state.home ? *state.home : state;
    else if (id == state.nearby) next = state;
    else {
        const auto host = hosts[id].toObject();
        if (!signsOf || !host["seed"].isDouble()) return "No system for " + id + " in this neighborhood.";
        next.home = state.home ? state.home : std::make_shared<State>(state);
        next.catalogue = signsOf;
        next.nearby = id;
        next.seed = QString::number(host["seed"].toInteger());
        const auto properties = host["stated"].toObject();
        if (properties.isEmpty()) return "Missing host properties for " + id;
        for (auto it=properties.begin();it!=properties.end();++it)
            next.stated[it.key()] = it.value().toString();
        next.frame = state.frame;
        if (!state.home) {
            const auto& star = bodies.front().data;
            next.frame = {{"seed",qint64(*signsOf)},{"homeTemperature",star["temperature"].toObject()["value"]},
                          {"homeLight",star["luminosity"].toObject()["value"]}};
        }
        next.frame["host"] = id;
    }
    next.sort = state.sort;
    next.at = w.value(2,"star");
    return change(next,said);
}

void Line::centerNeighborhood() {
    neighborhood = catalogue;
    if (!state.home) return;
    const auto points = catalogue.sample["points"].toArray();
    QJsonArray origin;
    for (const auto& point : points)
        if (point.toArray().at(0) == state.nearby) origin = point.toArray();
    if (origin.size() != 4) return;
    QJsonArray centered;
    for (const auto& item : points) {
        auto p = item.toArray();
        if (p[0] == state.nearby) p = QJsonArray{"home",0.,0.,0.};
        for (int i=1;i<=3;++i) p[i] = p[i].toDouble()-origin[i].toDouble();
        centered.append(p);
    }
    neighborhood.sample["points"] = centered;
    neighborhood.sample["current"] = state.nearby;
    // Retain directional signposts in the translated frame.
    QJsonArray signs;
    for (const auto& item : catalogue.signs) {
        auto sign = item.toObject();
        if (sign["id"] == state.nearby) continue;
        auto v = sign["toward"].toArray();
        double d = 0;
        for (int i=0;i<3;++i) {
            const double x = v[i].toDouble()*sign["distance"].toDouble()-origin[i+1].toDouble();
            v[i] = x;
            d += x*x;
        }
        if (d == 0) continue;
        for (int i=0;i<3;++i) v[i] = v[i].toDouble()/std::sqrt(d);
        sign["toward"] = v;
        sign["distance"] = std::sqrt(d);
        signs.append(sign);
    }
    neighborhood.signs = signs;
}
