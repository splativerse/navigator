#include "navigation.h"
#include <QApplication>
#include <QLabel>
#include <QJsonDocument>
#include <QTimer>
#include <QWheelEvent>

namespace {
void present(QStackedWidget* stack, QWidget* target) {
    if (stack->currentWidget() == target) return;
    const bool focused = stack->isAncestorOf(QApplication::focusWidget());
    stack->setFocusProxy(target);
    stack->setCurrentWidget(target);
    if (focused) target->setFocus();
}

QString properties(const QJsonObject& snapshot, const QString& id, bool focused) {
    auto item = snapshot["focus"].toObject();
    for (const auto key : {"children", "siblings"})
        for (const auto& row : snapshot[key].toArray())
            if (row.toObject()["id"] == id) item = row.toObject();
    const auto path = snapshot["path"].toArray();
    if (path.size() > 1 && path.at(path.size()-2).toObject()["id"] == id) {
        item = path.at(path.size()-2).toObject();
        item["span"] = snapshot["spans"].toArray().at(path.size()-2);
    }
    QStringList rows{focused ? "Focus" : "Selected", item["id"].toString(), item["kind"].toString(), ""};
    if (item["span"].toDouble() > 0) rows << "View width" << scope::distance(item["span"].toDouble()) << "";
    for (const auto key : {"morphology", "component", "phase", "ageGyr", "orbits", "asset"})
        if (item.contains(key)) rows << key << item[key].toVariant().toString() << "";
    if (item.contains("offset")) {
        rows << "Parent offset (m)";
        int i = 0;
        for (const auto& coord : item["offset"].toArray())
            rows << QString("xyz").mid(i++,1) + "   " + QString::number(coord.toDouble(),'g',5);
    }
    return rows.join('\n');
}
} // namespace

Navigation::Navigation(Link& source, Views views) : link(source), v(views) {
    const auto pick = [this](const QString& id) {
        if (!current.neighbor.isEmpty()) nearby({},false);
        select(id);
        if (current.atlas.isEmpty()) this->link.send(id,"selection");
    };
    const auto activate = [this](const QString& id) { open(id); };
    const auto local = [this] {
        Frame next;
        next.local = current.local;
        enter(next);
    };
    for (auto* strip : {v.system, v.spatial}) {
        strip->axis->activate = strip->axis->browse = activate;
        strip->axis->select = [this](int level) {
            Frame next;
            next.local = current.local;
            next.level = level;
            enter(next);
        };
    }
    v.overview->nearby.choose = v.space->nearby.choose = [this](const QString& id,bool open) { nearby(id,open); };
    v.drawing->selected = v.space->selected = pick;
    v.drawing->surfacePick = [this](const QString& id, const QString& spot) {
        select(id);
        if (current.atlas.isEmpty()) this->link.send(id + " " + spot,"selection");
    };
    v.facts->setTextFormat(Qt::PlainText);
    for (auto* pane : {v.diagram, v.map}) {
        pane->browse = activate;
        pane->back = local;
        pane->select = pick;
    }
    v.overview->back = v.comparison->back = local;
    v.comparison->reality->zoom = [this](QWheelEvent* e) { QApplication::sendEvent(v.space, e); };
    v.space->scopeChanged = [this](int level) {
        if (!current.atlas.isEmpty() || current.level == level) return;
        // Continuous zoom is a camera edit, not a series of history entries.
        current.level = level;
        current.selection.clear();
        show();
    };
    link.listeners.push_back([this](const QJsonObject& change) { event(change); });
    event({{"now", link.now}});
}

Navigation::Frame Navigation::capture() const {
    Frame saved = current;
    saved.column = v.drawing->column();
    saved.diagram = v.diagram->camera();
    saved.map = v.map->camera();
    saved.camera = v.space->camera();
    if (saved.camera && saved.camera->at != saved.local) saved.camera.reset();
    return saved;
}

// The previous system can be several local views back. Keep these entries
// available to Forward and leave the stacks alone until the session arrives.
int Navigation::previousSystemSteps() const {
    for (int steps = 1; steps <= past.size(); ++steps)
        if (past.at(past.size() - steps).system != current.system) return steps;
    return 0;
}

