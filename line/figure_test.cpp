// Clicks into the figure of a system as somebody would, without a display. The
// figure is the real one. figure_test NAVIGATOR.PY SYSTEM.jsonl [PICTURE]
#include "panes.h"
#include "ball.h"
#include "card.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLocalServer>
#include <QMouseEvent>
#include <QMenu>
#include <QScrollArea>
#include <QTreeWidget>
#include <cstdio>

int main(int argc, char** argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    Ball::program = qEnvironmentVariable("BODIES_REGIONS");
    int bad = 0;
    const auto check = [&](bool good, const QString& what) { good ? void() : void((++bad, printf("wrong: %s\n", qPrintable(what)))); };
    const auto until = [&](auto ready) {
        QElapsedTimer time;
        for (time.start(); !ready();) {
            if (time.elapsed() > 20000) return false;
            app.processEvents(QEventLoop::AllEvents, 20);
        }
        return true;
    };
    QFile file(argv[2]);
    if (!file.open(QIODevice::ReadOnly)) return printf("no system\n"), 1;
    QJsonArray bodies;
    while (!file.atEnd())
        if (const auto o = QJsonDocument::fromJson(file.readLine()).object(); o.contains("id")) bodies.append(o);

    QLocalServer server;
    server.listen(QString("figure-test-%1").arg(app.applicationPid()));
    Link link;
    link.socket.connectToServer(server.fullServerName());
    if (!link.socket.waitForConnected(5000) || !server.waitForNewConnection(5000)) return printf("no socket\n"), 1;
    auto* line = server.nextPendingConnection();
    QStringList heard;
    QObject::connect(line, &QLocalSocket::readyRead, [&] { while (line->canReadLine()) heard << QString::fromUtf8(line->readLine()).trimmed(); });

    const Look look{"dark", "#07090d", "#d6d6cc", "#8b939e", "#3d4653", "#ff6b4a"};
    FigurePane pane(link, look, argv[1]);
    QJsonObject card;
    QString shows; // of which body the figure is
    int places = 0; // the star has many, p4 few. A figure of p4 can still come when the line is at the star again
    link.tell = [&](const QString& text) {
        const auto o = QJsonDocument::fromJson(text.toUtf8()).object();
        if (o.contains("card")) card = o;
        else if (o.contains("shows")) shows = o["shows"].toString(), places = o["places"].toInt();
    };
    pane.resize(1700, 850), pane.show();
    QString inspected, viewed;
    link.showView = [&](const QString& id, Link::View to) {
        viewed = id + (to == Link::View::Spatial ? " spatial" : " system");
    };
    link.inspect = [&](const QString& id) { inspected = id; };
    link.now = {{"at", "star"}, {"seed", "190"}, {"sort", "well"}, {"from", 0}, {"bodies", bodies}, {"worlds", QJsonObject{{"p12", QJsonArray{"coast", "orbit", "home"}}}}, {"paints", true}};
    for (const auto& l : link.listeners) l({{"now", link.now}});
    check(until([&] { return shows == "star" && places > 30; }), "no figure");
    // Deliver the new focus before the host rows, as can happen when
    // the command socket splits a nearby system update.
    QString failure;
    pane.trouble = [&](const QString& reason) { failure = reason; };
    link.now["at"] = "away";
    for (const auto& listener : link.listeners) listener({{"changed", "at"}, {"to", "away"}});
    pane.draw();
    auto next = bodies;
    for (auto row : next) {
        auto b = row.toObject();
        if (b["id"] == "p12") b["id"] = "away";
        if (b["parent"] == "p12") b["parent"] = "away";
        row = b;
    }
    link.now["bodies"] = next;
    for (const auto& listener : link.listeners) listener({{"changed","bodies"},{"to",next}});
    check(until([&] { return shows == "away" || !failure.isEmpty(); }) && failure.isEmpty(),
          "mixed system preview " + failure);
    link.now["at"] = "star";
    link.now["bodies"] = bodies;
    for (const auto& listener : link.listeners) listener({{"now", link.now}});
    check(until([&] { return shows == "star" && places > 30; }), "return to home figure");
    auto* page = pane.findChild<QScrollArea*>()->widget();

    const auto click = [&](QPointF at) {
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent e(type, at, page->mapToGlobal(at), Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(page, &e);
        }
        card = {}, page->grab(); // this paints it now
    };
    const auto escape = [&] {
        QKeyEvent e(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(&pane, &e), card = {}, page->grab();
    };
    const auto names = [&] { QStringList all; for (const auto& w : card["ways"].toArray()) all << w.toObject()["way"].toString(); return all.join(" "); };
    const auto way = [&](const QString& name) {
        for (const auto& w : card["ways"].toArray())
            if (const auto o = w.toObject(); o["way"] == name) return QPointF(o["x"].toDouble(), o["y"].toDouble());
        return QPointF(-1, -1);
    };
    // Where the figure has a body: the first point that opens its card.
    const auto find = [&](const QString& id) {
        for (int y = 144; y < 244; y += 8)
            for (int x = 40; x < page->width(); x += 8) {
                click(QPointF(x, y));
                const bool found = card["card"] == id;
                if (found) return QPointF(x, y);
                if (!card.isEmpty()) escape();
            }
        check(false, id + " cannot be hit");
        return QPointF(-1, -1);
    };
    const auto destination = card::destinations(link, "p12", "31.1234567 N 14 W");
    check(destination.size() == 2 && destination[0].name == "Travel here" && destination[0].line == "go p12 31.1234567 N 14 W"
          && destination[1].line == destination[0].line + " orbit", "a point keeps its coordinates in both travel actions");
    const auto p12 = find("p12");
    check(names() == "Open Spatial view Inspect Travel in Ray", "p12 offers: " + names());
    if (argc > 3) pane.grab().save(argv[3]);
    escape();
    check(card.isEmpty(), "Esc does not close the card");
    click(p12), click(way("Spatial view"));
    check(viewed == "p12 spatial" && heard.isEmpty(), "switch to the selected object in Spatial");
    click(way("Inspect"));
    check(inspected == "p12" && heard.isEmpty(), "inspect without travelling");
    click(way("Travel in Ray"));
    auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    check(menu && menu->actions().size() == 3 && heard.isEmpty(), "only a destination moves the observer");
    if (menu && menu->actions().size() == 3) menu->actions()[1]->trigger(), menu->close();
    escape();
    check(until([&] { return !heard.isEmpty(); }) && heard.size() == 1 && heard[0].endsWith("go p12 orbit") && card.isEmpty(), "a click on the orbit sends: " + heard.join(", "));

    const auto p4 = find("p4");
    check(names() == "Open Spatial view Inspect", "a giant that Ray cannot show offers: " + names());
    // Another place closes it.
    click(QPointF(page->width() - 4, 4));
    check(card.isEmpty(), "a click beside the card does not close it");
    click(p4), link.now["at"] = "p4";
    for (const auto& l : link.listeners) l({{"changed", "at"}, {"to", "p4"}});
    card = {}, page->grab();
    check(until([&] { return shows == "p4" && places < 30; }) && card.isEmpty(), "a card stays while the figure goes elsewhere");
    link.now["at"] = "star", link.now["paints"] = false;
    for (const auto& l : link.listeners) l({{"changed", "at"}, {"to", "star"}});
    check(until([&] { return shows == "star" && places > 30; }), "the figure does not come back");
    const auto there = find("p4"); // in this picture, which is another one than before
    check(names() == "Open Spatial view Inspect", "without a program that draws bodies it offers: " + names());
    // While the line asks for a body, a click is the answer.
    escape(), heard.clear();
    link.now["asks"] = "body", click(there);
    const bool answers = until([&] { return heard.contains("p4"); }); // the line of an earlier click may come first
    check(answers && card.isEmpty(), "a click does not answer: " + heard.join(", "));

    // Pick a site without a Ray connection. Its commands must agree on
    // coordinates and the read-only action must preserve the selection.
    link.now.remove("asks");
    link.now["at"] = "p12";
    // The fixture contains authored values only. Supply the resolved sea
    // fraction as a real session would, with and without its terrain probe.
    for (qsizetype i = 0; i < bodies.size(); ++i) {
        auto row = bodies[i].toObject();
        if (row["id"] != "p12") continue;
        row["sea"] = QJsonObject{{"value",.11}};
        bodies[i] = row;
    }
    link.now["bodies"] = bodies;
    check(card::inspections(link,"p12","1 2").size() == 1, "no shoreline shortcut without probe");
    link.now["settings"] = QJsonObject{{"atlas", "open"}, {"atlas-with-others", "open"}};
    for (const auto& l : link.listeners) l({{"changed","at"},{"to","p12"}});
    check(until([&] { return shows == "p12"; }), "no p12 map");
    check(until([&] { return heard.contains("@site-capabilities"); }), "map asks about site capabilities");
    QString picked;
    pane.surfacePick = [&](const QString& id, const QString& spot) {
        pane.highlight(id);
        picked = id + " " + spot;
    };
    for (int y = 50; picked.isEmpty() && y < page->height(); y += 50)
        for (int x = 50; picked.isEmpty() && x < page->width(); x += 50)
            click({double(x), double(y)});
    check(!picked.isEmpty() && names().contains("Inspect site"), "point offers inspection");
    check(!names().contains("Sample 100 m radius"), "pending capability offers only point inspection");
    link.now["canSampleShore"] = true;
    for (const auto& l : link.listeners) l({{"changed","canSampleShore"},{"to",true}});
    check(until([&] { return names().contains("Sample 100 m radius"); }), "refresh the open card when the probe completes");
    if (argc > 4) pane.grab().save(argv[4]);
    if (!picked.isEmpty()) {
        const auto spot = picked.mid(4);
        const auto command = card::inspections(link,"p12",spot).front().line;
        check(command == "site " + picked, "menu keeps the selected position");
        heard.clear();
        click(way("Inspect site"));
        check(until([&] { return heard.contains("@system " + command); }), "inspect from the card");
        check(names().contains("Sample 100 m radius"), "selected site offers a footprint");
        click(way("Sample 100 m radius"));
        check(until([&] { return heard.contains("@system " + command + " within 100"); }), "sample the selected footprint");
        check(names().contains("Inspect site") && !heard.join(' ').contains("go "), "inspect without moving");
    }

    // The inspector separates an unsupported case, a genuine zero and a
    // value the provider never offered. Labels still address graph keys.
    link.now["bodies"] = QJsonArray{
        QJsonObject{{"id","a"}, {"water", QJsonObject{{"value","frozen"}}},
                    {"buried-water", QJsonObject{{"value","possible"},{"note","limited model"}}},
                    {"heat-tide", QJsonObject{{"value",0},{"unit","W/m2"},{"origin","follows"}}}},
        QJsonObject{{"id","b"}, {"buried-water", QJsonObject{{"value",QJsonValue::Null},{"none","pressure limit"}}}},
        QJsonObject{{"id","c"}, {"water", QJsonObject{{"value","frozen"}}}},
        QJsonObject{{"id","d"},
                    {"envelope-wind", QJsonObject{{"value",0},{"unit","m/s"},{"origin","stated"}}},
                    {"envelope-level", QJsonObject{{"value",false}}},
                    {"envelope-rotation", QJsonObject{{"value",QJsonValue::Null},{"none","no period"}}},
                    {"envelope-beta", QJsonObject{{"origin","stated"}}},
                    {"axis", QJsonObject{{"value",QJsonArray{0,1,0}},{"origin","stated"}}},
                    {"nested", QJsonObject{{"value",QJsonObject{{"ok",QJsonArray{false,0,QJsonValue::Null}}}},
                                            {"origin","stated"}}}}};
    ValuesPane inspector(link, look);
    inspector.highlight("a");
    auto* rows = inspector.findChild<QTreeWidget*>();
    const auto row = [&](const QString& title) { return rows->findItems(title, Qt::MatchExactly).value(0); };
    auto* buried = row("Buried water");
    auto* tide = row("Tidal heat");
    check(row("Surface water") && buried && buried->text(1) == "possible" && row("limited model"), "separate interior estimate");
    check(tide && tide->text(1) == "=0" && tide->text(2) == "W/m2", "zero flux retains its unit");
    if (buried) rows->itemClicked(buried, 0);
    check(until([&] { return heard.contains("@values why a.buried-water"); }), "inspect by provider key");
    inspector.highlight("b");
    buried = row("Buried water");
    check(buried && buried->text(1) == "unknown" && row("pressure limit") && !row("limited model"), "provider limit follows selection");
    inspector.highlight("c");
    check(!row("Buried water") && !row("pressure limit") && row("water"), "provider without ice estimates");
    inspector.highlight("d");
    const auto showsValue = [&](const QString& key, const QString& text) {
        check(row(key) && row(key)->text(1) == text, "preserve the type of " + key);
    };
    showsValue("envelope-wind","0");
    check(row("envelope-wind") && row("envelope-wind")->text(2) == "m/s", "keep units for a stated zero");
    showsValue("envelope-level","false");
    showsValue("envelope-rotation","unknown");
    showsValue("envelope-beta","absent");
    showsValue("axis","[0,1,0]");
    showsValue("nested",R"({"ok":[false,0,null]})");
    check(!row("envelope-radius"), "no inferred envelope geometry");
    if (!bad) printf("A click into the figure keeps a card, and its words lead on.\n");
    return bad ? 1 : 0;
}
