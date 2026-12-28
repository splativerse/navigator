// What `find` answers: bodies from many seeds that hold all conditions, or how many of
// each kind there are. The generator looks through them (find.cpp in latentverse).
#include "line.h"
#include <QFile>
#include <QJsonDocument>
#include <QLocale>
#include <QRegularExpression>
#include <QThread>
#include <algorithm>
#include <cmath>

namespace {
QString many(double n) { return QLocale(QLocale::English, QLocale::UnitedStates).toString(n, 'f', 0); }
QString written(const QJsonValue& v) { return v.isDouble() ? QString::number(v.toDouble(), 'g', 3) : v.toString(); }
constexpr int usual = 1000, most = 20000, listed = 200; // systems, and bodies in the list
} // namespace

// Each line of kinds.txt is a name with its conditions.
std::vector<std::pair<QString, QString>> Line::kinds() const {
    std::vector<std::pair<QString, QString>> all;
    QFile file(systems + "/kinds.txt");
    if (systems.isEmpty() || !file.open(QIODevice::ReadOnly)) return all;
    for (const auto& line : QString::fromUtf8(file.readAll()).split('\n'))
        if (const auto text = line.section('#', 0, 0); text.contains(':')) all.push_back({text.section(':', 0, 0).trimmed(), text.section(':', 1).simplified()});
    return all;
}

QString Line::findBodies(QStringList asked, QString& said) {
    if (asked.value(0) == "save" || asked.value(0) == "read") return searchLog.fileCommand(settingsFolder, generatorPath, asked, said, answer);
    if (asked.value(0) == "near") return findNearby(asked.mid(1), said);
    int count = usual;
    bool number = false;
    if (const int n = asked.value(0).toInt(&number); number) {
        if (n < 1 || n > most) return "find looks through 1 to " + many(most) + " systems.";
        count = n, asked.removeFirst();
    }
    const auto known = kinds();
    const bool all = asked == QStringList{"kinds"};
    if (asked.isEmpty() || (all && known.empty())) return asked.isEmpty() ? "find needs a kind or a condition." : "There are no kinds here.";
    QStringList arguments{"--seeds", QString::number(count), "--most", QString::number(all ? 0 : listed)};
    QString of;
    if (all)
        for (const auto& [name, conditions] : known) arguments << "--find" << name + ": " + conditions;
    else {
        const auto kind = std::find_if(known.begin(), known.end(), [&](const auto& k) { return asked.size() == 1 && k.first == asked[0]; });
        of = kind == known.end() ? QString() : kind->first;
        arguments << "--find" << (kind == known.end() ? asked.join(' ') : kind->second);
    }
    const auto ran = generate(arguments, {});
    if (ran.code) return QString::fromUtf8(ran.error).trimmed() + ".";
    std::vector<QStringList> rows;
    QStringList clicks, columns;
    QJsonObject counts;
    QJsonArray hits, totals;
    const auto systems_ = count == 1 ? QString("1 system") : many(count) + " systems";
    for (const auto& line : ran.out.split('\n')) {
        const auto o = QJsonDocument::fromJson(line).object();
        if (o.contains("query")) {
            counts = o;
            if (counts["looked"].toInt() != count || counts["bodies"].toInt(-1) < 0) return "Incomplete system search.";
            totals << counts;
            if (all) rows.push_back({o["query"].toString(), many(o["bodies"].toDouble()), many(o["systems"].toDouble()), o["conditions"].toString()}), clicks << "find " + (count == usual ? QString() : QString::number(count) + " ") + o["query"].toString();
        } else if (o.contains("found")) {
            if (hits.size() >= listed || o["id"].toString().isEmpty() || !o["seed"].isDouble()) return "Invalid system search result.";
            auto hit = o;
            hit["frame"] = o["id"];
            hits << hit;
            const auto values = o["values"].toObject();
            if (columns.isEmpty()) {
                columns = {"seed", "body", "kind"};
                // What was asked for comes first, then what is always told.
                for (const auto& word : (of.isEmpty() ? asked : split(known[size_t(std::find_if(known.begin(), known.end(), [&](const auto& k) { return k.first == of; }) - known.begin())].second)) + QStringList{"mass", "light"})
                    if (const auto name = word.section(QRegularExpression("[!=<>]"), 0, 0); name != "class" && name != "kind" && !columns.contains(name)) columns << name;
            }
            const auto id = o["id"].toString(), seed = QString::number(o["seed"].toVariant().toULongLong()), kind = o["kind"].toString(), is = values["class"].toString();
            QStringList row{seed, id, kind == "star" ? "star of class " + is : is.isEmpty() || kind == "ring" ? kind : is + " " + kind};
            for (const auto& name : columns.mid(3)) row << written(values[name]);
            rows.push_back(row), clicks << "seed " + seed + " " + id;
        }
    }
    if (totals.size() != (all ? int(known.size()) : 1) ||
        hits.size() != (all ? 0 : std::min(listed, counts["bodies"].toInt()))) return "Incomplete system search.";
    QJsonObject search{{"scope","seeds"}, {"firstSeed",1}, {"lastSeed",count}, {"examined",count},
                       {"queries",totals}, {"results",hits}, {"truncated",!all && counts["bodies"].toInt() > listed}};
    if (all) {
        rowsAre(many(double(known.size())) + " kinds in " + systems_, {"kind", "bodies", "systems", "conditions"}, rows, clicks, int(rows.size()), said);
        answer.details["search"] = search;
        return {};
    }
    const double bodies_ = counts["bodies"].toDouble();
    const auto name = of.isEmpty() ? QString() : " of the kind " + of;
    rowsAre(bodies_ ? many(bodies_) + (bodies_ == 1 ? " body" : " bodies") + name + " in " + many(counts["systems"].toDouble()) + " of " + systems_ + (bodies_ > listed ? ", the first " + many(listed) + " in the list" : "") : "No body" + name + " in " + systems_ + ".", columns, rows, clicks, 12, said);
    search["matches"] = counts["bodies"];
    search["conditions"] = counts["conditions"];
    answer.details["search"] = search;
    return {};
}

