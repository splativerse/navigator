#include "line.h"
#include "known.h"
#include "value_text.h"
#include "coordinates.h"
#include "terrain_offer.h"
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QTemporaryFile>
#include <QThread>
#include <QJsonDocument>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <utility>

namespace {
QString choices(const QStringList& options) {
    constexpr int most = 12;
    if (options.isEmpty()) return {};
    return " (" + options.mid(0, most).join("  ") + (options.size() > most ? QString("  and %1 more, Tab shows them").arg(options.size() - most) : QString()) + ")";
}
// A whole option, or the only one that begins like this.
QString pick(const QString& text, const QStringList& options) {
    if (options.contains(text)) return text;
    const auto like = options.filter(QRegularExpression("^" + QRegularExpression::escape(text), QRegularExpression::CaseInsensitiveOption));
    return like.size() == 1 ? like[0] : QString();
}
// The folders and systems that a path can go on with, one folder at a time.
QStringList files(const QString& start) {
    const auto folder = start.left(start.lastIndexOf('/') + 1), begun = start.mid(folder.size());
    const auto hidden = begun.startsWith('.') ? QDir::Hidden : QDir::Filters();
    const QDir in(folder.isEmpty() ? "." : folder);
    QStringList all;
    for (const auto& name : in.entryList(QDir::Dirs | QDir::NoDotAndDotDot | hidden, QDir::Name)) all << folder + name + "/";
    for (const auto& name : in.entryList({"*.jsonl"}, QDir::Files | hidden, QDir::Name)) all << folder + name;
    return all;
}
} // namespace