void Navigation::history(bool forward, int steps) {
    auto& from = forward ? future : past;
    if (restoring || steps <= 0 || from.size() < steps) return;
    acceptFrame = false;
    const auto& target = from.at(from.size() - steps);
    if (target.system != current.system) {
        restoring = Pending{forward,capture(),target,steps};
        return link.send("near " + target.system + " " + target.local,"system");
    }
    if (from.last().local != current.local) {
        restoring = Pending{forward, capture(), from.last()};
        return link.send("at " + restoring->destination.local, "system");
    }
    (forward ? past : future).append(capture());
    enter(from.takeLast(), true);
}

void Navigation::enter(Frame next, bool restore, bool zoom) {
    if (restoring) return;
    if (next.system.isEmpty()) next.system = current.system;
    const bool same = next.system == current.system && next.local == current.local && next.atlas == current.atlas && next.level == current.level;
    if (!restore && !same && !current.local.isEmpty()) {
        past.append(leaving ? *leaving : capture());
        if (past.size() > 64) past.removeFirst();
        future.clear();
    }
    const bool scaleChanged = current.level != next.level;
    acceptFrame = false;
    const bool crossing = current.system != next.system || current.local != next.local;
    const double column = crossing ? 0. : link.now["from"].toDouble();
    if (crossing || restore) v.drawing->endPan();
    leaving.reset();
    current = next;
    if (restore && next.column != column)
        link.send("pan " + QString::number(next.column, 'f', 2), "system");
    if (!current.atlas.isEmpty()) {
        v.diagram->display(current.atlas);
        v.map->display(current.atlas);
        if (restore) {
            v.diagram->restore(current.diagram);
            v.map->restore(current.map);
        }
    }
    if (restore && current.camera) v.space->restore(*current.camera);
    else if (scaleChanged || zoom || restore) v.space->focusScope(current.level);
    show();
}

void Navigation::open(const QString& id) {
    if (restoring || id.isEmpty()) return;
    if (!current.atlas.isEmpty()) {
        if (id == current.atlas["focus"].toObject()["id"]) return;
        static const QRegularExpression token("^[a-zA-Z0-9_][a-zA-Z0-9_.-]*\\z");
        if (token.match(id).hasMatch() && !link.now.value("graph").toObject()["pending"].toBool())
            link.send("graph browse " + id, "system");
    } else if (current.local != id) link.send("at " + id, "system");
    else {
        Frame next;
        next.local = id;
        enter(next, false, true);
    }
}

void Navigation::nearby(const QString& id, bool activate) {
    if (restoring) return;
    const auto field = link.now["neighborhood"].toObject();
    const auto host = field["hosts"].toObject()[id].toObject();
    if (activate) {
        if (id == current.system) return open(path().value(0));
        if (!id.isEmpty() && id == v.space->nearby.previous) return history(false, previousSystemSteps());
        if (id == "home" || !host.isEmpty()) link.send("near " + id,"system");
        return;
    }
    if (!id.isEmpty() && current.level == scope::local && !current.selection.isEmpty()) {
        select({});
        link.send({},"selection");
    }
    current.neighbor = id;
    v.overview->nearby.selected = v.space->nearby.selected = id;
    v.space->update();
    v.overview->update();
    if (id.isEmpty()) {
        present(v.details,v.values);
    } else {
        QStringList rows{"Selected system",id == "home" ? "Home" : id,""};
        if (id == current.system) rows << "Current system";
        if (!host.isEmpty()) {
            rows << "Star" << host["class"].toString() + (host["giant"].toBool() ? " giant" : "")
                 << QString::number(host["temperature"].toDouble(),'f',0) + " K";
        }
        for (const auto& point : field["points"].toArray()) {
            const auto a = point.toArray();
            if (a.at(0) != id) continue;
            rows << "" << "Distance" << scope::distance(scope::parsec * std::hypot(a[1].toDouble(),a[2].toDouble(),a[3].toDouble()));
            break;
        }
        rows << "" << (id == v.space->nearby.previous ? "Double-click to return to the previous view" : "Double-click to open");
        v.facts->setText(rows.join('\n'));
        present(v.details,v.facts);
    }
    controls();
}

