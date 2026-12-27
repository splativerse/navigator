#include "navigation.h"
#include <QApplication>
#include <QLabel>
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
    const auto pick = [this](const QString& id) { select(id); };
    const auto activate = [this](const QString& id) { open(id); };
    const auto local = [this] {
        Frame next;
        next.local = current.local;
        enter(next);
    };
    const auto compare = [this](int level) {
        comparison = level;
        show();
    };
    for (auto* strip : {v.system, v.spatial}) {
        strip->axis->activate = strip->axis->browse = activate;
        strip->axis->select = [this](int level) {
            Frame next;
            next.local = current.local;
            next.level = level;
            enter(next);
        };
        strip->axis->reference = compare;
    }
    v.drawing->selected = v.space->selected = pick;
    v.facts->setTextFormat(Qt::PlainText);
    for (auto* pane : {v.diagram, v.map}) {
        pane->browse = activate;
        pane->back = local;
        pane->select = pick;
    }
    for (auto* pane : {v.overview, v.comparison}) {
        pane->selectedPower = compare;
        pane->back = [this, local] {
            if (!comparison) return local();
            comparison.reset();
            show();
        };
    }
    v.comparison->reality->zoom = [this](QWheelEvent* e) {
        if (comparison) v.comparison->step(e->angleDelta().y() / 120);
        else QApplication::sendEvent(v.space, e);
    };
    v.space->scopeChanged = [this](int level) {
        if (!current.atlas.isEmpty() || comparison || current.level == level) return;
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
    saved.diagram = v.diagram->camera();
    saved.map = v.map->camera();
    saved.camera = v.space->camera();
    if (saved.camera && saved.camera->at != saved.local) saved.camera.reset();
    return saved;
}

void Navigation::history(bool forward) {
    auto& from = forward ? future : past;
    if (restoring || from.isEmpty()) return;
    acceptFrame = false;
    (forward ? past : future).append(capture());
    auto next = from.takeLast();
    if (next.local == current.local) return enter(next, true);
    restoring = next;
    link.send("at " + next.local, "system");
}

void Navigation::enter(Frame next, bool restore, bool zoom) {
    const bool same = next.local == current.local && next.atlas == current.atlas && next.level == current.level;
    if (!restore && !same && !current.local.isEmpty()) {
        past.append(capture());
        if (past.size() > 64) past.removeFirst();
        future.clear();
    }
    const bool scaleChanged = current.level != next.level;
    acceptFrame = false;
    comparison.reset();
    current = next;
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

void Navigation::event(const QJsonObject& change) {
    const auto key = change["changed"].toString();
    const bool initial = change.contains("now");
    if (initial || key == "seed" || key == "bodies") {
        past.clear();
        future.clear();
        restoring.reset();
        if (initial || key == "seed") {
            current = {};
            comparison.reset();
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
        if (target && target->local == next.local) return enter(*target, true);
        return enter(next);
    }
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
    const auto level = comparison.value_or(current.level);
    const bool atlas = !current.atlas.isEmpty() && !comparison;
    if (atlas) {
        present(v.summary, v.diagram);
        present(v.projection, v.map);
    } else {
        if (!comparison && level == scope::local) {
            const bool hidden = v.summary->currentWidget() != v.drawing;
            present(v.summary, v.drawing);
            if (hidden) v.drawing->draw();
        } else {
            v.overview->showScope(level);
            present(v.summary, v.overview);
        }
        if (comparison || level == scope::reality) {
            v.comparison->showScope(level);
            present(v.projection, v.comparison);
        } else present(v.projection, v.space);
    }
    present(v.details, current.atlas.isEmpty() ? static_cast<QWidget*>(v.values) : v.facts);
    select(current.selection);
}

void Navigation::select(const QString& id) {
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
        strip->axis->mark(comparison.value_or(current.level), comparison.has_value());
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
    for (auto* strip : {v.system, v.spatial}) {
        auto* bar = strip->controls;
        for (auto* item : bar->actions()) {
            bar->removeAction(item);
            item->deleteLater();
        }
        if (comparison) {
            bar->addAction("Done", bar, [this] { comparison.reset(); show(); });
            auto* width = bar->addAction("Compare widths   /   " + scope::distance(std::pow(10., *comparison)));
            width->setCheckable(true);
            width->setChecked(true);
            continue;
        }
        bar->addAction("‹ Back", bar, [this] { history(false); })->setEnabled(!past.isEmpty());
        bar->addAction("Forward ›", bar, [this] { history(true); })->setEnabled(!future.isEmpty());
        bar->addSeparator();
        if (atlas) bar->addAction("Local system", bar, [this] { v.diagram->back(); });
        else if (link.now.value("graph").toObject()["profile"] == "atlas")
            bar->addAction("Atlas", bar, [this] { link.send("graph near any 0 0 0", "system"); })->setToolTip("Browse the example atlas from its origin");
        bar->addAction("Compare", bar, [this] { comparison = 0; show(); });
        bar->addSeparator();
        if (wide) {
            bar->addAction("Return to " + current.local, bar, [this] { open(current.local); });
            for (const auto& level : scope::levels)
                if (level.power == current.level) bar->addAction(level.name)->setEnabled(false);
            continue;
        }
        if (ids.size() > 1)
            bar->addAction("↑ Up", bar, [this, ids] { open(ids.at(ids.size()-2)); })->setToolTip("Open " + ids.at(ids.size()-2));
        for (int i = 0; i < ids.size(); ++i) {
            const auto id = ids.at(i);
            const bool last = i == ids.size()-1;
            const auto label = (i ? "›  " : atlas ? "Atlas  /  " : "Local  /  ") + id;
            auto* crumb = bar->addAction(label);
            if (last) {
                crumb->setCheckable(true);
                crumb->setChecked(true);
                QObject::connect(crumb, &QAction::triggered, bar, [crumb] { crumb->setChecked(true); });
            } else QObject::connect(crumb, &QAction::triggered, bar, [this, id] { open(id); });
            crumb->setToolTip(last ? "Current focus" : "Open " + id);
        }
        if (!current.selection.isEmpty() && current.selection != current.local) {
            bar->addSeparator();
            bar->addAction("Open " + current.selection, bar, [this] { open(current.selection); });
        }
    }
}