Line::Line() {
    const auto none = [](const QStringList&) { return Ask{}; };
    const auto which = [this](const QStringList& w) { return w.size() < 2 ? Ask{w[0] == "why" ? "why which body?" : w[0] + " which body?", "body", idsFromHere()} : Ask{}; };
    const auto value = [this, which](const QStringList& w) {
        if (const auto first = which(w); !first.question.isEmpty()) return first;
        if (const auto* b = body(w[1]); b && w.size() < 3) return Ask{w[0] + " which value of " + w[1] + "?", "property", properties[b->kind] + (w[0] == "why" && mapped(w[1]) ? QStringList{"map"} : QStringList())};
        return Ask{};
    };
    const auto settingNames = [this](const QStringList& w, const QString&) {
        return w.size() < 2 ? offered("settings") : QStringList();
    };
    const auto setting = [this](const QStringList& w, QString& said) -> QString {
        if (!settings) return "Nothing here keeps settings.";
        if (w.first() != "set" && w.size() != 2) return "Use " + w.first() + " KEY.";
        if (w.size() < 2) {
            for (const auto& k : Settings::known())
                if (!k.quiet) said += k.usage.leftJustified(40) + Settings::holds(k.name, settings->value(k.name)) + "\n";
            said += "Settings file  " + settings->file();
            return {};
        }
        const auto* option = Settings::find(w[1]);
        if (!option || (option->quiet && w.first() != "set")) return "There is no setting " + w[1] + ".";
        if (w.first() == "get") {
            const auto property = settings->property(*option);
            answer.details["property"] = property;
            said = w[1] + " = " + property["value"].toString() + " (" + property["source"].toString() + ")";
            if (!option->rayVariable.isEmpty()) said += " (next Ray launch)";
            return {};
        }
        const auto to = w.first() == "unset" ? QString("none") : w.mid(2).join(' ');
        if (w[1] == "mapping" && to != "none") {
            findMappings();
            if (option->wrong(w.mid(2)).isEmpty() && !mappings.find(to)) return "There is no mapping " + to + ". There are " + mappings.names().join(", ") + ".";
        }
        const auto was = settings->value(w[1]);
        if (const auto why = settings->set(w[1], to == "none" ? QString() : to); !why.isEmpty()) return why;
        const auto is = settings->value(w[1]);
        if (!option->quiet) {
            answer.details["property"] = settings->property(*option);
            said = Settings::text(w[1], is);
            if (!option->rayVariable.isEmpty()) said += " (next Ray launch)";
        }
        if (is == was) return {};
        if (w[1] == "mapping") publishMapping();
        if (keep) keep();
        if (tell) tell({{"changed", "settings"}, {"to", remembered()}});
        if (option->quiet) return {};
        answer.setting = {w[1], was, is};
        if (const auto lacks = Ray::lacks(w[1], is); !lacks.isEmpty()) said += "\n" + lacks;
        if (w[1] == "follow" && is != "on") observe({});
        if (w[1] == "sync" && is == "on") pickBody(controls.selection,false,controls.spot);
        if (ray) ray->applySetting(w[1], true);
        return {};
    };
    words = {
        {"at", "at BODY", "Focus Navigator on a body and show what orbits it. Ray stays in place.", which,
         [this](const QStringList& w, QString& said) {
             if (!body(w[1])) return "There is no body " + w[1] + ". There are " + ids().join(", ") + ".";
             return focus(w[1], said);
         }},
        {"up", "up", "Move up to the parent body.", none,
         [this](const QStringList&, QString& said) -> QString {
             const auto* here = body(state.at);
             if (!here || here->parent.isEmpty()) return state.at + " circles nothing here.";
             return focus(here->parent, said);
         }},
        {"list", "list [WHAT]", "List objects orbiting the current or specified body. You can also list places, systems, settings, mappings, changes, scenes, history or commands.", none,
         [this](const QStringList& w, QString& said) { return list(w.value(1), said); },
         [this](const QStringList& w, const QString& start) { return w.size() > 1 ? QStringList() : start.isEmpty() ? listsHere() : listsHere() + idsFromHere(); }},
        {"tree", "tree [-a] [BODY]", "Show nested orbits. Use -a to list small moons and faint rings individually.", none,
         [this](const QStringList& w, QString& said) -> QString {
             auto rest = w.mid(1);
             const bool all = rest.removeAll("-a") > 0;
             if (rest.size() > 1 || (!rest.isEmpty() && rest[0].startsWith('-'))) return "tree takes -a and one body.";
             return tree(rest.value(0, state.at), all, said);
         },
         [this](const QStringList& w, const QString& start) { return w.size() < 2 ? (start.startsWith('-') ? QStringList{"-a"} : idsFromHere()) : w.size() == 2 && w[1] == "-a" ? idsFromHere() : QStringList(); }},
        {"cache", "cache status|verify|prune|config|get KEY|set KEY VALUE ...|unset KEY|reset [KEY]",
         "Manage storage and terrain generation. Try cache set limit 8GiB reserve 20GiB target 80 ram 6GiB vram 4608MiB. Sizes default to MiB. Target is 1-99 percent.", none,
         [](const QStringList&, QString&) -> QString { return "Cache commands require a session worker."; },
         [](const QStringList& w, const QString&) {
             if (w.size() == 1) return QStringList{"status","verify","prune","config","get","set","unset","reset"};
             if ((w.value(1) == "set" && w.size() % 2 == 0) || (w.size() == 2 && QStringList{"get","unset","reset"}.contains(w[1]))) {
                 QStringList keys{"limit","reserve","target","ram","vram"};
                 for (int i = 2; i < w.size(); i += 2) keys.removeAll(w[i]);
                 return keys;
             }
             return QStringList{};
         }},
        {"tool", "tool [NAME ARGS...]", "List registered diagnostics or run one with the current session. Use help tool NAME for usage.", none,
         [this](const QStringList& w, QString& said) -> QString {
             if (w.size() != 1) return "Tool execution requires a session worker.";
             return tools.list(said, answer);
         },
         [this](const QStringList& w, const QString&) { return w.size() == 1 ? tools.names() : QStringList{}; }},
        {"graph", "graph walk [BODY [PROPERTY] | here [FORM]] | graph ACTION [ID]", "Walk the current system without moving. Try graph walk p3 cloud or graph walk here for placements below Ray. Query the graph host with schema, path ID, resolve ID or inspect ID.PROPERTY. For an atlas, use browse ID or near KIND X Y Z.", none,
         [this](const QStringList& w, QString& said) -> QString {
             const auto action = w.value(1);
             if (action == "walk") {
                 if (w.size() > 4) return "Use graph walk [BODY [PROPERTY]] or graph walk here [FORM].";
                 if (w.value(2) == "here")
                     return walkGround ? walkGround(w.value(3)) : QString("A live Ray session is required.");
                 return walkBody(w.value(2, state.at), w.value(3), said);
             }
             if (!query) return "Start the session through splat to query a graph.";
             const auto axis = [](const QString& part) {
                 static const QRegularExpression number(R"(^(-?[0-9]+:)?-?([0-9]+(\.[0-9]*)?|\.[0-9]+)([eE][+-]?[0-9]+)?$)");
                 return number.match(part).hasMatch();
             };
             if (!(action == "schema" && w.size() == 2) &&
                 !(action == "near" && w.size() == 6 && !w[2].startsWith('-') && axis(w[3]) && axis(w[4]) && axis(w[5])) &&
                 !((action == "path" || action == "resolve" || action == "inspect" || action == "browse") && w.size() == 3 && !w[2].startsWith('-')))
                 return "Use graph walk, graph schema, graph path ID, graph resolve ID, graph inspect ID.PROPERTY, graph browse ID or graph near KIND X Y Z.";
             const auto error = query(w.mid(1));
             if (error.isEmpty()) said = "Reading " + graph["profile"].toString() + ".";
             return error;
         },
         [this](const QStringList& w, const QString&) -> QStringList {
             if (w.size() == 1) return {"walk", "schema", "path", "resolve", "inspect", "browse", "near"};
             if (w.value(1) != "walk") return {};
             if (w.size() == 2) return QStringList{"here"} + idsFromHere();
             if (w.size() == 3)
                 if (const auto* b = body(reach(w[2]))) {
                     QStringList names;
                     for (auto it = b->data.begin(); it != b->data.end(); ++it)
                         if (it.value().toObject().contains("value")) names << it.key();
                     return names;
                 }
             return {};
         }},
        {"grep", "grep TEXT", "Search the current system by name, type or feature. Try grep ice or grep ring. The search ignores filters.",
         [](const QStringList& w) { return w.size() < 2 ? Ask{"grep for what?", "", {}} : Ask{}; },
         [this](const QStringList& w, QString& said) { return search(w.mid(1).join(' '), said); }},
        {"find", "find [SYSTEMS] KIND | CONDITION ... | near PC HOSTS [CONDITION ...] | save NAME | read NAME", "Search seeds starting at 1 (default 1,000). Try find lakes or find kinds for counts. To search around the browsed star, try find near 5 16 kind=planet pressure>0. This checks up to 16 hosts within 5 parsecs. Use find near more for the next page. Save the last completed page with find save NAME. Use find read NAME to inspect a saved table without changing the observer.",
         [this](const QStringList& w) {
             QStringList names{"kinds", "near"};
             for (const auto& k : kinds()) names << k.first;
             bool number = false;
             w.value(1).toInt(&number);
             return w.size() < (number ? 3 : 2) ? Ask{"find what?", "kind", names} : Ask{};
         },
         [this](const QStringList& w, QString& said) { return findBodies(w.mid(1), said); },
         [this](const QStringList& w, const QString& start) {
             if (w.value(1) == "save" || w.value(1) == "read") return QStringList{};
             if (w.value(1) == "near") {
                 if (w.size() == 2) return nextPage ? QStringList{"5", "more"} : QStringList{"5"};
                 if (w.size() == 3) return w[2] == "more" ? QStringList{} : QStringList{"16"};
                 return QStringList{"star.class=", "kind=planet", "kind=moon", "kind=belt"} + Filter::offers(start, allProperties(), values());
             }
             bool number = false;
             w.value(1).toInt(&number);
             QStringList all = Filter::offers(start, allProperties(), values());
             if (w.size() == (number ? 2 : 1)) {
                 all.prepend("kinds");
                 if (!number) all = QStringList{"near", "save", "read"} + all;
                 for (const auto& k : kinds()) all << k.first;
             }
             return all;
         }},
        {"pin", "pin [orbit BODY | clear]", "Show the startup orbit, pin a generated planet or moon, or clear the pin. Saved observers are separate.", none,
         [](const QStringList&, QString&) -> QString { return "Startup pins require a ready session."; },
         [this](const QStringList& w, const QString&) {
             if (w.size() == 1) return QStringList{"orbit","clear"};
             return w.size() == 2 && w[1] == "orbit" ? pinTargets() : QStringList{};
         }},
        {"clock", "clock [set SECONDS | step DELTA | reset | speed RATE | play | pause | frame focus|translating|inertial|world]", "Step from the paused time by +1h, -5m or signed seconds (authored lighting starts at zero). Play at up to ±1000000 simulated seconds per second. Negative rates rewind. With Ray, set an epoch to preview surface lighting or use clock frame focus to follow rotation. With paused steps, translating follows the centre without spin and inertial holds the system pose. Pause to resolve the full scene before survey or travel.",
         [](const QStringList&) { return Ask{}; },
         [this](const QStringList& w, QString& said) -> QString {
             if (w.value(1) == "frame") return setFrame(w,said);
             if (w.value(1) == "speed") {
                 if (w.size() != 3 || !playback.setSpeed(w[2].toDouble()))
                     return "Use clock speed RATE with a nonzero rate between -1000000 and 1000000.";
                 if (clockChanged) clockChanged({});
             } else if (w.size() != 1) return "Wait for system startup to finish before setting the clock.";
             said = clockText();
             return {};
         }, [](const QStringList& w, const QString&) {
             if (w.size() == 2 && w[1] == "frame") return QStringList{"focus","translating","inertial","world"};
             return w.size() == 1 ? QStringList{"set","step","reset","play","pause","speed","frame"} : QStringList{};
         }},
        {"site", "site BODY column [LAT LON | zones] | site BODY LAT LON [within METRES [filter METRES] [landscape]]", "Use column to inspect an atmospheric reference, even without ground. On gas worlds, look for a separate global envelope estimate and jet spacing. Add latitude and longitude to probe the optical depth there. Use column zones to compare ice supply across 19 latitudes at the session clock. Inspect a point without moving Ray. Try site p12 31.5 N 14 W. Add within 100 to sample the center and four points 100 m away. The default terrain filter is 2 m. End a footprint with landscape for terrain exposure and potential drainage. Use survey for the ground below Ray's camera.", which,
         [](const QStringList&, QString&) -> QString { return "Wait for system startup to finish before inspecting a site."; },
         [](const QStringList& w, const QString&) {
             if (w.size() == 2) return QStringList{"column"};
             if (w.size() == 3 && w[2] == "column") return QStringList{"zones"};
             const auto within = w.indexOf("within",2);
             const auto at = Coordinates::read(w.mid(2,within < 0 ? -1 : within-2).join(' '));
             if (!at || at->orbit) return QStringList{};
             if (within < 0) return QStringList{"within "};
             const auto positive = [](double n) { return std::isfinite(n) && n > 0; };
             if (!positive(w.value(within+1).toDouble())) return QStringList{};
             if (w.size() == within+2) return QStringList{"filter ","landscape"};
             if (w.size() == within+4 && w[within+2] == "filter" && positive(w.last().toDouble()))
                 return QStringList{"landscape"};
             return QStringList{};
         }},
        {"go", "go BODY PLACE [fly]", "Move Ray to a place or coordinates. Try go p12 coast or go p12 31.5 N 14 W. Add orbit for a high view or fly for a flight on the current body. Press Esc in Ray to stop.",
         [this](const QStringList& w) {
             if (w.size() < 2) return Ask{"go to which body?", "body", reachable()}; // Tab offers the places here too
             const auto there = offered("places", w[1]);
             return w.size() < 3 && !there.isEmpty() ? Ask{"go where on " + w[1] + "?", "place", there} : Ask{};
         },
         [this](const QStringList& w, QString& said) -> QString {
             if (!ray || !scene) return "Ray is not here.";
             Visit visit;
             if (auto error = prepareVisit(w, visit); !error.isEmpty()) return error;
             return travel(visit, said);
         },
         // What a spot goes on with: the rest of one where somebody was, or above it.
         [this](const QStringList& w, const QString&) {
             QStringList all;
             const auto so = w.mid(2).join(' ');
             if (so.isEmpty()) return all;
             for (const auto& s : offered("places", w[1])) if (s.startsWith(so + " ")) all << s.mid(so.size() + 1);
             if (const auto s = Coordinates::read(so); s && w.size() >= 6) {
                 if (!s->orbit) all << "orbit";
                 if (ray && shown == w[1] && ray->shows(world.file) && Ray::knows("fly-to")) all << "fly";
             }
             return all;
         }},
        {"frame", "frame", "Capture Ray's current view. The session keeps the last four images.", none,
         [this](const QStringList& w, QString&) -> QString {
             if (w.size() != 1) return "frame takes no arguments.";
             return frame ? frame() : QString("No renderer here.");
         }},
        {"snapshot", "snapshot [BODY] [> FILE]", "Add a body diagram to the session history. Use > FILE to save a PNG.", none,
         [this](const QStringList& w, QString& said) { return exportNow(w,said); },
         [this](const QStringList& w, const QString&) { return w.size() < 2 ? idsFromHere() : QStringList(); }},
        {"picture", "picture [BODY]", "Render a view of the body from space. The image appears in the session history when ready.", none,
         [this](const QStringList& w, QString& said) -> QString {
             const auto of = w.value(1, state.at);
             if (!body(of)) return "There is no body " + of + ".";
             if (!paint) return "Nothing here can draw a body.";
             if (const auto why = paint(sceneData(), of); !why.isEmpty()) return why;
             said = "Rendering a picture of " + of + ".";
             return {};
         },
         [this](const QStringList& w, const QString&) { return w.size() < 2 ? idsFromHere() : QStringList(); }},
        {"filter", "filter [CONDITION ...]", "Highlight bodies that match every condition. Try filter class=ice mass>1. Run filter alone to clear it.", none,
         [this](const QStringList& w, QString& said) -> QString {
             Filter next;
             if (const auto why = next.read(w.mid(1), allProperties()); !why.isEmpty()) return why;
             return look([&] { filter = next; }, said);
         },
         [this](const QStringList&, const QString& start) { return Filter::offers(start, allProperties(), values()); }},
        {"pan", "pan COLUMNS", "Scroll the diagram to a column. Use +3 or -3 to move relative to the current position.",
         [this](const QStringList& w) { return w.size() < 2 ? Ask{"pan to which column, now " + QString::number(from) + "?", "", {}} : Ask{}; },
         [this](const QStringList& w, QString& said) -> QString {
             bool number = false;
             const double to = w[1].toDouble(&number);
             if (!number || !std::isfinite(to)) return w[1] + " is no number.";
             const bool on = w[1].startsWith('+') || w[1].startsWith('-');
             return look([&] { from = std::clamp(on ? from + to : to, 0., double(bodies.size())); }, said);
         }},
        {"get", "get KEY", "Read a preference and its source. Try get mode or get cache.limit. Use list settings to discover keys.", none, setting, settingNames},
        {"unset", "unset KEY", "Remove one saved preference and show the effective value. Try unset cache.limit.", none, setting, settingNames},
        {"set", "set [KEY VALUE]", "Save one preference. Try set mode dark or set cache.limit 8GiB. Use get KEY to read it and unset KEY to clear it.",
         [this](const QStringList& w) {
             if (w.size() != 2) return Ask{};
             const auto* k = Settings::find(w[1]);
             if (!k || k->quiet) return Ask{};
             const auto is = settings ? settings->value(w[1]) : QString();
             return Ask{"set " + w[1] + ", now " + Settings::holds(w[1], is) + ". To what?", "setting", w[1] == "mapping" ? offered("mappings") : k->options};
         },
         setting, settingNames},
        {"mapping", "mapping NAME CHANGE", "Edit a spectral mapping. Try mapping copy vegetation demo, then mapping demo band 1 at 860. Use mapping save NAME, mapping rename OLD NEW or mapping remove NAME.",
         [this](const QStringList& w) {
             const auto next = MappingEdits::next(w.mid(1), mappings);
             return Ask{next.question, "mapping", next.options};
         },
         [this](const QStringList& w, QString& said) -> QString {
             if (!settings) return "Nothing here keeps mappings.";
             findMappings();
             auto chosen = settings->value("mapping");
             MappingEdits::Step step;
             if (const auto why = edits.run(w.mid(1), mappings, chosen, said, step); !why.isEmpty()) return why;
             if (!edits.problem.isEmpty()) news << edits.problem;
             findMappings();
             choose(chosen);
             before.push_back({state, step});
             return {};
         }},
        {"near", "near STAR [BODY]", "Browse a neighboring system without moving Ray. Use near home to return.", none,
         [this](const QStringList& w, QString& said) { return visitNeighbor(w,said); }},
        {"seed", "seed NUMBER [BODY]", "Generate a system from a seed and optionally focus on a body. Use undo to restore the previous system and its edits.",
         [this](const QStringList& w) { return w.size() < 2 ? Ask{"seed, now " + state.seed + "?", "", {}} : Ask{}; },
         [this](const QStringList& w, QString& said) -> QString {
             bool number = false;
             const auto seed = w[1].toULongLong(&number);
             if (!number) return w[1] + " is no whole number.";
             State next;
             next.seed = QString::number(seed), next.sort = state.sort, next.at = w.value(2);
             if (const auto why = change(next, said); !why.isEmpty()) return why;
             if (!next.at.isEmpty() && state.at != next.at) news << "There is no body " + next.at + " in this system.";
             return {};
         }},
        {"state", "state BODY.PROPERTY VALUE", "Override a property and recalculate dependent values. Include a unit when needed, as in state p4.mass 2 jupiter.",
         [this, value](const QStringList& w) {
             if (const auto first = value(w); !first.question.isEmpty()) return first;
             return w.size() < 4 ? Ask{w[2] + " of " + w[1] + ", now " + now(w[1], w[2]) + ". New value?", "value", {}} : Ask{};
         },
         [this](const QStringList& w, QString& said) -> QString {
             const auto* b = body(w[1]);
             if (!b) return "There is no body " + w[1] + ".";
             if (!properties[b->kind].contains(w[2])) return "A " + b->kind + " has no " + w[2] + ". It has " + properties[b->kind].join(", ") + ".";
             if (const auto old = b->data[w[2]].toObject(); old["value"].isDouble() && w[3] != "none" && !w[3].contains(QRegularExpression("^[-+]?\\.?\\d")))
                 return w[2] + " wants a number" + (old.contains("unit") ? " and a unit" : "") + ", such as " + (QString::number(old["value"].toDouble(), 'g', 2) + " " + old["unit"].toString()).trimmed() + ".";
             auto next = state;
             next.stated[w[1] + "." + w[2]] = w.mid(3).join(' ');
             const auto was = now(w[1], w[2]);
             const auto from = causes(w[1], w[2]);
             const auto old = bodies;
             const auto were = data();
             QString table;
             if (const auto why = change(next, table); !why.isEmpty()) return why;
             said = w[1] + "." + w[2] + ": " + was + " -> " + now(w[1], w[2]);
             if (!from.isEmpty()) said += "\nIt no longer follows from " + from.join(", ") + ", so the two can contradict each other. undo lets it follow again.";
             if (!body(w[1])) said = w[1] + " has no room any more.";
             answer = compared(were, data(), {w[1], shown}, w[1] + "." + w[2]);
             if (!from.isEmpty()) answer.details["text"] = "It no longer follows from " + from.join(", ") + ". undo lets it follow again.";
             for (const auto& row : differences(old, {w[1], shown}, w[1] + "." + w[2])) said += "\n" + row;
             return {};
         }},
        {"why", "why BODY.PROPERTY", "Explain how a property was determined. Use why BODY.map for Standpoint, available layers and model limits.", value,
         [this](const QStringList& w, QString& said) -> QString {
             if (!body(w[1])) return "There is no body " + w[1] + ".";
             if (w[2] == "map" && mapped(w[1])) return surface(sceneData(), w[1], said, answer.details);
             const auto ran = make(state, {"--why", w[1] + "." + w[2]});
             said = QString::fromUtf8(ran.out).trimmed();
             return ran.code ? QString::fromUtf8(ran.error).trimmed() : QString();
         }},
        {"load", "load FILE", "Load a system from a JSON Lines file or a saved name. Use list systems to see available names.",
         [this](const QStringList& w) { return w.size() < 2 ? Ask{"load which file?", "", offered("systems")} : Ask{}; },
         [this](const QStringList& w, QString& said) -> QString {
             State next;
             next.sort = state.sort;
             const auto name = w.mid(1).join(' ');
             if (const auto why = read(next, QFile::exists(name) ? name : kept().value(name, name)); !why.isEmpty()) return why;
             return change(next, said);
         },
         [](const QStringList& w, const QString& start) { return w.size() < 2 && !start.isEmpty() ? files(start) : QStringList(); }},
        {"keep", "keep FILE", "Save the current system to a new file so it can be reopened after the generator changes.",
         [](const QStringList& w) { return w.size() < 2 ? Ask{"keep in which file?", "", {}} : Ask{}; },
         [this](const QStringList& w, QString& said) { return exportNow(w,said); }},
        {"sort", "sort well | orbit", "Sort the table by gravity well depth (well) or distance from the star (orbit).",
         [](const QStringList& w) { return w.size() < 2 ? Ask{"sort by what?", "", {"well", "orbit"}} : Ask{}; },
         [this](const QStringList& w, QString& said) -> QString {
             auto next = state;
             next.sort = pick(w[1], {"well", "orbit"});
             return next.sort.isEmpty() ? "sort takes well or orbit." : change(next, said);
         }},
        {"undo", "undo", "Undo the last change.", none,
         [this](const QStringList&, QString& said) -> QString {
             if (before.empty()) return "There is nothing to take back.";
             if (const auto step = before.back().mapping) {
                 if (const auto why = edits.back(*step); !why.isEmpty()) return why;
                 if (!edits.problem.isEmpty()) news << edits.problem;
                 findMappings();
                 // Whoever looks at another one meanwhile goes on looking at it.
                 if (const auto is = settings->value("mapping"); is == step->then || (!is.isEmpty() && !mappings.find(is))) choose(step->chosen);
                 before.pop_back();
                 said = "taken back: " + step->what;
                 return {};
             }
             const auto old = before.back().state;
             const auto kept = before;
             const auto now = state;
             const auto were = bodies;
             const auto had = data();
             if (const auto why = change(old, said); !why.isEmpty()) return why;
             if (old.seed == now.seed && old.stated != now.stated) { // the same bodies, so what differs says more than the table
                 QStringList of{shown};
                 for (const auto& stated : {old.stated, now.stated})
                     for (auto it = stated.begin(); it != stated.end(); ++it)
                         if (old.stated.value(it.key()) != now.stated.value(it.key())) of.prepend(it.key().section('.', 0, -2));
                 if (const auto rows = differences(were, of); !rows.isEmpty()) said = rows.join('\n');
                 answer = compared(had, data(), of);
             }
             before = kept;
             before.pop_back();
             return {};
         }},
        {"where", "where", "Show the current body and its path in the system. Use whereami for Ray's camera position.", none,
         [this](const QStringList&, QString& said) -> QString {
             QString way;
             for (const auto* b = body(state.at); b && !b->parent.isEmpty(); b = body(b->parent)) way = "/" + b->id.section('.', -1) + way;
             said = (way.isEmpty() ? "/" : way) + "   " + state.at + ", " + what(*body(state.at)) + (state.file.isEmpty() ? ", seed " : ", ") + state.seed.section('/', -1);
             return {};
         }},
        {"values", "values [BODY [PROPERTY]]", "Show a body's properties and their sources. Specify a property to see just its value.", none,
         [this](const QStringList& w, QString& said) -> QString {
             const auto id = w.value(1,state.at);
             if (w.size() > 2) {
                 const auto* of = body(id);
                 if (!of) return "There is no body " + id + ".";
                 auto value = controls.property(id,of->data,w[2]);
                 if (value.isUndefined()) return "Unknown property " + w[2] + ".";
                 said = value.isObject() ? text(*of,w[2]) : valueText(value, 15);
                 return {};
             }
             const auto why = allValues(id,said);
             if (id == controls.selection && !controls.spot.isEmpty()) said.prepend(controls.spot + "\n");
             return why;
         },
         [this](const QStringList& w, const QString&) { return w.size() < 2 ? idsFromHere() : QStringList(); }},
        {"keys", "keys", "Show session shortcuts.", none,
         [this](const QStringList&, QString& said) { said = controls.listing(); return QString(); }},
        {"bind", "bind KEY COMMAND", "Bind a shortcut to a session command until restart.", none,
         [this](const QStringList& w, QString& said) -> QString {
             if (w.size() < 3) return "Use bind KEY COMMAND.";
             if (auto why = controls.bind(w[1],w.mid(2).join(' ')); !why.isEmpty()) return why;
             if (tell) tell({{"changed","bindings"},{"to",controls.bindings}});
             said = controls.listing();
             return {};
         }},
        {"unbind", "unbind KEY", "Remove a session shortcut until restart.", none,
         [this](const QStringList& w, QString& said) -> QString {
             if (w.size() != 2) return "Use unbind KEY.";
             if (auto why = controls.bind(w[1],{}); !why.isEmpty()) return why;
             if (tell) tell({{"changed","bindings"},{"to",controls.bindings}});
             said = controls.listing();
             return {};
         }},
        {"navigator", "navigator", "Open another Navigator window for this session.", none,
         [this](const QStringList&, QString&) { return openNavigator ? openNavigator() : "There is no display here."; }},
        {"ray", "ray COMMAND", "Send a command to Ray. You can omit the prefix unless a session command has the same name.",
         [](const QStringList& w) { return w.size() < 2 ? Ask{"ray which command?", "", Ray::words()} : Ask{}; },
         [this](const QStringList& w, QString& said) -> QString {
             if (w[1] == "keys") said = controls.listing();
             if (!Ray::knows(w[1]) && Ray::silent().isEmpty()) return "Ray has no word " + w[1] + ". help ray lists them.";
             return ray ? ray->run(w.mid(1).join(' ')) : "Ray is not here.";
         }},
        {"show", "show [NUMBER]", "Show the full reply for a numbered entry. Omit NUMBER for the latest reply with details.", none,
         [this](const QStringList& w, QString& said) -> QString {
             bool number = w.size() < 2;
             const int id = w.value(1).toInt(&number) * (w.size() > 1);
             if (w.size() > 1 && !number) return "Use show followed by an entry number, or show alone.";
             said = entries.text(id);
             answer.open = true;
             return said.isEmpty() ? w.size() > 1 ? "There is no answer " + w[1] + "." : "No replies have additional details yet." : QString();
         }},
        {"log", "log [level LEVEL | console on [SOURCE] | console off | file NAME [LEVEL] [SOURCE] | file off | off]",
         "Set the log level or append to logs/NAME.log. Choose trace, debug, info, warn, error or critical. Filter by all, session, graph, program, ray or shaders. Use log off to stop logging.", none,
         [this](const QStringList& w, QString& said) { return diagnostics.configure(w,said); }, SessionLog::complete},
        {"run", "run NAME [--exit]", "Run a command file. Use run list, run status or run stop to manage programs. Add --exit to close the session when the program finishes.", none,
         [this](const QStringList& w, QString& said) { return program ? program(w,said) : QString("No program directory."); }},
        {"quit", "quit yes", "Close the session and its windows. Type quit yes to confirm.", none,
         [this](const QStringList&, QString&) { return quit ? quit(), QString() : "Nothing here can end."; }},
        {"help", "help [WORD]", "List session commands or explain one command. Use help ray for renderer commands.", none,
         [this](const QStringList& w, QString& said) -> QString {
             said = help(w.mid(1));
             return said.isEmpty() ? "There is no word " + w.mid(1).join(' ') + "." : QString();
         },
         [this](const QStringList& w, const QString&) {
             if (w.size() == 2 && w[1] == "tool") return tools.names();
             return w.size() < 2 ? offered("commands") : QStringList();
         }},
    };
    for (auto& w : words) w.takes = QStringList{"at", "snapshot", "picture", "list", "values", "tree", "site"}.contains(w.name) ? Takes::Body : QStringList{"state", "why"}.contains(w.name) ? Takes::Value : w.name == "go" ? Takes::Place : Takes::Nothing;
}

