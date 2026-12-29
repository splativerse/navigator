// The application's window. It holds panes, and each is a view of the command
// line: it sends lines of text and draws what it hears. Qt does the rest.
#include "active.h"
#include "hud_modes.h"
#include "ball.h"
#include "settings.h"
#include "figure.h"
#include "light.h"
#include "loading.h"
#include "navigation.h"
#include "nearby_search.h"
#include "scale.h"
#include "scope_strip.h"
#include "reference.h"
#include <QLabel>
#include <QJsonDocument>
#include <QWidgetAction>
#include <QCursor>
#include <QStackedWidget>
#include <QWheelEvent>
#include "panes.h"
#include <QAction>
#include <QApplication>
#include <QCommandLineParser>
#include <QDockWidget>
#include <QFileInfo>
#include <QMainWindow>
#include <QLoggingCategory>
#include <QMenu>
#include <QMouseEvent>
#include <QPalette>
#include <QScreen>
#include <QStyle>
#include <QStyleHints>
#include <QTabBar>
#include <QVBoxLayout>
#include <QWindow>
#include <cstdio>
#include <utility>

int main(int argc, char** argv) {
    // Remarks of Qt about the desktop would write over the prompt in the terminal.
    QLoggingCategory::setFilterRules("qt.qpa.wayland.warning=false\nqt.qpa.services.warning=false");
    QApplication app(argc, argv);
    QCommandLineParser options;
    options.addOptions({{"socket", "The command line.", "file"}, {"draw", "The program that draws the figure.", "file"}, {"regions", "The one that says where the climates of a body meet: regions of splativerse/bodies.", "file"}, {"light", "The one that draws the light. Without it, spectrum.py beside the other.", "file"}, {"tell", "For tests: print what each pane shows."},
                        {"letters", "Pixels per pixel of a letter, for all text and for headings.", "small,large", "1,2"}, {"values", "Inspect the current focus on startup."}});
    options.process(app);
    Link link;
    if (options.isSet("tell")) link.tell = [](const QString& text) { printf("%s\n", qPrintable(text)), fflush(stdout); };
    if (!link.open(options.value("socket"))) return fprintf(stderr, "No command line at %s: %s\n", qPrintable(options.value("socket")), qPrintable(link.socket.errorString())), 2;
    auto remembered = link.first["settings"].toObject(); // also how this window was

    Look look;
    const auto px = [](double plain) { return int(std::lround(plain * letters::size)); };
    const auto dress = [&](const QString& mode) {
        const bool light = mode == "light" || (mode != "dark" && QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Light);
        const auto was = look;
        look = light ? Look{"light", "#ffffff", "#1a1a1a", "#707070", "#cdcdcd", "#b0341e"} : Look{"dark", "#07090d", "#d6d6cc", "#8b939e", "#3d4653", "#ff6b4a"};
        look.small = was.small, look.large = was.large, look.scale = was.scale;
        const QPalette rest{QColor(look.page)}; // scroll bars and menus
        app.setPalette(rest);
        app.setFont(letters::font(look.small,look.scale),"QMenu");
        const auto sheet = QString("QMainWindow, QDockWidget, QScrollArea, QLineEdit, Past, QTreeWidget, QLabel, FigurePane, LightPane, OrbitsPane, LinePane, ValuesPane { background: %1; color: %2; border: 0 }"
                                  "QMenu { background:%1; color:%2; border:1px solid %4; padding:%6px }"
                                  "QMenu::item { padding:%6px %8px; border-bottom:1px solid transparent }"
                                  "QMenu::item:selected { background:%4; color:%2; border-bottom-color:%5 }"
                                  "QMenu::item:disabled { color:%3 } QMenu::separator { height:1px; background:%4; margin:%6px }"
                                  "QLineEdit { placeholder-text-color: %3 } QLabel { color: %5 } QMainWindow::separator { background: %4; width: 1px; height: 1px }"
                                  "QTreeWidget::item:hover { background: %4; color: %2 } QDockWidget::title { background: %4; padding: 3px }"
                                  // The names of panes that lie behind each other, as the figure underlines the body one looks at.
                                  "QTabBar { background: %1; qproperty-drawBase: 0 } QTabBar::tab { background: %1; color: %3; border: 0; border-bottom: 1px solid %1; margin: %6px 0 %7px %8px; padding: %7px 0 }"
                                  "QTabBar::tab:selected { color: %2; border-bottom-color: %3 } QTabBar::tab:hover { color: %2 }"
                                  // The pane that gets the keys has the accent, and the others are gray.
                                  "QTabBar[active=\"true\"]::tab:selected { border-bottom-color: %5 } QLabel[rest=\"true\"] { color: %3 }")
                              .arg(look.page, look.ink, look.thin, look.faint, look.accent).arg(px(6)).arg(px(2)).arg(px(24));
        // A new sheet gives every widget its first font back, so the sizes come after it.
        if (sheet != app.styleSheet()) app.setStyleSheet(sheet);
        return look.mode != was.mode;
    };
    look.small = std::clamp(options.value("letters").section(',', 0, 0).toInt(), 1, 4), look.large = std::clamp(options.value("letters").section(',', 1).toInt(), 1, 4);
    look.scale = app.primaryScreen()->devicePixelRatio();
    // The setting, or what the screen needs: on one with many pixels and a scale
    // of 1 the letters would be too small to read. True if it is another size.
    const auto menus = QApplication::font("QMenu");
    QWidget* shown = nullptr; // the window, once it is on a screen
    const auto sizes = [&](const QString& wanted) {
        const auto* screen = shown && shown->windowHandle() ? shown->windowHandle()->screen() : QGuiApplication::primaryScreen();
        const bool fine = screen->devicePixelRatio() < 1.1 && (screen->physicalDotsPerInch() >= 130 || screen->size().height() >= 2000);
        const double size = wanted.isEmpty() ? fine ? 1.5 : 1 : wanted.toDouble();
        for (const char* of : {"QTabBar", "QToolTip"}) {
            auto font = menus;
            font.pointSizeF() > 0 ? font.setPointSizeF(menus.pointSizeF() * size) : font.setPixelSize(int(menus.pixelSize() * size));
            app.setFont(font, of);
        }
        return std::exchange(letters::size, size) != size;
    };
    sizes(remembered["size"].toString());
    dress(remembered["mode"].toString());

    QMainWindow window;
    window.setWindowTitle("Navigator");
    window.setDockNestingEnabled(true), window.setAnimated(false);
    Ball::program = options.value("regions");
    auto* drawing = new FigurePane(link, look, options.value("draw"));
    const QString beside = QFileInfo(options.value("draw")).path() + "/spectrum.py";
    auto* light = new LightPane(link, look, options.isSet("light") ? options.value("light") : beside);
    auto* space = new OrbitsPane(link, look);
    auto* line = new LinePane(link, look, options.value("draw"));
    auto* values = new ValuesPane(link, look);
    std::vector<QDockWidget*> panes;
    const auto pane = [&](const QString& name, QWidget* widget, Qt::DockWidgetArea area) {
        auto* dock = new QDockWidget(name);
        dock->setObjectName(name);
        dock->setWidget(widget);
        window.addDockWidget(area, dock);
        panes.push_back(dock);
        return dock;
    };
    auto* summary = new QStackedWidget;
    auto* overview = new ScalePane(link, look);
    summary->addWidget(drawing);
    summary->addWidget(overview);
    summary->setFocusProxy(drawing);
    auto* projection = new QStackedWidget;
    auto* comparison = new ScalePane(link, look, true);
    projection->addWidget(space);
    projection->addWidget(comparison);
    projection->setFocusProxy(space);
    auto* diagram = new ReferencePane(look, false);
    auto* map = new ReferencePane(look, true);
    summary->addWidget(diagram);
    projection->addWidget(map);
    auto* systemView = new ScopeStrip(link, summary, look);
    auto* spatialView = new ScopeStrip(link, projection, look);
    auto* opening = new Opening(link, look, systemView);
    auto* top = pane("Figure", systemView, Qt::TopDockWidgetArea);
    auto* spatial = pane("Orbits", spatialView, Qt::TopDockWidgetArea);
    auto* lighting = pane("Light", light, Qt::TopDockWidgetArea);
    auto* lower = new QWidget;
    auto* order = new QVBoxLayout(lower);
    order->setContentsMargins(0, 0, 0, 0), order->setSpacing(0);
    auto* loading = new LoadingStrip(link, look);
    auto* search = new NearbySearch(link, look);
    const auto low = [&] { return line->lowest() + loading->height() + (search->isHidden() ? 0 : search->sizeHint().height()); };
    order->addWidget(loading), order->addWidget(search), order->addWidget(line, 1);
    lower->setFocusProxy(line);
    auto* below = pane("Line", lower, Qt::BottomDockWidgetArea);
    auto* details = new QStackedWidget;
    auto* facts = new QLabel;
    facts->setMargin(12);
    facts->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    facts->setTextFormat(Qt::PlainText);
    facts->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    details->addWidget(values);
    details->addWidget(facts);
    details->setFocusProxy(values);
    // Property inspection lasts for one interaction. It never changes
    // the dock arrangement, including when restoring a pre-card layout.
    auto* inspection = new QMenu(&window);
    auto* properties = new QWidgetAction(inspection);
    properties->setDefaultWidget(details);
    inspection->addAction(properties);
    inspection->addAction("Close", inspection, &QMenu::close);
    below->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    // System, Spatial and Light lie behind each other, with their names above them.
    // The line gets the keys until somebody clicks into another pane.
    Active active(window, look);
    active.add(below, [line](bool is) { line->active(is); });
    active.add(top, [drawing](bool is) { drawing->active(is); });
    active.add(spatial, [space](bool is) { space->active(is); });
    active.add(lighting, [light](bool is) { light->active(is); });
    if (link.tell) active.told = [&](const QString& name) { link.tell("{\"active\":\"" + name + "\"}"); };
    link.typing = [&] { active.to(below); };
    // Tab completes words, so it cannot be Tab.
    auto* over = new QAction("Give the keys to the other pane", &window);
    over->setShortcut(Qt::Key_F6), over->setShortcutContext(Qt::ApplicationShortcut);
    window.addAction(over);
    QObject::connect(over, &QAction::triggered, &active, [&] { active.over(); });
    window.setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);
    window.tabifyDockWidget(top, spatial), window.tabifyDockWidget(spatial, lighting);
    top->setWindowTitle("system"), spatial->setWindowTitle("spatial"), lighting->setWindowTitle("optics && light");
    top->raise();
    QObject::connect(lighting, &QDockWidget::visibilityChanged, light, [light](bool is) { light->front(is); });
    QObject::connect(spatial, &QDockWidget::visibilityChanged, space, [space](bool is) { space->front(is); });
    const auto names = [&] {
        for (auto* bar : window.findChildren<QTabBar*>()) bar->setFont(letters::font(look.small, look.scale)), bar->setExpanding(false), bar->setFocusPolicy(Qt::NoFocus);
    };
    // A pane has a bar only while one moves panes about.
    bool bars = true;
    const auto show = [&](bool on) {
        if (bars == on) return;
        bars = on;
        for (auto* dock : panes) {
            auto* old = dock->titleBarWidget();
            dock->setTitleBarWidget(on ? nullptr : new QWidget);
            delete old;
        }
    };
    show(false);
    // The narrowest figure has to fit.
    window.resize(QSize(std::max(px(1280), int(figure::least * letters::unit(1, look.scale)) + 40), px(860)).boundedTo(window.screen()->availableSize() * .95));
    window.resizeDocks({top, below}, {window.height() - low(), low()}, Qt::Vertical);
    const auto first = window.saveState();

    // The line remembers the arrangement. Which panes are open stands there in words too,
    // so that somebody can change it by hand.
    const auto bytes = [&](const char* name) { return QByteArray::fromBase64(remembered[name].toString().toLatin1()); };
    const bool known = window.restoreGeometry(bytes("window")) && window.restoreState(bytes("arrangement"));
    auto open = remembered["panes"].toString().split(' ', Qt::SkipEmptyParts);
    if (open.removeAll("Scale") && !open.contains("Figure")) open << "Figure";
    if (!open.isEmpty())
        for (auto* dock : panes)
            if (dock->isHidden() == open.contains(dock->objectName())) dock->setVisible(dock->isHidden());
    // Qt restores the previous tab order as part of the dock arrangement.
    // Reorder the old default group only, leaving separate windows alone.
    if (known) QTimer::singleShot(0, &window, [&window, lighting] {
        for (auto* tabs : window.findChildren<QTabBar*>())
            for (int i = 1; i + 1 < tabs->count(); ++i)
                if (tabs->tabText(i - 1) == "system" && tabs->tabText(i) == lighting->windowTitle() && tabs->tabText(i + 1) == "spatial")
                    tabs->moveTab(i + 1, i);
    });
    int previousHeight = 0;
    const auto openSearch = [&] {
        if (search->isHidden()) previousHeight = below->height();
        below->show();
        below->raise();
        search->open();
        const int height = std::min(window.height() / 2, low() + line->lowest() / 2);
        if (!below->isFloating() && below->height() < height)
            window.resizeDocks({top, below}, {window.height() - height, height}, Qt::Vertical);
    };
    search->closed = [&] {
        if (previousHeight && !below->isFloating())
            window.resizeDocks({top, below}, {window.height() - previousHeight, previousHeight}, Qt::Vertical);
        line->setFocus();
    };
    Navigation navigation(link, {systemView, spatialView, summary, projection, details, drawing, space,
                                 values, overview, comparison, diagram, map, facts, openSearch});
    overview->reality->previewChanged = [comparison](const QString& value) { comparison->reality->preview(value); };
    comparison->reality->previewChanged = [overview](const QString& value) { overview->reality->preview(value); };
    link.showView = [&](const QString& id, Link::View view) {
        const bool toSpace = view == Link::View::Spatial;
        auto* dock = toSpace ? spatial : top;
        dock->show();
        dock->raise();
        active.to(dock);
        if (toSpace) space->openFramed(id);
        else if (link.now["at"] != id) link.send("at " + id, "system");
    };
    link.inspect = [&](const QString& id) {
        values->highlight(id);
        details->setMinimumSize(QSize(px(322),px(386)).boundedTo(window.screen()->availableSize() * .75));
        inspection->popup(QCursor::pos());
        if (link.tell) link.tell(QJsonDocument(QJsonObject{{"inspect", id}}).toJson(QJsonDocument::Compact));
    };
    below->show(); // the line is the program, so it is always there
    QTimer keep;
    keep.setSingleShot(true), keep.setInterval(300);
    keep.callOnTimeout(&window, [&] {
        QStringList open;
        for (const auto* dock : panes)
            if (!dock->isHidden()) open << dock->objectName();
        for (const auto& [name, value] : {std::pair{"panes", open.join(' ')}, {"arrangement", QString::fromLatin1(window.saveState().toBase64())}, {"window", QString::fromLatin1(window.saveGeometry().toBase64())}})
            if (remembered[name].toString() != value) remembered[name] = value, link.send(QString("set ") + name + " " + value);
        if (link.tell) link.tell(QString("{\"panes\":\"%1\",\"figure\":%2}").arg(open.join(' ')).arg(top->width()));
    });
    struct Changes : QObject {
        QTimer& keep;
        explicit Changes(QTimer& k) : keep(k) {}
        bool eventFilter(QObject*, QEvent* e) override {
            if (e->type() == QEvent::Resize || e->type() == QEvent::Show || e->type() == QEvent::Hide) keep.start();
            return false;
        }
    } changes(keep);
    window.installEventFilter(&changes);
    for (auto* dock : panes) {
        dock->installEventFilter(&changes);
        QObject::connect(dock, &QDockWidget::dockLocationChanged, &keep, [&] { keep.start(); });
        QObject::connect(dock, &QDockWidget::visibilityChanged, &keep, [&] { keep.start(); }); // another tab
    }

    QByteArray together; // the arrangement before all panes went to the desktop
    QSize size;
    // A new size right after a menu can get lost, since the desktop answers the
    // end of the menu with the old one. And the sizes in an arrangement count
    // only in a window that is large enough. So one thing after the other.
    const auto back = [&](const QByteArray& to) {
        show(false);
        window.restoreState(to);
        if (std::exchange(together, {}).isEmpty() || window.isMaximized() || window.isFullScreen()) return;
        QTimer::singleShot(200, &window, [&] { window.resize(size); });
        QTimer::singleShot(400, &window, [&window, to] { window.restoreState(to); });
    };
    drawing->trouble = [&](const QString& why) { opening->finish(); line->note(why); };
    light->trouble = [&](const QString& why) { line->note(why); };
    // What a pane shows has to fit without scroll bars: the border above the line
    // moves down for it, and if that is not enough the window grows, as far as the
    // screen goes. Neither ever gets smaller by itself, or all would jump with each
    // body, and a border that somebody has dragged stays where it is.
    struct Hand : QObject {
        bool dragged = false;
        bool eventFilter(QObject* of, QEvent* e) override {
            // The borders between the panes belong to the window itself.
            if (e->type() == QEvent::MouseMove && of->isWidgetType() && static_cast<QMouseEvent*>(e)->buttons() & Qt::LeftButton) dragged = true;
            return false;
        }
    } hand;
    window.installEventFilter(&hand);
    QHash<QWidget*, QSize> wants;
    bool widened = false;
    int tries = 0;
    std::function<void()> once;
    const std::function<void()> fit = [&] {
        for (auto* dock : {top, lighting}) {
            const QSize size = wants.value(dock);
            if ((dock == top && !drawing->isVisible()) || size.isEmpty() || hand.dragged || search->isVisible() || dock->isFloating() || dock->visibleRegion().isEmpty()) continue;
            const auto screen = window.screen()->availableSize() * .95;
            const bool fixed = window.isMaximized() || window.isFullScreen();
            // First the width: a figure has a least one, and the bar at its right side.
            const int bar = window.style()->pixelMetric(QStyle::PM_ScrollBarExtent) + 2, lacks = size.width() + bar - dock->width();
            const int wide = lacks > 4 ? lacks + 8 : 0; // it takes what room there is, so only a real lack counts
            if (wide && !std::exchange(widened, true)) {
                if (!fixed) window.resize(std::min(window.width() + wide, std::max(window.width(), screen.width())), window.height());
                QTimer::singleShot(100, &window, once); // with the sizes that came of it
                return;
            }
            widened = false;
            const int needs = size.height() + (dock == top ? systemView->height() - summary->height() : 0) + 1 + (wide ? bar : 0), more = needs - dock->height(), rest = below->isFloating() ? 0 : below->height();
            if (more <= 0) continue;
            const int grown = fixed ? 0 : std::clamp(more - std::max(0, rest - low()), 0, std::max(0, screen.height() - window.height()));
            const int line = std::max(low() * 2 / 3, rest + grown - more), both = dock->height() + rest + grown;
            const int tabs = window.height() - dock->height() - rest; // Qt counts the row of names as a part of the upper pane
            window.resizeDocks({dock, below}, {both - line + std::max(0, tabs), line}, Qt::Vertical);
            if (grown) window.resize(window.width(), window.height() + grown);
            // The desktop gives a window its size later, and then the border may stand elsewhere.
            if (tries++ < 3) QTimer::singleShot(100, &window, once);
            return;
        }
        tries = 0;
    };
    once = fit;
    drawing->drawn = [&, fit](const QSize& size) { opening->finish(); wants[top] = size, tries = 0, QTimer::singleShot(0, &window, fit); };
    light->drawn = [&, fit](const QSize& size) { wants[lighting] = size, tries = 0, QTimer::singleShot(0, &window, fit); };
    for (auto* dock : {top, lighting}) QObject::connect(dock, &QDockWidget::visibilityChanged, &window, [&window, fit](bool is) { if (is) QTimer::singleShot(0, &window, fit); });
    comparison->more = overview->more = drawing->more = light->more = space->more = line->more = [&](QMenu& menu) {
        const auto toggle = [&](QString setting, QString label) {
            auto* a = menu.addAction(label);
            a->setCheckable(true);
            const auto fallback = setting == "night" ? Settings::nightDefault : "off";
            a->setChecked(link.now["settings"].toObject()[setting].toString(fallback) == "on");
            QObject::connect(a,&QAction::triggered,&window,[&,setting](bool on) {
                link.send("set " + setting + (on ? " on" : " off"),"window");
            });
        };
        toggle("follow","Follow Ray");
        toggle("sync","Sync selection both ways");
        if (!link.now["illumination"].toObject()[link.now["at"].toString()].toArray().isEmpty())
            toggle("night","Hatch night on globe and map");
        if (link.now["running"].toBool() && link.now["canHud"].toBool()) {
            auto* hud = menu.addMenu("Ray HUD");
            if (link.now["canStandpoint"].toBool()) {
                auto* layer = hud->addMenu("Standpoint");
                layer->addAction("Show", [&] { link.send("ray overlay standpoint on","window"); });
                layer->addAction("Hide", [&] { link.send("ray overlay standpoint off","window"); });
                hud->addSeparator();
            }
            for (const auto& mode : hudModes()) {
                if (mode == "solid") hud->addSeparator();
                hud->addAction(mode.left(1).toUpper() + mode.mid(1), [&, mode] { link.send("ray hud " + mode, "window"); });
            }
        }
        auto* arrange = menu.addMenu("Panes");
        for (auto* dock : panes)
            if (dock != below) arrange->addAction(dock->toggleViewAction());
        arrange->addSeparator();
        arrange->addAction(over);
        auto* move = arrange->addAction("Move them about", [&](bool on) { show(on); });
        move->setCheckable(true), move->setChecked(bars);
        // Every pane on the desktop, and the line alone in this window. The
        // panes keep their bars then, or one could not take hold of them.
        auto* apart = arrange->addAction("All on the desktop", [&](bool on) {
            if (on) {
                together = window.saveState(), size = window.size();
                show(true);
                for (auto* dock : panes)
                    if (dock != below && !dock->isHidden()) dock->setFloating(true);
                QTimer::singleShot(200, &window, [&] { if (!together.isEmpty()) window.resize(window.width(), low() + 30); });
            } else
                back(QByteArray(together));
        });
        apart->setCheckable(true), apart->setChecked(!together.isEmpty());
        arrange->addAction("As at first", [&] {
            hand.dragged = false;
            back(first);
            QTimer::singleShot(600, &window, fit); // after the sizes that come back
        });
    };
    line->grow = [&] { hand.dragged = true, window.resizeDocks({top, below}, {window.height() / 2, window.height() / 2}, Qt::Vertical); }; // and the figure does not take it back
    active.invoke = [&](const QString& key, const QString& action) {
        if (action != ":compact" && action != ":expand") return link.send(key,"key");
        active.to(below);
        hand.dragged = true;
        const int height = action == ":expand" ? window.height()/2 : low();
        window.resizeDocks({top,below},{window.height()-height,height},Qt::Vertical);
    };
    active.shortcuts = link.now.value("bindings").toObject();
    link.listeners.push_back([&](const QJsonObject& o) {
        if (o["changed"] == "bindings" || o.contains("now")) active.shortcuts = link.now.value("bindings").toObject();
    });
    const auto again = [&] {
        const auto settings = link.now.value("settings").toObject(remembered); // until the line has said more
        const bool other = sizes(settings["size"].toString());
        if (!dress(settings["mode"].toString()) && !other) return;
        systemView->refresh(), spatialView->refresh();
        for (auto* pane : {overview, comparison}) pane->reality->refresh(), pane->update();
        facts->setFont(letters::font(look.small, look.scale));
        facts->setStyleSheet(QString("color:%1; background:%2").arg(look.ink,look.page));
        diagram->update(), map->update();
        names(), line->resized(), values->resized(), loading->resized(), search->refresh();
        drawing->draw(), light->draw(), space->update();
        if (!other) return;
        hand.dragged = false; // the panes fit again once the figures have the new size
        if (lower->height() < low()) window.resizeDocks({top, below}, {window.height() - low(), low()}, Qt::Vertical);
        if (link.tell) link.tell(QString("{\"size\":%1}").arg(letters::size));
    };
    // By keys in the whole window, and with Ctrl and the wheel in the line.
    const auto larger = [&](int quarters) {
        const double to = std::clamp(std::round(letters::size * 4) + quarters, 4., 12.) / 4;
        if (to != letters::size) link.send("set size " + QString::number(to), "line");
    };
    line->sized = larger;
    for (const auto& [keys, quarters] : {std::pair{QList<QKeySequence>{QKeySequence("Ctrl++"), QKeySequence("Ctrl+=")}, 1}, {{QKeySequence("Ctrl+-")}, -1}, {{QKeySequence("Ctrl+0")}, 0}}) {
        auto* key = new QAction(&window);
        key->setShortcuts(keys), key->setShortcutContext(Qt::ApplicationShortcut);
        window.addAction(key);
        QObject::connect(key, &QAction::triggered, &window, [&, quarters] { quarters ? larger(quarters) : link.send("set size none", "line"); });
    }
    link.listeners.push_back([&](const QJsonObject& o) {
        if (o["changed"].toString() == "settings") again();
    });
    QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, &window, again);
    window.show();
    names();
    shown = &window;
    QObject::connect(window.windowHandle(), &QWindow::screenChanged, &window, again), again();
    active.to(below);
    link.hear();
    if (options.isSet("values")) QTimer::singleShot(0, &window, [&] { link.inspect(link.now["at"].toString()); });
    return app.exec();
}
