#pragma once
#include "panes.h"
#include <QFileInfo>
#include <QJsonArray>
#include <QMenu>
#include <QRegularExpression>
#include <QToolBar>
#include <QToolButton>

// A profile may describe a different world from the generated system.
// Show only relationships actually returned by the inspection service.
class GraphTrail : public QToolBar {
    Link& link;
    bool pinned = false;

    void inspect(QAction* item, const QJsonObject& node, const QString& asset) {
        auto* popup = new QMenu(this);
        popup->setAttribute(Qt::WA_DeleteOnClose);
        const QString id = node["id"].toString(), kind = node["kind"].toString();
        popup->addSection(kind + "  /  " + id);
        for (const auto& edge : node["references"].toArray()) {
            const auto ref = edge.toObject();
            popup->addAction(ref["name"].toString() + "  →  " + ref["target"].toString())->setEnabled(false);
        }
        if (!asset.isEmpty()) popup->addAction(asset)->setEnabled(false);
        // A graph identifier may be arbitrary text. Only forward single
        // command tokens to the line, never a file or the asset string.
        static const QRegularExpression token("^[a-zA-Z0-9_][a-zA-Z0-9_.-]*\\z");
        if (token.match(id).hasMatch()) {
            if (link.now.value("graph").toObject()["profile"] == "atlas")
                popup->addAction("Browse here", this, [this, id] { link.send("graph browse " + id, "system"); });
            popup->addAction("Inspect path", this, [this, id] { link.send("graph path " + id, "system"); });
            if (kind == "scene")
                popup->addAction("Resolve scene", this, [this, id] { link.send("graph resolve " + id, "system"); });
        }
        popup->popup(mapToGlobal(actionGeometry(item).bottomLeft()));
    }

    void display(const QJsonObject& graph) {
        if (graph["pending"].toBool()) return;
        for (auto* item : actions()) {
            removeAction(item);
            item->deleteLater();
        }
        const auto result = graph["result"];
        const auto route = result.isArray() ? result.toArray() : result.toObject()["path"].toArray();
        if (route.isEmpty()) return hide();
        const auto source = result.toObject()["source"].toObject();
        const auto profile = QFileInfo(graph["profile"].toString()).fileName();
        auto* title = addAction("Graph  /  " + profile);
        title->setToolTip("Hide the inspected path");
        connect(title, &QAction::triggered, this, &QWidget::hide);
        for (const auto& entry : route) {
            const auto node = entry.toObject();
            const auto id = node["id"].toString();
            const auto asset = source["id"] == id && source["property"] == "asset" ? source["value"].toString() : QString();
            auto* item = addAction("> " + id);
            item->setToolTip(node["kind"].toString() + "  /  " + id);
            connect(item, &QAction::triggered, this, [this, item, node, asset] { inspect(item, node, asset); });
        }
        for (auto* button : findChildren<QToolButton*>()) {
            button->setFont(font());
            button->setCursor(Qt::PointingHandCursor);
        }
        show();
    }

  public:
    void pin(bool enabled) {
        pinned = enabled;
        if (enabled) display(link.now.value("graph").toObject());
        else hide();
    }
    explicit GraphTrail(Link& session) : link(session) {
        setMovable(false);
        hide();
        link.listeners.push_back([this](const QJsonObject& event) {
            if (pinned || (!event.contains("now") && event["changed"] != "graph")) return;
            const auto graph = link.now.value("graph").toObject();
            if (!graph["result"].toObject().contains("focus")) display(graph);
        });
    }
};