QString Line::prompt() const { return question.isEmpty() ? question : question + choices(asked.options); }

const Line::Word* Line::find(const QString& name) const {
    const auto it = std::find_if(words.begin(), words.end(), [&](const auto& w) { return w.name == name; });
    return it == words.end() ? nullptr : &*it;
}
const Line::Body* Line::body(const QString& id) const {
    const auto it = std::find_if(bodies.begin(), bodies.end(), [&](const auto& b) { return b.id == id; });
    return it == bodies.end() ? nullptr : &*it;
}
QStringList Line::ids() const {
    QStringList all;
    for (const auto& b : bodies) all << b.id;
    return all;
}

QStringList Line::idsFromHere() const {
    auto all = near(state.at) + ids();
    return all.removeDuplicates(), all;
}
QStringList Line::reachable() const {
    auto all = idsFromHere();
    if (places) all.removeIf([&](const QString& id) { return !worlds.contains(reach(id)); });
    return all;
}
QStringList Line::names() const {
    QStringList all;
    for (const auto& w : words) all << w.name;
    all += Ray::words();
    return all.removeDuplicates(), all; // a word of Ray's that is one here too goes through `ray`
}
std::vector<QJsonObject> Line::values() const {
    std::vector<QJsonObject> all;
    for (const auto& b : bodies) all.push_back(b.data);
    return all;
}
// kept-1797.jsonl is 1797. The path is as somebody would type it from here.
QMap<QString, QString> Line::kept() const {
    QMap<QString, QString> all;
    if (systems.isEmpty()) return all;
    for (const auto& file : QDir(systems).entryInfoList({"*.jsonl"}, QDir::Files, QDir::Name)) {
        const auto name = file.completeBaseName(), near = QDir::current().relativeFilePath(file.absoluteFilePath());
        all[name.startsWith("kept-") ? name.mid(5) : name] = near.startsWith("..") ? file.absoluteFilePath() : near;
    }
    return all;
}

