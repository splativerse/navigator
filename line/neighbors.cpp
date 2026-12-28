// Keep the generated sample in its original frame. Changing the current
// system translates a copy, so a round trip never accumulates error.
#include "line.h"
#include <cmath>

// Use identical generation inputs for a catalogue search and a later visit.
QString Line::hostState(const QString& id, State& target) const {
    const auto host = catalogue.hosts.value(id).system;
    if (!signsOf || !host["seed"].isDouble()) return "No system for " + id + " in this neighborhood.";
    const auto properties = host["stated"].toObject();
    if (properties.isEmpty()) return "Missing host properties for " + id;
    target.seed = QString::number(host["seed"].toInteger());
    for (auto it=properties.begin();it!=properties.end();++it)
        target.stated[it.key()] = it.value().toString();
    return {};
}

QString Line::visitNeighbor(const QStringList& w, QString& said) {
    if (w.size() < 2 || w.size() > 4) return "Use near STAR or near home.";
    // A result in command history can outlive the catalogue it came from.
    if (w.size() == 4 && w[3] != "@" + catalogue.revision)
        return "That result belongs to another neighborhood. Repeat the search here.";
    const auto id = w[1];
    State next;
    if (id == "home") next = state.home ? *state.home : state;
    else if (id == state.nearby) next = state;
    else {
        if (auto why = hostState(id, next); !why.isEmpty()) return why;
        next.home = state.home ? state.home : std::make_shared<State>(state);
        next.catalogue = signsOf;
        next.nearby = id;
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
    const auto previous = neighborhood.revision == catalogue.revision
        ? neighborhood.sample["current"].toString() : QString();
    neighborhood = catalogue;
    auto points = catalogue.sample["points"].toArray();
    auto hosts = catalogue.sample["hosts"].toObject();
    // A search can reach a star outside the display subset. Reserve the
    // last ordinary slots for those hosts so every point fits in Spatial.
    auto tail = points.size();
    for (const auto& id : {state.nearby, previous}) {
        const auto host = catalogue.hosts.constFind(id);
        if (host == catalogue.hosts.cend() || hosts.contains(id)) continue;
        while (tail > 0) {
            const auto old = points.at(--tail).toArray().at(0).toString();
            if (old == state.nearby || old == previous) continue;
            hosts.remove(old);
            points.replace(tail, host->point);
            hosts[id] = host->system;
            break;
        }
    }
    neighborhood.sample["hosts"] = hosts;
    neighborhood.sample["points"] = points;
    if (!state.home) return;
    const auto origin = catalogue.hosts.value(state.nearby).point;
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