void Navigation::event(const QJsonObject& change) {
    const auto key = change["changed"].toString();
    // The session publishes one coherent destination after its new bodies
    // and translated neighborhood have arrived. Keep cross-system history.
    if (change["switchHost"].toBool()) return;
    if (change.contains("switching")) {
        if (change["switching"].toBool()) {
            leaving = capture();
            return;
        }
        Frame next;
        next.local = link.now["at"].toString();
        next.system = link.now["neighborhood"].toObject()["current"].toString("home");
        const auto target = std::exchange(restoring,{});
        if (target && target->destination.system == next.system) {
            auto& from = target->forward ? future : past;
            auto& to = target->forward ? past : future;
            to.append(target->departure);
            for (int i = 1; i < target->steps; ++i) to.append(from.takeLast());
            from.removeLast();
            return enter(target->destination,true);
        }
        return enter(next,false,true);
    }
    if (key == "selection" && current.atlas.isEmpty() && change["sync"].toBool())
        select(change["to"].toString());
    if (restoring) {
        const auto entry = change["entry"].toObject();
        if (entry["done"].toBool() && entry["by"] == "system" &&
            (entry["command"] == "at " + restoring->destination.local ||
             entry["command"] == "near " + restoring->destination.system + " " + restoring->destination.local))
            restoring.reset(); // Completed without an at change, leave both stacks alone.
    }
    const bool initial = change.contains("now");
    if (initial || key == "seed" || key == "bodies") {
        past.clear();
        future.clear();
        restoring.reset();
        if (initial || key == "seed") {
            current = {};
            current.system = link.now["neighborhood"].toObject()["current"].toString("home");
            acceptFrame = initial;
        }
        current.local = link.now["at"].toString();
        current.selection.clear();
        show();
    }
    if (key == "at") {
        Frame next;
        next.local = link.now["at"].toString();
        const auto target = std::exchange(restoring, {});
        if (target && target->destination.local == next.local) {
            (target->forward ? future : past).removeLast();
            (target->forward ? past : future).append(target->departure);
            return enter(target->destination, true);
        }
        return enter(next);
    }
    if (key == "pinnedOrbit" || key == "pinTargets" || key == "shown" || key == "passage" || key == "canCross" || key == "loading" || key == "neighborhood")
        controls();
    if (!initial && key != "graph") return;
    const auto graph = link.now.value("graph").toObject();
    if (graph["pending"].toBool()) {
        acceptFrame = true;
        return;
    }
    const auto result = graph["result"].toObject();
    if (!acceptFrame || !result["children"].isArray() || result["path"].toArray().isEmpty() || !result["focus"].isObject()) return;
    Frame next;
    next.local = current.local;
    next.atlas = result;
    enter(next);
}

void Navigation::show() {
    const auto level = current.level;
    const bool atlas = !current.atlas.isEmpty();
    const int steps = previousSystemSteps();
    v.overview->nearby.previous = v.space->nearby.previous = steps ? past.at(past.size() - steps).system : QString();
    if (atlas) {
        present(v.summary, v.diagram);
        present(v.projection, v.map);
    } else {
        if (level == scope::local) {
            const bool hidden = v.summary->currentWidget() != v.drawing;
            present(v.summary, v.drawing);
            if (hidden) v.drawing->draw();
        } else {
            v.overview->showScope(level);
            present(v.summary, v.overview);
        }
        if (level == scope::reality) {
            v.comparison->showScope(level);
            present(v.projection, v.comparison);
        } else present(v.projection, v.space);
    }
    present(v.details, current.atlas.isEmpty() ? static_cast<QWidget*>(v.values) : v.facts);
    if (!atlas && (link.now.value("settings").toObject()["sync"] == "on" || link.now.value("settings").toObject()["follow"] == "on"))
        current.selection = link.now["selection"].toString();
    select(current.selection);
    if (!atlas) nearby(current.neighbor,false);
}

void Navigation::select(const QString& id) {
    if (current.atlas.isEmpty() && !current.neighbor.isEmpty() && !id.isEmpty()) nearby({},false);
    current.selection = id;
    if (current.atlas.isEmpty()) {
        v.drawing->highlight(id);
        v.space->highlight(id);
        v.values->highlight(id);
    } else {
        v.diagram->highlight(id);
        v.map->highlight(id);
        v.facts->setText(properties(current.atlas, id, id.isEmpty()));
    }
    for (auto* strip : {v.system, v.spatial}) {
        strip->frame(current.atlas, id);
        strip->axis->mark(current.level);
    }
    controls();
}