QString Line::read(State& to, const QString& name) {
    QFile file(name);
    if (!file.open(QIODevice::ReadOnly)) return name + ": " + file.errorString();
    to.seed = name, to.file = file.read(20000001);
    return to.file.size() > 20000000 ? name + " is too large." : to.file.isEmpty() ? name + " is empty." : QString();
}

QString Line::begin(const QString& system) {
    const auto rules = generate({"--rules"}, {});
    if (rules.code) return "The generator does not answer: " + QString::fromUtf8(rules.error).trimmed();
    for (const auto& row : QString::fromUtf8(rules.out).split('\n', Qt::SkipEmptyParts)) {
        const auto cells = row.split('\t');
        for (const auto& kind : cells.value(1).split(',')) properties[kind] << cells[0];
    }
    for (auto& names : properties) names = knownFirst(names);
    State first;
    first.seed = system;
    bool number = false;
    system.toULongLong(&number);
    if (!number)
        if (const auto why = read(first, system); !why.isEmpty()) return why;
    QString said;
    const auto why = change(first, said, false);
    before.clear();
    return why;
}

Line::Ran Line::make(const State& of, const QStringList& more) const {
    QStringList all{of.file.isEmpty() ? of.seed : "-"};
    for (auto it = of.stated.begin(); it != of.stated.end(); ++it) all << "--set" << it.key() + "=" + it.value();
    return generate(all + more, of.file);
}

QString Line::change(const State& wanted, QString& said, bool describe) {
    auto next = wanted;
    const auto ran = make(next);
    if (ran.code) {
        const auto why = QString::fromUtf8(ran.error).trimmed();
        return why.isEmpty() ? QString("The system generator failed.") : why;
    }
    std::vector<Body> made;
    QJsonArray speaks;
    for (const auto& line : ran.out.split('\n')) {
        const auto o = QJsonDocument::fromJson(line).object();
        if (o.contains("id")) made.push_back({o["id"].toString(), o["parent"].toString(), o["kind"].toString(), o});
        else if (!o.isEmpty()) speaks << o;
    }
    if (made.empty()) return "The generator made nothing.";
    // A statement can push away the body that one looks at.
    if (std::none_of(made.begin(), made.end(), [&](const auto& b) { return b.id == next.at; })) next.at = made[0].id;
    const auto was = json();
    if (!(next == state)) before.push_back({state});
    if (next.at != state.at || next.seed != state.seed) from = 0;
    const bool reattached = switchSystem(next);
    state = next, bodies = std::move(made), about = speaks;
    if (!body(controls.selection)) controls.clear();
    if (state.stated.isEmpty() && !first.contains(state.seed))
        for (const auto& b : bodies) first[state.seed][b.id] = b.data;
    // A star that a file states is a real one, and nobody makes up its neighbors.
    const auto star = first[state.seed].value(bodies[0].id, bodies[0].data);
    const auto seed = state.home ? state.catalogue : star["seed"].isDouble() && (state.file.isEmpty() || star["mass"].toObject()["origin"] != "stated") ? std::optional(star["seed"].toVariant().toULongLong()) : std::nullopt;
    const bool newCatalogue = std::exchange(signsOf, seed) != seed;
    if (newCatalogue) catalogue = seed && beyond ? beyond(*seed) : Neighborhood{};
    const bool switchHost = !newCatalogue && neighborhood.sample.value("current").toString("home") !=
        (state.home ? state.nearby : QString("home"));
    if (newCatalogue || switchHost) centerNeighborhood();
    if (places) if (const auto why = places(*this, data()); !why.isEmpty()) return why;
    findPlates();
    letThrough();
    if (describe) said = table(state, state.at);
    if (!reattached) follow(); // Back restores the live scene without regenerating its opening pose.
    publishChanges(was, switchHost);
    if (const auto remarks = QString::fromUtf8(ran.error).trimmed(); !remarks.isEmpty()) said += "\n" + remarks;
    return {};
}

bool Line::switchSystem(const State& next) {
    // The same name is another body in another system. Ray goes on showing the old one.
    bool reattached = false;
    if ((next.seed != state.seed || next.file != state.file || next.nearby != state.nearby) && !bodies.empty()) {
        if (next.file != state.file && next.seed == state.seed) first.remove(next.seed);
        controls.clear();
        const bool crossing = next.nearby != state.nearby && (next.home || state.home);
        if (!crossing && departure) { departure.reset(); observe({}); }
        if (ray && ray->shows(world.file)) {
            news << "Ray still shows " + shown + " of the system before.";
            if (crossing) departure = Departure{state, world, shown, place};
        }
        shown.clear(), world = {};
        if (departure && departure->matches(next) && ray && ray->shows(departure->scene.file)) {
            shown = departure->body;
            world = departure->scene;
            place = departure->place;
            departure.reset();
            reattached = true;
        }
        showing(crossing);
    }
    return reattached;
}

void Line::adopt(Line& initial) {
    const auto was = json();
    adoptData(initial);
    publishChanges(was);
    renew();
}

void Line::adoptData(Line& initial) {
    adoptClock(initial.clock);
    debris = std::move(initial.debris);
    positions = std::move(initial.positions);
    state = std::move(initial.state);
    bodies = std::move(initial.bodies);
    first = std::move(initial.first);
    properties = std::move(initial.properties);
    about = std::move(initial.about);
    signsOf = initial.signsOf;
    catalogue = std::move(initial.catalogue);
    neighborhood = std::move(initial.neighborhood);
    worlds = std::move(initial.worlds);
    illumination = std::move(initial.illumination);
    previewBindings = std::move(initial.previewBindings);
    placeNotes = std::move(initial.placeNotes);
    letThrough();
}

// Observing another body does not regenerate the system or replace Ray's
// scene. This also works while the initial scene provider is still busy.
void Line::focusOn(const QString& id) {
    if (state.at != id) {
        before.push_back({state});
        state.at = id;
        from = 0;
        if (tell) {
            tell({{"changed", "at"}, {"to", id}});
            tell({{"changed", "from"}, {"to", from}});
        }
    }
}

QString Line::focus(const QString& id, QString& said) {
    focusOn(id);
    if (!startup.isEmpty()) return around(id, said);
    said = table(state, state.at);
    return {};
}

void Line::publishChanges(const QJsonObject& was, bool switchHost) {
    const auto is = json();
    if (switchHost && tell) tell({{"switching",true}});
    for (const auto& key : is.keys())
        if (is[key] != was[key] && tell) {
            QJsonObject event{{"changed", key}, {"to", is[key]}};
            if (switchHost) event["switchHost"] = true;
            tell(event);
        }
    if (switchHost && tell) tell({{"switching",false}});
}

void Line::explain() {
    for (const auto& s : world.said)
        if (!explained.contains(s)) news << s;
    explained = world.said;
}

Ray::Goal Line::goal() const { return world.spot ? *world.spot : Ray::Goal{world.places.contains(place) ? place : world.places.value(0)}; }