// Search the source catalogue independently of the view's zoom and sample.
// Keep one bounded page in flight. The worker publishes its continuation
// only on success, so cancellation can safely retry the same page.
QString Line::findNearby(QStringList args, QString& said) {
    if (!signsOf || catalogue.revision.isEmpty()) return "No stellar neighborhood is available here.";
    const auto center = state.home ? state.nearby : QString("home");
    int begin = 0;
    if (args == QStringList{"more"}) {
        if (!nextPage) return "No more nearby results. Start with find near 5 16.";
        if (nextPage->revision != catalogue.revision || nextPage->center != center)
            return "The search center or neighborhood changed. Start a new search.";
        args = nextPage->arguments;
        begin = nextPage->offset;
    }
    const double radius = args.value(0).toDouble();
    const int limit = args.value(1).toInt();
    if (!(radius > 0 && radius <= Neighborhood::maxPc) || limit < 1 || limit > Neighborhood::maxHosts)
        return QString("Use find near PC HOSTS [conditions] with a positive radius up to %1 parsecs and 1 to %2 hosts.")
            .arg(Neighborhood::maxPc).arg(Neighborhood::maxHosts);

    auto conditions = args.mid(2);
    if (conditions.size() == 1)
        for (const auto& [name, query] : kinds())
            if (conditions[0] == name) { conditions = split(query); break; }
    const auto predicate = conditions.join(' ');
    QString stellarClass;
    bool hostsOnly = true;
    const QRegularExpression classTest("^star\\.class=([A-Za-z])$");
    for (const auto& word : conditions) {
        if (const auto m = classTest.match(word); m.hasMatch()) {
            if (!stellarClass.isEmpty() && stellarClass != m.captured(1).toUpper())
                return "Choose one stellar class per search.";
            stellarClass = m.captured(1).toUpper();
        }
        else if (word != "kind=star") hostsOnly = false;
    }
    // Ask the provider to parse the predicate even if the radius is empty.
    // --rules exits before system generation. An unsupported property is
    // different from a successful search with no matches.
    if (!conditions.isEmpty()) {
        const auto check = generate({"--find", predicate, "--rules"}, {});
        if (check.code) return QString::fromUtf8(check.error).trimmed() + ".";
    }

    struct Candidate { double pc; QString id; };
    std::vector<Candidate> candidates;
    const auto origin = catalogue.hosts.value(center);
    if (state.home && origin.point.size() != 4) return "The search center is missing from the catalogue.";
    for (auto it = catalogue.hosts.cbegin(); it != catalogue.hosts.cend(); ++it) {
        if (it.key() == center) continue;
        const auto& p = it->point;
        const auto delta = [&](int i) { return p[i].toDouble() - origin.point[i].toDouble(); };
        const double pc = state.home ? std::hypot(delta(1),delta(2),delta(3)) : it->distance;
        if (pc <= radius && (stellarClass.isEmpty() || it->system["class"] == stellarClass))
            candidates.push_back({pc, it.key()});
    }
    std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
        return a.pc < b.pc || (a.pc == b.pc && a.id < b.id);
    });
    const int eligible = int(candidates.size());
    const int end = std::min(eligible, begin + limit);
    QStringList columns{"host","pc","star"};
    if (!hostsOnly) columns << "body" << "kind";
    QStringList fields;
    if (!hostsOnly)
        for (const auto& word : conditions) {
            const auto name = word.section(QRegularExpression("[!=<>]"),0,0);
            if (name != "kind" && name != "star.class" && !fields.contains(name)) fields << name;
        }
    std::vector<QStringList> rows;
    QStringList clicks;
    int matches = 0;
    QJsonArray hits;
    for (int i = begin; i < end; ++i) {
        if (QThread::currentThread()->isInterruptionRequested()) return "Command cancelled.";
        const auto& [pc,id] = candidates[i];
        const auto host = catalogue.hosts.value(id).system;
        State target;
        if (auto why = hostState(id,target); !why.isEmpty()) return why;
        const auto add = [&](const QString& body, const QStringList& values, QJsonObject hit) {
            if (++matches > listed) return;
            hit["frame"] = body;
            hit["host"] = id;
            hit["distancePc"] = pc;
            hit["starClass"] = host["class"];
            hits << hit;
            rows.push_back(QStringList{id,QString::number(pc,'g',6),host["class"].toString()} + values);
            clicks << "near " + id + " " + body + " @" + catalogue.revision;
        };
        if (hostsOnly) {
            add("star", {}, {{"seed",host["seed"]},{"id","star"},{"kind","star"}});
            continue;
        }
        // --find with only a seed scans unrelated systems starting at 1.
        // Use exactly the same host overrides as a subsequent near command.
        const auto ran = make(target, {"--find",predicate,"--most",QString::number(listed)});
        if (ran.code) return id + " · " + QString::fromUtf8(ran.error).trimmed();
        QJsonObject counts;
        int received = 0;
        for (const auto& line : ran.out.split('\n')) {
            const auto o = QJsonDocument::fromJson(line).object();
            if (o.contains("query")) counts = o;
            if (!o.contains("found")) continue;
            if (o["seed"] != host["seed"]) return "Mismatched system for " + id;
            const auto body = o["id"].toString();
            QStringList row{body,o["kind"].toString()};
            for (const auto& name : fields) row << written(o["values"].toObject()[name]);
            add(body, row, o);
            ++received;
        }
        if (counts["looked"].toInt() != 1) return "Expected a single generated system for " + id;
        if (received != std::min(listed, counts["bodies"].toInt(-1))) return "Incomplete search for " + id;
        matches += std::max(0, counts["bodies"].toInt() - listed);
    }
    const bool completeVolume = origin.distance + radius <= catalogue.completePc;
    const bool more = end < eligible;
    const auto count = matches == 1 ? QString("1 match") : QString("%1 matches").arg(matches);
    QString summary = QString("%1 on this page within %2 pc of %3. Checked %4 of %5 hosts so far.")
        .arg(count).arg(radius).arg(center).arg(end).arg(eligible);
    if (!completeVolume) summary += " Magnitude-limited catalogue.";
    if (matches > listed) summary += QString(" Showing the first %1.").arg(listed);
    if (more) summary += " Continue with find near more.";
    rowsAre(summary, columns + fields, rows, clicks, 12, said);
    answer.details["search"] = QJsonObject{
        {"scope","nearby"}, {"results",hits},
        {"catalogue",QString::number(*signsOf)}, {"revision",catalogue.revision}, {"center",center},
        {"radiusPc",radius}, {"completeVolume",completeVolume}, {"conditions",predicate},
        {"hostLimit",limit}, {"eligible",eligible}, {"offset",begin}, {"examined",end-begin},
        {"generated",hostsOnly ? 0 : end-begin}, {"matches",matches}, {"truncated",matches>listed}, {"more",more}};
    if (more) nextPage = SearchPage{catalogue.revision,center,args.mid(0,2)+conditions,end};
    else nextPage.reset();
    return {};
}