QStringList Navigation::path() const {
    QStringList ids;
    if (!current.atlas.isEmpty()) {
        for (const auto& node : current.atlas["path"].toArray()) ids << node.toObject()["id"].toString();
    } else {
        QHash<QString, QString> parent;
        for (const auto& body : link.now["bodies"].toArray()) {
            const auto node = body.toObject();
            parent.insert(node["id"].toString(), node["parent"].toString());
        }
        for (auto id = current.local; !id.isEmpty() && !ids.contains(id); id = parent.value(id)) ids.prepend(id);
    }
    return ids;
}

void Navigation::controls() {
    const auto ids = path();
    const bool atlas = !current.atlas.isEmpty();
    const bool wide = !atlas && current.level != scope::local;
    const QString parent = ids.value(ids.size()-2);
    // The browsed star is a possible destination. After departure only
    // the session's route identifies where Ray is going.
    const auto passage = link.now.value("passage").toObject();
    const auto state = passage["state"].toString();
    const auto host = passage["host"].toString();
    const auto browsing = link.now.value("neighborhood").toObject()["current"].toString();
    QString travel, command, hint;
    if (state=="flying") {
        travel = "Stop flight to " + host;
        command = "cross stop";
        hint = "Stop Ray here and save the crossing for restart.";
    } else if (state=="held") {
        travel = "Continue to " + host;
        command = "cross continue";
        hint = "Resume Ray's flight from the current position in space.";
    } else if (state=="arrived") {
        travel = "Ray at " + host;
        hint = "Choose a body and a view to go there in Ray.";
    } else if (!atlas && link.now.value("canCross").toBool() && !browsing.isEmpty() && browsing!="home") {
        travel = "Fly to " + browsing;
        command = "cross start";
        hint = "Ray is still at home. Start a flight to the system you are browsing.";
    }
    for (auto* strip : {v.system, v.spatial}) {
        auto* bar = strip->controls;
        for (auto* item : bar->actions()) {
            bar->removeAction(item);
            item->deleteLater();
        }
        bar->addAction("‹ Back", bar, [this] { history(false); })->setEnabled(!past.isEmpty());
        bar->addAction("Forward ›", bar, [this] { history(true); })->setEnabled(!future.isEmpty());
        const bool canRise = atlas ? !parent.isEmpty() : current.level < scope::reality;
        auto* up = bar->addAction("↑ Up",bar,[this,parent,wide] {
            if (!wide && !parent.isEmpty()) return open(parent);
            Frame next;
            next.local = current.local;
            next.level = wide ? scope::reality : scope::region;
            enter(next);
        });
        up->setEnabled(canRise);
        up->setToolTip(!canRise ? "Top of this hierarchy" : !wide && !parent.isEmpty() ?
            "Open parent  ·  " + parent : wide ? "Open Reality" : "Open Nearby stars");
        bar->addSeparator();
        const auto systems = link.now.value("systems").toArray();
        const bool hasAtlas = link.now.value("graph").toObject()["profile"] == "atlas";
        const bool canFind = link.now.value("canFindKinds").toBool();
        const bool canSearchNearby = !atlas && link.now["neighborhood"].toObject().contains("search");
        const auto shown = link.now.value("shown").toString();
        const bool canSurvey = !atlas && !shown.isEmpty() && link.now.value("canSurvey").toBool();
        if (atlas || hasAtlas || !systems.isEmpty() || canFind || canSearchNearby || canSurvey) {
            auto* explore = new QToolButton;
            explore->setText("Explore");
            explore->setPopupMode(QToolButton::InstantPopup);
            auto* menu = new QMenu(explore);
            if (canSurvey) {
                auto* survey = menu->addAction("Survey ground below Ray · " + shown, menu, [this,shown] {
                    if (link.now.value("shown") == shown) link.send("survey");
                });
                survey->setEnabled(!link.now.value("loading").toObject().contains("for"));
            }
            if (canSearchNearby) menu->addAction("Find nearby…", menu, [this] { v.findNearby(); });
            if (atlas) menu->addAction("Return to local system", menu, [this] { v.diagram->back(); });
            else if (hasAtlas) menu->addAction("Example atlas", menu, [this] { link.send("graph near any 0 0 0", "system"); });
            if (canFind)
                menu->addAction("Find worlds in 300 systems", menu, [this] { link.send("find 300 kinds"); });
            const auto pinned = link.now["pinnedOrbit"].toString();
            if (!wide && !atlas && link.now["pinTargets"].toArray().contains(current.local)
                && pinned != link.now["seed"].toString() + " / " + current.local)
                menu->addAction("Pin startup orbit around " + current.local, menu,
                                [this,id=current.local] { link.send("pin orbit " + id, "system"); });
            if (!pinned.isEmpty())
                menu->addAction("Clear startup pin · " + pinned, menu, [this] { link.send("pin clear", "system"); });
            if (!systems.isEmpty()) menu->addSection("Load system");
            for (const auto& system : systems) {
                const auto name = system.toString();
                static const QRegularExpression token("^[a-zA-Z0-9_][a-zA-Z0-9_.-]*\\z");
                if (!token.match(name).hasMatch()) continue;
                const auto title = name == "kinds" ? "Planet types" : name == "sun" ? "Solar system" : name;
                menu->addAction(title, menu, [this, name] { link.send("load " + name, "system"); });
            }
            explore->setMenu(menu);
            bar->addWidget(explore);
        }
        bar->addSeparator();
        if (!travel.isEmpty()) {
            if (command.isEmpty()) {
                auto* arrived = new QLabel(travel);
                arrived->setTextFormat(Qt::PlainText);
                arrived->setFont(bar->font());
                arrived->setToolTip(hint);
                bar->addWidget(arrived);
            } else {
                auto* action = bar->addAction(travel, bar, [this,command] { link.send(command,"system"); });
                action->setToolTip(hint);
                action->setEnabled(!link.now.value("loading").toObject().contains("for"));
            }
            bar->addSeparator();
        }
        if (wide) {
            bar->addAction("Current system", bar, [this] { open(path().value(0)); });
            if (!current.neighbor.isEmpty() && current.neighbor != current.system)
                bar->addAction((current.neighbor == v.space->nearby.previous ? "Return to " : "Open ") + current.neighbor,
                               bar,[this] { nearby(current.neighbor,true); });
            for (const auto& level : scope::levels)
                if (level.power == current.level) bar->addAction(level.name)->setEnabled(false);
            continue;
        }
        for (int i = 0; i < ids.size(); ++i) {
            const auto id = ids.at(i);
            const bool last = i == ids.size()-1;
            auto system = QFileInfo(link.now["seed"].toString()).completeBaseName();
            if (system.startsWith("kept-")) system.remove(0, 5);
            if (system == "kinds") system = "Planet types";
            if (system.isEmpty()) system = "Local";
            else if (system.front().isDigit()) system = "System " + system;
            if (!atlas && current.system != "home") system = "System " + current.system;
            const auto label = (i ? QString("›  ") : (atlas ? QString("Atlas") : system) + "  /  ") + id;
            if (last) {
                auto* focus = new QLabel(label);
                focus->setTextFormat(Qt::PlainText);
                focus->setFont(bar->font());
                focus->setMargin(4);
                bar->addWidget(focus);
            } else bar->addAction(label, bar, [this, id] { open(id); })->setToolTip("Open " + id);
        }
        // The session clears shown when the observer belongs to another
        // system. Never resolve an identically named body in that system.
        const auto here = link.now.value("shown").toString();
        if (!atlas && !here.isEmpty() && here != current.local) {
            bar->addSeparator();
            auto* locate = bar->addAction("Ray at " + here, bar, [this, here] {
                if (link.now.value("shown") == here && current.atlas.isEmpty()) open(here);
            });
            locate->setToolTip("Show " + here + " in Navigator. Leave Ray in place.");
            if (link.tell) QTimer::singleShot(0, locate, [this,bar,locate,here] {
                auto* button = bar->widgetForAction(locate);
                // Qt can park an inactive tab outside the top-level window.
                if (!button || button->visibleRegion().isEmpty()) return;
                const auto at = button->mapToGlobal(button->rect().center());
                link.tell(QJsonDocument(QJsonObject{{"locate",here},{"screen",QJsonArray{at.x(),at.y()}}}).toJson(QJsonDocument::Compact));
            });
        }
        if (atlas && !current.selection.isEmpty() && current.selection != ids.value(ids.size()-1)) {
            bar->addSeparator();
            bar->addAction("Open " + current.selection, bar, [this] { open(current.selection); });
        }
    }
}