// The body that Ray shows or loads, since somebody may look at another one.
void Line::pickBody(const QString& id, bool fromRay, const QString& spot) {
    const auto point = Coordinates::read(spot);
    if (!spot.isEmpty() && (id.isEmpty() || !point)) return;
    if (!id.isEmpty() && !body(id)) return;
    const bool sync = settings && (settings->value("sync") == "on" || (fromRay && settings->value("follow") == "on"));
    const bool same = ray && ray->shows(world.file) && world.refused.isEmpty();
    if (fromRay && !same) return;
    controls.selection = id;
    controls.spot = point ? point->text() : QString();
    if (sync && !fromRay && same) ray->highlight(id);
    if (tell) tell({{"changed","selection"},{"to",id},{"spot",controls.spot},{"origin",fromRay ? "ray" : "navigator"},{"sync",sync}});
}

void Line::observe(const QJsonObject& pose) {
    QJsonObject next;
    if (!pose.isEmpty()) {
        const auto& source = departure ? departure->scene.file : world.file;
        const auto& id = departure ? departure->body : shown;
        if (!settings || settings->value("follow") != "on" || !ray || !ray->shows(source) ||
            id.isEmpty() || pose["scene"] != source) return;
        next["body"] = id;
        if (departure) next["outsideScope"] = true;
        for (const auto* key : {"latitudeDeg","longitudeDeg","heightM","headingDeg","pitchDeg"})
            if (pose[key].isDouble()) next[key] = pose[key];
        if (!departure && observer.value("body") != shown && state.at != shown && body(shown)) {
            // Change the diagram once per scene. Never send travel back
            // or rebuild the world when the camera simply moves.
            state.at = shown;
            from = 0;
            if (tell) {
                tell({{"changed","at"},{"to",shown}});
                tell({{"changed","from"},{"to",0}});
            }
        }
    }
    if (std::exchange(observer,next) != next && tell) tell({{"changed","observer"},{"to",next}});
}

bool Line::hasStandpoint() const {
    return !shown.isEmpty() && ray && ray->shows(world.file) && QFile::exists(world.file + ".standpoint.json");
}

void Line::showing(bool browsing) {
    if (commitFocus) return; // the old body remains current until Ray confirms the replacement
    if (departure && (!ray || !ray->shows(departure->scene.file))) {
        departure.reset();
        observe({});
    }
    const bool available = departure && !departure->origin.home && departure->origin.stated.isEmpty()
        && signsOf && Ray::knows("pose") && ray->loading().isEmpty();
    if (std::exchange(canCross,available)!=available && tell)
        tell({{"changed","canCross"},{"to",available}});
    if (!passage.isEmpty() && (!ray || !ray->running() || !shown.isEmpty())) {
        passage = {};
        if (tell) tell({{"changed","passage"},{"to",passage}});
    }
    const auto is = ray && ray->shows(world.file) ? shown : QString();
    if (!attached.isEmpty() && !departure && is != attached) {
        if (preview && (!ray || !ray->running())) {
            playback.pause();
            preview = false;
        }
        if (!preview) attach({});
    }
    if (std::exchange(told, is) != is && tell) tell({{"changed", "shown"}, {"to", is}});
    const auto file = is.isEmpty() ? QString() : world.file;
    if (std::exchange(toldFile, file) != file && tell) {
        if (browsing && !observer.isEmpty() && (departure || !is.isEmpty())) {
            if (departure) observer["outsideScope"] = true;
            else observer.remove("outsideScope");
            tell({{"changed","observer"},{"to",observer}});
        } else observe({});
        tell({{"changed","illumination"},{"to",json()["illumination"]}});
        tell({{"changed","canStandpoint"},{"to",hasStandpoint()}});
    }
    if (!is.isEmpty() && settings && settings->value("sync") == "on") ray->highlight(controls.selection);
}

// Keep the destination absent until the whole export is ready. rename on
// a same-directory QTemporaryFile fails if another writer got there first.
static QString publishExport(const QString& path, QIODevice& source, bool& published) {
    const auto interrupted = [] { return QThread::currentThread()->isInterruptionRequested(); };
    if (interrupted()) return "Command cancelled.";
    QTemporaryFile file(QFileInfo(path).dir().filePath(".ray-export-XXXXXX"));
    if (!file.open()) return path + ": " + file.errorString();
    char block[65536];
    while (!interrupted()) {
        const auto n = source.read(block, sizeof(block));
        if (n < 0) return path + ": " + source.errorString();
        if (!n) break;
        if (file.write(block, n) != n) return path + ": " + file.errorString();
    }
    if (!file.flush()) return path + ": " + file.errorString();
    if (interrupted()) return "Command cancelled.";
    if (!file.rename(path)) return QFile::exists(path) ? path + " exists already." : path + ": " + file.errorString();
    file.setAutoRemove(false);
    published = true;
    return {};
}

QString Line::prepareExport(const QStringList& w, Export& output) const {
    if (w[0] == "keep") {
        auto ran = make(state, {"--keep"});
        if (ran.code) {
            const auto why = QString::fromUtf8(ran.error).trimmed();
            return why.isEmpty() ? QString("Cannot export this system.") : why;
        }
        output.file = w.mid(1).join(' ');
        QBuffer source(&ran.out);
        source.open(QIODevice::ReadOnly);
        return publishExport(output.file, source, output.published);
    }
    auto rest = w.mid(1);
    QString file;
    if (const auto to = rest.indexOf(">"); to >= 0) {
        file = rest.mid(to + 1).join(' '), rest = rest.mid(0, to);
        if (file.isEmpty()) return "snapshot > needs the name of a file.";
        if (!file.endsWith(".png", Qt::CaseInsensitive)) return "A snapshot is a .png file.";
        if (QFile::exists(file)) return file + " exists already.";
    }
    const auto of = rest.value(0, state.at);
    if (!body(of)) return "There is no body " + of + ".";
    if (!snapshot) return "Nothing here can draw.";
    QString png;
    if (const auto why = snapshot()(everything()["now"].toObject(), of, png); !why.isEmpty()) return why;
    output.file = file;
    output.png = png;
    output.body = of;
    output.label = table(state, of);
    if (file.isEmpty()) return {};
    QFile source(png);
    if (!source.open(QIODevice::ReadOnly)) return file + ": " + source.errorString();
    return publishExport(file, source, output.published);
}

// Only the owner touches session history and sends a picture to clients.
QString Line::exportResult(const Export& output, QString& said) {
    if (output.png.isEmpty()) said = "Kept in " + output.file;
    else if (tell) tell({{"picture", output.png}, {"of", output.body}, {"text", output.label}});
    return {};
}

QString Line::exportNow(const QStringList& words, QString& said) {
    Export output;
    if (const auto why = prepareExport(words, output); !why.isEmpty()) return why;
    return exportResult(output, said);
}

QString Line::prepareVisit(const QStringList& w, Visit& visit) const {
    if (!body(w[1])) return "There is no body " + w[1] + ".";
    auto to = pick(w.value(2), offered("places", w[1]));
    const bool spot = Coordinates::begins(w.value(2));
    const bool fly = w.size() > 3 && w.last() == "fly";
    if (fly && !spot) return "Fly to coordinates on the current planet. Use a named place for a direct jump.";
    if (spot) {
        QString why;
        const auto at = Coordinates::read(w.mid(2, w.size() - 2 - int(fly)).join(' '), &why);
        if (!at) return why;
        to = at->text();
    }
    auto next = scene(sceneData(), w[1], to, clock);
    if (!next.refused.isEmpty()) return next.refused;
    if (to.isEmpty()) return "There is no place " + w.value(2) + " on " + w[1] + ". There are " + next.places.join(", ") + ".";
    visit = {w[1], to, spot, fly, std::move(next)};
    return {};
}

QString Line::travel(const Visit& visit, QString& said) {
    const auto& [id, to, spot, fly, next] = visit;
    if (ray->transferring() && ray->shows(next.file)) return "Wait for the camera transfer to finish before moving.";
    if (fly) {
        if (shown != id || !ray->shows(world.file) || !world.refused.isEmpty() ||
            world.ground.isEmpty() || world.ground != next.ground || world.datum != next.datum || !next.spot || !next.spot->spot)
            return "Open this planet in Ray first. Omit fly for a direct jump.";
        if (const auto why = ray->fly(*next.spot->spot); !why.isEmpty()) return why;
        said = "Flying on " + shown + ". Esc in Ray or ray stop-flight keeps the current view.";
    }
    if (spot) {
        auto& last = been[state.seed + " " + id];
        last.removeAll(to), last.prepend(to), last = last.mid(0, 8);
    }
    if (fly) return {}; // The displayed scene and its lighting stay in place.
    if (departure || id != shown || next.focus.data != world.focus.data) attach({});
    departure.reset();
    // A body without an online terrain provider issues no replacement
    // request. Withdraw only the departing visit in this private session.
    if (next.visitId.isEmpty() && !world.visitId.isEmpty()) {
        const auto active = terrain_offer::visit();
        if (active == world.visitId || (!active.isEmpty() && active == surveyVisit.request))
            QFile::remove(qEnvironmentVariable("SPLATIVERSE_TERRAIN_SESSION") + "/request.json");
    }
    shown = id, world = next, place = to;
    surveyVisit = {};
    if (spot && !world.visitId.isEmpty()) surveyVisit = {world.visitId,place,world.visitId,{}};
    explain();
    if (ray->shows(world.file)) return ray->go(goal());
    if (ray->running() && !(watched && watched())) news << "Ray loads " + shown + ".";
    ray->show(world.file, goal(), false, clock);
    return {};
}

void Line::follow() {
    if (!scene || shown.isEmpty()) return;
    follow(body(shown) ? scene(sceneData(), shown, place, clock) : Scene{{}, {}, {}, {}, "There is no " + shown + " any more."});
}

void Line::flushFollow() {
    if (auto next = std::exchange(deferredScene, {})) follow(std::move(*next));
}

void Line::follow(Scene next) {
    const auto was = std::exchange(world, std::move(next));
    if (!ray || !ray->follows(was.file)) return;
    if (!world.refused.isEmpty()) {
        const auto why = std::exchange(world.refused, {});
        world = was, world.refused = why; // Ray still shows it
        news << why + " Ray stays as it is.";
        return;
    }
    if (world.file == was.file) return;
    if (world.focus.data != was.focus.data) attach({});
    const bool stay = !world.ground.isEmpty() && world.ground == was.ground && world.datum == was.datum;
    ray->show(world.file, goal(), stay, clock, world.datum);
    explain();
    // A window shows by itself that Ray loads.
    if (!watched || !watched()) news << "Ray loads it again.";
    if (!stay) news << "The ground is another one, so you begin at " + place + ".";
}

