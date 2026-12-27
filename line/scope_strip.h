#pragma once
#include "graph_trail.h"
#include "scope.h"
#include <QMenu>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

// The same scope controls appear on the diagram and spatial views.
// The shortcut for the independent ruler also works in old dock layouts.
class ScopeStrip : public QWidget {
    const Look& look;
    QToolBar* bar;
    GraphTrail* trail;
    QToolButton* menu;
    std::vector<QAction*> stops;
  public:
    std::function<void(int)> select;
    ScopeStrip(Link& link, QWidget* view, const Look& style, QAction* ruler) : look(style), bar(new QToolBar), trail(new GraphTrail(link)), menu(new QToolButton) {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        layout->addWidget(bar);
        layout->addWidget(trail);
        layout->addWidget(view, 1);
        setFocusProxy(view);
        bar->setMovable(false);
        menu->setText("Scale");
        menu->setPopupMode(QToolButton::InstantPopup);
        auto* choices = new QMenu(menu);
        menu->setMenu(choices);
        bar->addWidget(menu);
        choices->addAction(ruler);
        choices->addSeparator();
        for (const auto& stop : scope::levels) {
            const auto choose = [this, power = stop.power] { if (select) select(power); };
            auto* item = bar->addAction(stop.name, this, choose);
            item->setCheckable(true);
            const QString description = stop.power == scope::local ? "Return to the current system" :
                QString("%1  /  %2 across").arg(stop.name, scope::distance(std::pow(10., stop.power)));
            item->setToolTip(description);
            choices->addAction(description, this, choose);
            stops.push_back(item);
        }
        mark(scope::local);
        refresh();
    }
    void mark(int level) {
        for (size_t i = 0; i < stops.size(); ++i) stops[i]->setChecked(scope::levels[i].power == level);
    }
    void refresh() {
        const int gap = std::max(2, int(letters::unit(look.small, look.scale) * 6));
        const auto style = QString("QToolBar {background:%1; border:0; border-bottom:1px solid %2; padding: 2px %4px; spacing:%4px;}"
                           "QToolButton {color:%3; background:%1; border:0; padding:%4px; border-bottom:1px solid %1;}"
                           "QToolButton:hover {color:%5; background:%2;} QToolButton:checked {color:%5; border-bottom-color:%6;}")
                           .arg(look.page, look.faint, look.thin, QString::number(gap), look.ink, look.accent);
        bar->setStyleSheet(style);
        trail->setStyleSheet(style + QString("QMenu::item:disabled {color:%1;}").arg(look.ink));
        trail->setFont(letters::font(look.small, look.scale));
        for (auto* button : bar->findChildren<QToolButton*>() + trail->findChildren<QToolButton*>()) {
            button->setFont(letters::font(look.small, look.scale));
            button->setCursor(Qt::PointingHandCursor);
        }
        menu->setStyleSheet(QString("QToolButton {padding-right:%1px; color:%2}").arg(gap + 14).arg(look.ink));
    }
};