QJsonArray Line::data() const {
    QJsonArray all;
    for (const auto& b : bodies) {
        auto item = b.data;
        if (!state.frame.isEmpty() && b.parent.isEmpty()) item["neighborhood"] = state.frame;
        all << item;
    }
    return all;
}

QJsonArray Line::sceneData() const {
    auto rows = data();
    for (const auto row : about) {
        if (!row.toObject().contains("kept")) continue;
        rows.prepend(row);
        break;
    }
    return rows;
}

void Line::letThrough() {
    passing = filter.passing(values());
}

QString Line::look(const std::function<void()>& other, QString& said) {
    const auto was = json();
    const auto text = filter.text();
    other();
    letThrough();
    const auto is = json();
    for (const char* key : {"filter", "passing", "from"})
        if (is[key] != was[key] && tell) tell({{"changed", key}, {"to", is[key]}});
    if (filter.text() != text) said = filter.empty() ? "All " + QString::number(bodies.size()) + " bodies show." : QString("%1 of %2 bodies%3%4").arg(passing.size()).arg(bodies.size()).arg(passing.isEmpty() ? "." : ": ", passing.join(", "));
    return {};
}

// The generator's table for people, without the bodies that the filter holds back.
QString Line::table(const State& of, const QString& at) const {
    QStringList show{"--table", "--at", at};
    if (of.sort == "orbit") show << "--orbit";
    auto rows = QString::fromUtf8(make(of, show).out).split('\n');
    if (!filter.empty())
        rows.removeIf([&](const QString& row) {
            const auto id = row.section(' ', 0, 0);
            return id != at && body(id) && !passing.contains(id);
        });
    while (!rows.isEmpty() && rows.last().isEmpty()) rows.removeLast();
    return rows.join('\n');
}

QStringList Line::allProperties() const {
    QStringList all{"kind"};
    for (const auto& names : properties)
        for (const auto& name : names)
            if (!all.contains(name)) all << name;
    return knownFirst(all);
}

void Line::findPlates() {
    QStringList same;
    for (const auto& b : bodies)
        if (first[state.seed].value(b.id) == b.data) same << b.id;
    if (pictures) plates = pictures(state.seed, sceneData(), same);
}
void Line::findMappings() {
    const auto was = mappings;
    if (readMappings) {
        savedMappings = readMappings();
        mappings = savedMappings;
        edits.over(mappings);
        publishMapping();
    }
    if (mappings.json() != was.json() && tell) tell({{"changed", "mappings"}, {"to", mappings.json()}});
    for (const auto& f : mappings.faults)
        if (!was.faults.contains(f)) news << f;
}
// A draft is a Light editor preview. Only publish a validated file, even
// when a draft with the same name shadows its last saved version.
void Line::publishMapping() {
    const auto selected = settings ? settings->value("mapping") : QString();
    auto saved = savedMappings.find(selected);
    if (!saved) {
        const auto preview = mappings.find(selected);
        if (preview && preview->unsaved) saved = savedMappings.find(spectralProfile.value("name").toString());
    }
    if (!saved) saved = savedMappings.find("eye");
    QJsonObject next;
    if (saved) {
        Mappings one;
        one.all.push_back(*saved);
        next = one.json().first().toObject();
        next.remove("file");
        next.remove("unsaved");
        const auto centers = saved->emissionWavelengths();
        if (!centers.isEmpty()) next["emissionWavelengthNm"] = centers;
    }
    if (std::exchange(spectralProfile,next)!=next && tell)
        tell({{"changed","spectralProfile"},{"to",next}});
}
void Line::choose(const QString& mapping) {
    if (settings->value("mapping") == mapping || !settings->set("mapping", mapping).isEmpty()) return;
    publishMapping();
    if (keep) keep();
    if (tell) tell({{"changed", "settings"}, {"to", remembered()}});
}
QJsonObject Line::remembered() const {
    QJsonObject all;
    if (settings)
        for (auto it = settings->all().begin(); it != settings->all().end(); ++it) all[it.key()] = it.value();
    return all;
}
void Line::remember(const QStringList& remarks) {
    news << remarks;
    findMappings();
    if (const auto name = settings ? settings->value("mapping") : QString(); !name.isEmpty() && !mappings.find(name)) news << "The mapping " + name + " of the settings is not there any more.";
    if (const auto all = std::exchange(news, {}); !all.isEmpty() && tell) tell({{"said", all.join('\n')}, {"from", "settings"}});
}
void Line::renew() {
    findPlates();
    if (tell) tell({{"changed", "plates"}, {"to", plates}});
}

QStringList Line::differences(const std::vector<Body>& old, const QStringList& of, const QString& without) const {
    QStringList rows;
    for (const auto& b : old) {
        const auto* is = body(b.id);
        if (!is || !of.contains(b.id)) continue;
        for (const auto& name : known)
            if (const auto from = text(b, name, false), to = text(*is, name, false); from != to && b.id + "." + name != without) rows << b.id + "." + name + ": " + from + " -> " + to;
    }
    return rows;
}

// What a value follows from, or nothing if somebody stated it or it was drawn.
QStringList Line::causes(const QString& id, const QString& property) const {
    QStringList names;
    const auto* b = body(id);
    if (!b || b->data[property].toObject()["origin"] != "follows") return names;
    static const QRegularExpression asked("^  asked (\\S+) =", QRegularExpression::MultilineOption);
    for (auto all = asked.globalMatch(QString::fromUtf8(make(state, {"--why", id + "." + property}).out)); all.hasNext();) names << all.next().captured(1);
    return names;
}

QJsonObject Line::json() const {
    QJsonObject stated;
    for (auto it = state.stated.begin(); it != state.stated.end(); ++it) stated[it.key()] = it.value();
    // Keep the original graph rows for generation, exports and inspection.
    // Spatial reads the moving positions supplied by the same provider as Ray.
    auto displayed = data();
    if (!positions.isEmpty()) {
        for (qsizetype i = 0; i < displayed.size(); ++i) {
            auto row = displayed.at(i).toObject();
            const auto place = positions.value(row["id"].toString());
            if (!place.isObject()) continue;
            row["place"] = place;
            displayed[i] = row;
        }
    }
    auto lights = illumination;
    // During playback the last acknowledged sample supersedes the loaded scene.
    if (!preview && !shown.isEmpty() && !world.lights.isEmpty() && ray && ray->shows(world.file)) lights[shown] = world.lights;
    QJsonObject actions;
    static const QRegularExpression token("^[a-zA-Z0-9_][a-zA-Z0-9_.-]*\\z");
    for (const auto& b : bodies) {
        if (!token.match(b.id).hasMatch()) continue;
        QJsonArray available{QJsonObject{{"label","Open in Navigator"},{"command","at " + b.id}}};
        if (worlds[b.id].toArray().contains("orbit"))
            available.append(QJsonObject{{"label","Orbit " + b.id},{"command","go " + b.id + " orbit"}});
        actions[b.id] = available;
    }
    return {{"pinTargets",QJsonArray::fromStringList(pinTargets())},{"pinnedOrbit",pinnedOrbit},{"guideActions",actions},{"debris",debris},{"illumination",lights},{"selection",controls.selection},{"spot",controls.spot},{"bindings",controls.bindings},{"seed", state.seed}, {"at", state.at}, {"sort", state.sort}, {"stated", stated}, {"about", about}, {"bodies", displayed}, {"filter", filter.text()}, {"passing", filter.empty() ? QJsonValue() : QJsonArray::fromStringList(passing)}, {"from", from}, {"worlds", worlds}, {"placeNotes", placeNotes}, {"signs", neighborhood.signs}, {"neighborhood", neighborhood.sample}, {"paints", bool(paint)}};
}
QJsonObject Line::everything(const QJsonObject& session) const {
    auto o = json();
    if (canSampleShore) o["canSampleShore"] = *canSampleShore;
    if (!systemParts.isEmpty()) o["systemParts"] = QJsonArray::fromStringList(systemParts);
    if (!session.isEmpty()) o["session"] = session;
    if (!graph.isEmpty()) o["graph"] = graph;
    if (!startup.isEmpty()) o["startup"] = startup;
    if (!preparing.isEmpty()) o["preparing"] = preparing;
    if (!checkpoint.isEmpty()) o["checkpoint"] = checkpoint;
    if (!systems.isEmpty()) {
        o["systems"] = QJsonArray::fromStringList(kept().keys());
        o["canFindKinds"] = !kinds().empty();
    }
    if (ray) {
        o["canFly"] = Ray::knows("fly-to");
        o["canSurvey"] = Ray::knows("site-sample");
        o["canHud"] = Ray::knows("hud");
        o["canStandpoint"] = hasStandpoint();
    }
    o["observer"] = observer;
    o["spectralProfile"] = spectralProfile;
    o["passage"] = passage;
    o["canCross"] = canCross;
    o["history"] = QJsonArray::fromStringList(history);
    o["prompt"] = question, o["asks"] = asked.kind, o["options"] = QJsonArray::fromStringList(asked.options);
    o["running"] = ray && ray->running(), o["loading"] = ray ? ray->loading() : QJsonObject(), o["shown"] = told, o["plates"] = plates, o["settings"] = remembered(), o["entries"] = entries.all(), o["mappings"] = mappings.json();
    return {{"now", o}};
}

QString Line::now(const QString& id, const QString& property) const {
    const auto* b = body(id);
    return b ? text(*b, property) : "none";
}
QString Line::text(const Body& of, const QString& property, bool withOrigin) {
    const auto v = of.data[property].toObject();
    const auto value = v.value("value");
    auto result = valueText(value, withOrigin ? 6 : 4);
    if (value.isNull() || value.isUndefined()) {
        if (const auto reason = v["none"].toString(); !reason.isEmpty()) result += " · " + reason;
        return result;
    }
    if (const auto unit = v["unit"].toString(); !unit.isEmpty()) result += " " + unit;
    if (const auto origin = v["origin"].toString(); withOrigin && !origin.isEmpty()) result += ", " + origin;
    return result;
}

const std::vector<Line::Alias>& Line::aliases() {
    static const std::vector<Alias> all{{"ls", "list", ""}, {"cd", "at", "/"}, {"pwd", "where", ""}, {"cat", "values", ""}, {"man", "help", ""}, {"history", "list history", ""}, {"exit", "quit", ""}};
    return all;
}
void Line::unalias(QStringList& all) {
    if (all.isEmpty()) return;
    for (const auto& a : aliases())
        if (a.name == all[0] && !Ray::knows(a.name)) {
            auto rest = all.mid(1);
            if (a.name == "ls") rest.removeIf([](const QString& w) { return w.startsWith('-'); }); // the hand types ls -l by itself
            if (rest.isEmpty() && !a.alone.isEmpty()) rest << a.alone;
            all = split(a.words) + rest;
            return;
        }
}
QString Line::helpOf(const Word& word) {
    QStringList also;
    for (const auto& a : aliases())
        if (a.words.section(' ', 0, 0) == word.name) also << a.name + (a.words == word.name ? QString() : " for " + a.words);
    return word.help + (also.isEmpty() ? QString() : " Also: " + also.join(", ") + ".");
}

QStringList Line::split(const QString& text) { return text.simplified().split(' ', Qt::SkipEmptyParts); }

// ---- Names, from the body that one looks at

QString Line::step(const QString& from, const QString& name) const {
    if (name == ".") return from;
    if (name == "..") return body(from) ? body(from)->parent : QString();
    const auto it = std::find_if(bodies.begin(), bodies.end(), [&](const auto& b) { return b.parent == from && (b.id == name || b.id == from + "." + name); });
    return it == bodies.end() ? QString() : it->id;
}
QString Line::reach(const QString& name) const {
    if (body(name)) return name; // the same from everywhere
    if (!name.contains('/')) return step(state.at, name);
    const bool top = name.startsWith('/');
    auto here = top && !bodies.empty() ? bodies[0].id : state.at;
    const auto parts = name.split('/', Qt::SkipEmptyParts);
    for (int k = 0; k < parts.size() && !here.isEmpty(); ++k) here = !k && !top && body(parts[k]) ? parts[k] : step(here, parts[k]);
    return here;
}
bool Line::has(const QString& id, const QString& property) const { return body(id) && (properties[body(id)->kind].contains(property) || (property == "map" && mapped(id))); }
bool Line::mapped(const QString& id) const { return surface && body(id); }

QString Line::whole(QStringList& all) const {
    const auto* word = all.size() > 1 ? find(all[0]) : nullptr;
    // A spot is several words, and always the same ones.
    if (word && word->takes == Takes::Place)
        for (const int from : {1, 2}) {
            if (!Coordinates::begins(all.value(from)) || body(all[from])) continue;
            if (from == 1 && !worlds.contains(state.at)) return "go " + all.mid(1).join(' ') + " needs a body that Ray can show, and " + state.at + " is none.";
            if (from == 1) all.insert(1, state.at);
            const bool fly = all.last() == "fly";
            if (const auto spot = Coordinates::read(all.mid(2, all.size() - 2 - int(fly)).join(' '))) {
                all = all.mid(0, 2) + split(spot->text());
                if (fly) all << "fly";
            }
            break;
        }
    const int k = word && all.size() > 2 && all[1] == "-a" ? 2 : 1; // tree -a BODY
    if (!word || word->takes == Takes::Nothing || body(all[k])) return {};
    const auto name = all[k];
    if (name == ".." && step(state.at, name).isEmpty()) return state.at + " circles nothing here.";
    const auto dot = name.lastIndexOf('.'), slash = name.lastIndexOf('/');
    if (word->takes == Takes::Body) {
        if (const auto id = reach(name); !id.isEmpty()) all[k] = id;
        return {};
    }
    // "p4.m1.mass" means the same from everywhere, and what one is at comes after that.
    if (word->takes == Takes::Value && dot > 0 && has(name.left(dot), name.mid(dot + 1))) return all[1] = name.left(dot), all.insert(2, name.mid(dot + 1)), QString();
    std::vector<QStringList> fit;
    const auto add = [&](const QStringList& one) { if (std::find(fit.begin(), fit.end(), one) == fit.end()) fit.push_back(one); };
    if (const auto id = reach(name); !id.isEmpty()) add({id});
    if (word->takes == Takes::Place) {
        if (const auto place = pick(name, worlds[state.at].toVariant().toStringList()); !place.isEmpty() && all.size() == 2) add({state.at, place});
        if (fit.empty() && std::any_of(worlds.begin(), worlds.end(), [&](const auto& there) { return there.toArray().contains(name); })) return "go " + name + " needs a body that Ray can show, and " + state.at + " is none.";
    } else {
        if (has(state.at, name)) add({state.at, name});
        for (const auto cut : {dot, slash})
            if (cut > 0 || (cut == 0 && cut == slash))
                if (const auto id = reach(name.left(cut + (cut == slash))); has(id, name.mid(cut + 1))) add({id, name.mid(cut + 1)});
        if (fit.empty()) {
            if (dot <= 0) return "There is no body " + name + ", and " + state.at + " has no value of that name.";
            all[1] = name.left(dot), all.insert(2, name.mid(dot + 1)); // so that the word can say what is wrong
        }
    }
    if (fit.size() > 1) {
        QStringList both;
        for (const auto& one : fit) both << (one.size() < 2 ? "the body " + one[0] : word->takes == Takes::Value ? "the value " + one.join('.') : "the place " + one[1] + " on " + one[0]);
        return name + " can be " + both.join(" or ") + ". Write more of the name.";
    }
    if (fit.size() == 1) all = all.mid(0, 1) + fit[0] + all.mid(2);
    return {};
}

// The short names come first, since one is there.
QStringList Line::near(const QString& of) const {
    QStringList all;
    for (const auto& b : bodies)
        if (b.parent == of) all << (b.id.startsWith(of + ".") ? b.id.mid(of.size() + 1) : b.id);
    return all;
}
QStringList Line::offers(Takes takes, const QString& start) const {
    const auto slash = start.lastIndexOf('/'), dot = start.lastIndexOf('.');
    const auto here = slash < 0 ? state.at : reach(start.left(slash + 1));
    QStringList all;
    const auto add = [&](const QStringList& names, const QString& before) { for (const auto& n : names) all << before + n; };
    if (slash >= 0) add(near(here), start.left(slash + 1));
    else if (takes == Takes::Place) add(offered("places", here), {});
    if (takes == Takes::Value && body(here)) add(properties[body(here)->kind], start.left(slash + 1));
    if (takes == Takes::Value && dot > 0)
        if (const auto* b = body(reach(start.left(dot)))) add(properties[b->kind], start.left(dot + 1));
    return all;
}

void Line::ask(const Ask& next) {
    const bool same = next.question == question;
    asked = next, question = next.question;
    if (!same && tell) tell({{"prompt", question}, {"asks", asked.kind}, {"options", QJsonArray::fromStringList(asked.options)}});
}

void Line::cancel(const QString& from) {
    if (waiting.isEmpty()) {
        if (interrupt) interrupt();
        return;
    }
    if (tell) tell({{"said", waiting[0] + " ended, and nothing changed."}, {"from", from}});
    waiting.clear();
    ask({});
}

// Leave quotes intact for the command. A possessive in a label isn't a quote.
static qsizetype nextSeparator(const QString& text, qsizetype start) {
    QChar quote;
    for (auto i = start; i < text.size(); ++i) {
        const auto c = text[i];
        if (c == '\\') ++i;
        else if (!quote.isNull()) {
            if (c == quote) quote = {};
        } else if (c == ';') return i;
        else if (c == '"' || (c == '\'' && (i == start || text[i-1].isSpace()))) quote = c;
    }
    return text.size();
}

void Line::enter(const QString& text, const QString& from, bool script) {
    // Only a genuinely blank line repeats or cancels a prompt. Feed each
    // statement through the same foreground queue as a separate Enter.
    if (!text.contains(';')) {
        take(text, from, {}, script);
        return;
    }
    for (qsizetype start = 0; start < text.size();) {
        const auto end = nextSeparator(text, start);
        const auto command = text.mid(start, end - start).trimmed();
        if (!command.isEmpty()) take(command, from, {}, script);
        start = end + 1;
    }
}

bool Line::take(const QString& line, const QString& from, const QString& pane, bool script) {
    if (suspend && suspend(line,from,pane,script)) return true;
    auto text = line.simplified(); // as somebody typed it, if it is a whole command
    auto all = split(text);
    // Layout updates can arrive at any time, even while another client is
    // answering a question. Validate and apply them outside the dialogue.
    if (all.size() > 2 && all[0] == "set") {
        if (const auto* setting = Settings::find(all[1]); setting && setting->quiet)
            return finish(all,from,pane,text,{});
    }
    if (from!="program" && !waiting.isEmpty()) {
        if (all.isEmpty()) return cancel(from), true;
        // A whole command ends the one that waits. Anything else is the answer.
        if (!asked.options.contains(all[0])) unalias(all);
        if (!asked.options.contains(all[0]) && (find(all[0]) || Ray::knows(all[0]))) cancel(from);
        else {
            if (all.size() == 1 && !asked.options.isEmpty())
                if (const auto option = pick(all[0], asked.options); !option.isEmpty()) all[0] = option;
            all = waiting + all;
            text.clear();
        }
    } else if (all.isEmpty()) {
        if (last.isEmpty()) return true;
        text = last, all = split(last);
    }
    if (all.mid(0,3) == QStringList{"ray","hud","overlay"}) all.removeAt(1);
    const auto* selected = body(controls.selection);
    const auto choices = worlds.value(controls.selection).toVariant().toStringList();
    if (const auto why = controls.expand(all,selected ? selected->data : QJsonObject{},choices); !why.isEmpty()) {
        if (tell) tell({{"refused",why},{"from",from}});
        return false;
    }
    unalias(all);
    if (from=="program" && (all[0]=="quit" || all[0]=="run")) return false;
    // A bare yes could come from another window answering a different question.
    // Only a complete command can confirm closing the shared session.
    if (all[0] == "quit" && !(script && all.size() == 1) && all.mid(1) != QStringList{"yes"}) {
        if (!waiting.isEmpty()) cancel(from);
        last.clear();
        if (tell) tell({{"said", "Type quit yes to close the session and its windows."}, {"confirm", true}, {"from", from}});
        return true;
    }
    auto trouble = whole(all);
    if (commitFocus && (all.first() == "go" || all.first() == "cross" || all.first() == "near" ||
        all.first() == "state" || all.first() == "seed" || all.first() == "load" || all.first() == "sort" || all.first() == "undo"))
        trouble = "Wait for Ray to confirm the focus before changing scenes.";
    if ((playback.running() || preview) && trouble.isEmpty()) {
        // These requests can change the catalogue or start a renderer.
        // Check after command expansion so shortcuts get the same guard.
        static const QStringList blocked{"go","near","cross","seed","load","state","undo","sort","ray"};
        // Finish an active film before pausing rebuilds the scene. A stop
        // must never launch Ray in a browsing-only session.
        const bool finishFilm = ray && ray->running() &&
            (all == QStringList{"ray","record","stop"} || all == QStringList{"record","stop"});
        if (preview && (all.first() == "survey" || all.mid(0,3) == QStringList{"graph","walk","here"}))
            trouble = "Run clock pause to resolve the full scene before measuring it.";
        else if (!finishFilm && (blocked.contains(all.first()) || (!find(all.first()) && Ray::knows(all.first())) ||
            (all.first() == "clock" && (all.value(1) == "set" || all.value(1) == "step" || all.value(1) == "reset"))))
            trouble = "Run clock pause before changing systems, editing the graph, setting time or opening Ray.";
    }
    if (const auto* word = find(all[0]); word && trouble.isEmpty())
        if (const auto next = word->missing(all); !next.question.isEmpty()) {
            if (from=="program") return false;
            waiting = all;
            ask(next);
            return true;
        }
    if (from!="program") { waiting.clear(); ask({}); }
    if (trouble.isEmpty() && startup.isEmpty() && submit && submit(all,from,pane,text)) return true;
    return finish(all, from, pane, text, trouble);
}

// Only the startup owner can supply an already-prepared opening scene.
// Client names are user-controlled, so they cannot grant this shortcut.
bool Line::takePrepared(const QString& text) {
    auto normal = std::exchange(submit, {});
    const auto accepted = take(text,"start");
    submit = std::move(normal);
    return accepted;
}

QString Line::outline() const {
    const auto star = bodies.empty() ? QString() : now(bodies[0].id, "class").section(',', 0, 0);
    return (state.file.isEmpty() ? "system " + state.seed : state.seed.section('/', -1)) + ", " + (star.isEmpty() || star == "none" ? QString() : "star " + star + ", ") + QString("%1 bodies").arg(bodies.size());
}

bool Line::finish(const QStringList& all, const QString& from, const QString& pane, const QString& typed, const QString& trouble,
                  const std::function<QString(QString&)>& prepared) {
    const auto* word = find(all[0]);
    // As one would type it, so that the history is a script.
    auto written = all;
    // What a window sets by itself is no command that somebody gave.
    if (const auto* k = all[0] == "set" ? Settings::find(all.value(1)) : nullptr; k && k->quiet && all.size() > 2) {
        QString said;
        const auto why = word->run(all, said);
        if (!why.isEmpty() && tell) tell({{"refused", why}, {"from", from}});
        return why.isEmpty();
    }
    if ((all[0] == "state" || all[0] == "why") && all.size() > 2) written[1] += "." + written.takeAt(2);
    const auto command = written.join(' ');
    if (pane.isEmpty() && from!="program") last = all[0]=="run" ? QString() : command; // an empty line repeats what somebody typed
    // Many small moves are one.
    if (all[0] == "pan" && !history.isEmpty() && history.last().startsWith("pan ") && !command.contains('+') && !command.contains('-')) history.last() = command;
    else if (all[0] == "set" && all.size() > 2 && !history.isEmpty() && history.last().startsWith("set " + all[1] + " ")) history.last() = command;
    else history << command;
    // Between the two states of its entry stands all that a command says, as text for
    // scripts. Who draws entries leaves that out.
    const auto hear = [&](const char* key, const QString& text) {
        if (!text.isEmpty() && tell) tell({{key, text}, {"from", from}});
    };
    answer = {};
    if (const auto e = entries.begin(all, command, pane, typed); tell) tell({{"entry", e}, {"from", from}});
    hear("line", command);
    runs = true, asides.clear();
    QString said, why;
    if (!trouble.isEmpty()) why = trouble;
    else if (prepared) why = prepared(said);
    else if (word) why = word->run(all, said);
    else if (!Ray::knows(all[0])) why = "There is no word " + all[0] + ". help lists them." + Ray::silent();
    else why = ray ? ray->run(command) : "Ray is not here.";
    hear("refused", why), hear("said", said);
    answer.refused = why, answer.notes = std::exchange(news, {});
    hear("said", answer.notes.join('\n'));
    runs = false, answer.notes = asides + answer.notes; // these have been heard already
    const auto kind = all[0];
    if (why.isEmpty() && answer.summary.isEmpty()) {
        if (kind != "show" && said.contains("\nbody ")) { // the figure shows what this table says
            if (kind == "at" || kind == "up") {
                const auto around = std::count_if(bodies.begin(), bodies.end(), [&](const auto& b) { return b.parent == state.at; });
                answer.summary = "looks at " + state.at + (around ? QString(", with %1 around it").arg(around) : QString());
            } else answer.summary = kind == "sort" ? "by " + QString(state.sort == "orbit" ? "orbit" : "gravity well") : outline();
            answer.details["text"] = said;
        } else if (kind == "help" && all.size() < 2) answer.summary = "all words", answer.details["text"] = said, answer.open = true;
        else if (kind == "set" && all.size() < 2) answer.summary = "all settings", answer.details["text"] = said, answer.open = true;
        else if (kind == "set" || kind == "unset") answer.summary = said.section('\n', 0, 0), answer.notes = said.section('\n', 1).split('\n', Qt::SkipEmptyParts) + answer.notes;
        else {
            answer.read(said);
            if (kind == "help" || (kind == "why" && pane != "values") || kind == "show") answer.open = true;
        }
        if (kind == "pan") {
            QMap<double, QString> around;
            for (const auto& b : bodies)
                if (b.parent == state.at) around[b.data["orbit"].toObject()["value"].toDouble()] = b.id;
            const auto names = around.values();
            if (!names.isEmpty()) answer.summary = "strip moved to " + names[std::clamp(int(this->from), 0, int(names.size()) - 1)];
        }
    }
    if (const auto e = entries.end(answer); tell) tell({{"entry", e}, {"from", from}});
    return why.isEmpty();
}

QString Line::help(const QStringList& about) const {
    if (about.isEmpty()) {
        QString text;
        for (const auto& w : words) text += w.usage.leftJustified(26) + "  " + helpOf(w) + "\n";
        return text + "\nSeparate commands with a semicolon. The final semicolon is optional.\nPress Tab to complete a command or argument. Press Enter on a blank line to repeat the last command.\nIf a command prompts for a missing argument, press Enter on a blank line to cancel.";
    }
    if (about[0] == "keys") return controls.listing();
    if (about[0] == "tool" && about.size() > 1) return tools.describe(about[1]);
    if (about[0] == "ray") return Ray::help();
    auto full = about;
    unalias(full);
    if (const auto* w = find(full[0])) return w->usage + "\n" + helpOf(*w);
    return Ray::knows(about[0]) ? Ray::help(about.join(' ')) : QString();
}

std::pair<std::string, std::vector<std::string>> Line::complete(const std::string& typed) const {
    const auto text = QString::fromStdString(typed);
    qsizetype offset = 0;
    while (offset < text.size()) {
        const auto end = nextSeparator(text, offset);
        if (end == text.size()) break;
        offset = end + 1;
    }
    if (offset) {
        auto [result, offers] = complete(text.mid(offset).toStdString());
        return {text.left(offset).toStdString() + result, offers};
    }
    const auto cut = text.lastIndexOf(' ') + 1;
    const auto head = text.left(cut), start = text.mid(cut);
    // An answer goes on with the command that waits, unless a whole one begins.
    auto done = split(head);
    if (done.size() == 1 && done[0] != "cd") unalias(done);
    else if (!done.isEmpty()) { // cd alone goes to the star, and here somebody goes on
        auto word = done.mid(0, 1);
        unalias(word), done = word.mid(0, word[0] == "at" ? 1 : word.size()) + done.mid(1);
    }
    if (!waiting.isEmpty() && (done.isEmpty() || !(find(done[0]) || Ray::knows(done[0])))) done = waiting + done;
    whole(done);
    const auto ofRay = [](const QString& what) {
        auto [all, offers] = Ray::complete(what.toStdString());
        if (offers.empty() && all != what.toStdString()) offers = Ray::complete(all).second; // the way ends here, but not at one name
        return std::pair{all, offers};
    };
    QStringList options;
    const auto* word = done.isEmpty() ? nullptr : find(done[0]);
    if (done.isEmpty()) options = names();
    else if (!word) return ofRay(text);
    else if (done[0] == "ray" && done.size() > 1) {
        const auto before = text.left(text.indexOf(done[1]));
        const auto [all, offers] = ofRay(text.mid(before.size()));
        return {before.toStdString() + all, offers};
    } else {
        const auto missing = word->missing(done).options;
        if (done.size() == 1 && word->takes != Takes::Nothing) options = offers(word->takes, start);
        options = word->takes == Takes::Place ? options + missing : missing + options; // where one is, a place is nearer than another body
        if (word->more) options << word->more(done, start);
        if (const auto dot = start.lastIndexOf('.'); word->name == "why" && done.size() == 1 && mapped(dot > 0 ? reach(start.left(dot)) : state.at)) options << start.left(dot + 1) + "map";
    }
    options.removeDuplicates();
    std::vector<std::string> like;
    QString common;
    for (const auto& o : options)
        if (o.startsWith(start)) {
            if (like.empty()) common = o;
            while (!o.startsWith(common)) common.chop(1);
            like.push_back(o.toStdString());
        }
    if (like.empty() && done.isEmpty() && !start.isEmpty())
        for (const auto& a : aliases())
            if (a.name.startsWith(start)) return {(a.name + (a.name == "cd" || a.name == "cat" || a.name == "man" ? " " : "")).toStdString(), {}};
    if (like.empty()) return {typed, {}};
    if (like.size() > 1) return {(head + common).toStdString(), like};
    // A space, if something has to come next, or can come after the word itself.
    bool on = false;
    if (done.isEmpty()) {
        const auto* w = find(common);
        on = w ? w->more || !w->missing({common}).question.isEmpty() : Ray::complete(common.toStdString()).first.ends_with(' ');
    } else if (!common.endsWith('/')) {
        auto next = done + QStringList{common};
        on = whole(next).isEmpty() && !word->missing(next).question.isEmpty();
    }
    return {(head + common + (on ? " " : "")).toStdString(), {}};
}
