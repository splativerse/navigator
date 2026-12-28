// Clicks into the history as somebody would, without a display.
#include "past.h"
#include <QApplication>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QMouseEvent>
#include <QScrollBar>
#include <QUrl>
#include <cstdio>

int main(int argc, char** argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    int bad = 0;
    const auto check = [&](bool good, const char* what) { good ? void() : void((++bad, printf("wrong: %s\n", what))); };
    const Look look{"dark", "#07090d", "#d6d6cc", "#8b939e", "#3d4653", "#ff6b4a"};
    app.setStyleSheet(QString("Past { background: %1; border: 0 }").arg(look.page));
    Past past(look);
    past.resize(1230, 620), past.show();
    const auto object = [](const char* text) { return QJsonDocument::fromJson(text).object(); };
    const auto click = [&](const QString& word, int which = 0) {
        const auto found = past.find(word, which);
        if (found.isNull()) return false;
        const auto at = found.center() - QPoint(0, past.verticalScrollBar()->value());
        for (const auto type : {QEvent::MouseMove, QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent e(type, at, past.viewport()->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(past.viewport(), &e);
        }
        return true;
    };
    past.entry(object(R"({"id":1,"by":"","command":"go p12 coast","done":true,"summary":"Ray shows p12."})"));
    past.entry(object(R"({"id":2,"by":"","command":"state star.mass 0.6 sun","done":true,"summary":"star G to K, p12 light 0.99 to 0.13, water frozen","more":2,
        "details":{"columns":["body","value","before","after"],"rows":[["star","class","G","K"],["p12","water","may be liquid","frozen"],["p4","light","0.04","0.005"]],"first":2,"bodies":1}})"));
    past.entry(object(R"({"id":3,"by":"system","command":"pan 4.88","done":true,"view":true,"summary":"strip moved to p4","details":{"commands":["pan 4.88"]}})"));
    past.entry(object(R"({"id":4,"by":"light","command":"set exposure camera -1","done":true,"summary":"exposure camera, -1 stop","details":{"columns":["setting","before","now"],"rows":[["exposure","eye","camera -1"]],"commands":["set exposure camera -1"]}})"));

    const auto shut = past.text();
    check(shut.contains("> go p12 coast\nRay shows p12."), "a typed line and its short answer");
    check(shut.contains("[>] star G to K, p12 light 0.99 to 0.13, water frozen   2 more"), "a long answer is shut and says how much it holds");
    check(!shut.contains("may be liquid") && !shut.contains("copy"), "details show although nobody opened them");
    check(!shut.contains("strip moved"), "a moved view shows in the usual mode");
    check(shut.contains("[>] light exposure camera, -1 stop"), "a pane's entry begins with its name");

    check(click("star G to K"), "the row cannot be clicked");
    check(past.text().contains("p12 water may be liquid frozen") && !past.text().contains("0.005"), "the table opens, and the rest stays shut");
    check(click("1 more, of 1 body") && past.text().contains("p4 light 0.04 0.005"), "the rest opens");
    check(click("exposure camera, -1 stop") && past.text().contains("exposure eye camera -1"), "the pane's entry opens");
    QString copied;
    past.copy = [&](const QString& text) { copied = text; };
    check(click("copy") && copied == "set exposure camera -1", "the command can be copied");
    past.entry(object(R"({"id":4,"by":"light","command":"set exposure camera -2","done":true,"summary":"exposure camera, -2 stops","details":{"columns":["setting","before","now"],"rows":[["exposure","eye","camera -2"]],"commands":["set exposure camera -2"]}})"));
    check(past.text().contains("-2 stops") && !past.text().contains("-1 stop") && past.text().contains("exposure eye camera -2"), "an entry changes in its place and stays open");
    if (argc > 1) past.grab().save(argv[1]);
    check(click("star G to K") && !past.text().contains("may be liquid"), "a second click shuts it");

    past.showing("all"), check(past.text().contains("[>] system strip moved to p4"), "all shows how the view moved");
    past.showing("quiet"), check(!past.text().contains("exposure") && past.text().contains("star G to K"), "quiet shows what a pane did");
    past.entry(object(R"({"id":5,"by":"light","command":"set exposure nonsense","done":true,"refused":"exposure is eye, camera or fixed."})"));
    check(past.text().contains("exposure is eye"), "quiet hides a fault");
    past.showing("summary");
    for (int k = 6; k < 700; ++k) past.entry({{"id", k}, {"by", ""}, {"command", QString("at p%1").arg(k)}, {"done", true}});
    check(past.verticalScrollBar()->value() == past.verticalScrollBar()->maximum() && past.text().contains("at p699") && !past.text().contains("go p12"), "the end shows, and very old entries go");
    const auto pane = [&](int id) { past.entry({{"id", id}, {"by", "light"}, {"command", "set"}, {"done", true}, {"summary", QString("pane %1").arg(id)}}); };
    past.verticalScrollBar()->setValue(100), pane(1000), past.note("from Ray");
    check(past.verticalScrollBar()->value() == 100, "a pane tears somebody away who reads above");
    past.entry({{"id", 700}, {"by", ""}, {"command", "why"}, {"done", true}});
    check(past.verticalScrollBar()->value() == past.verticalScrollBar()->maximum(), "what somebody types stays out of sight, because they read above before");
    // What opens comes into view, its beginning first.
    past.resize(1230, 150), past.verticalScrollBar()->setValue(past.verticalScrollBar()->maximum());
    past.entry(object(R"({"id":701,"by":"","command":"state","done":true,"summary":"a short table","details":{"columns":["body"],"rows":[["p1"],["p2"]]}})"));
    const auto seen = [&](const char* word) { return past.viewport()->rect().translated(0, past.verticalScrollBar()->value()).contains(past.find(word).center()); };
    check(click("a short table") && seen("p2") && seen("a short table"), "a table opens below the edge");
    past.entry(object(R"({"id":702,"by":"","command":"help","done":true,"open":true,"summary":"all words","details":{"text":"first\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\nlast"}})"));
    check(seen("all words") && seen("first") && !seen("last"), "a long answer does not show from its beginning");
    // It holds its place while Ray says something, and until the next entry comes, whoever made it.
    past.note("Ray shows p12."), check(seen("all words"), "a note pushes a long answer away");
    pane(1001), check(seen("pane 1001"), "what a pane did stays out of sight after a long answer");
    past.entry(object(R"({"id":703,"by":"","command":"help","done":true,"open":true,"summary":"all of it","details":{"text":"1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\n15"}})"));
    past.entry(object(R"({"id":704,"by":"","command":"at p99","done":false})")), past.entry(object(R"({"id":704,"by":"","command":"at p99","done":true,"refused":"There is no body p99."})"));
    check(seen("at p99") && seen("There is no body p99."), "a refusal stays out of sight after a long answer");
    // Somebody opens an entry far above, and then types.
    past.verticalScrollBar()->setValue(past.find("a short table").top() - 30), check(click("a short table"), "no row to click");
    past.showing("all"), past.entry(object(R"({"id":705,"by":"","command":"state p12.mass 3","done":true,"summary":"nothing else follows"})"));
    check(seen("state p12.mass 3") && seen("nothing else follows"), "a command stays out of sight after a click above");
    // A row that stands for a command sends it, and says so before the click.
    QString sent;
    past.send = [&](const QString& text) { sent = text; };
    past.entry(object(R"({"id":800,"by":"","command":"list","done":true,"open":true,"summary":"2 planets","details":{"columns":["body","kind"],"rows":[["p1","rock planet"],["p4","giant planet"]],"clicks":["at p1","at p4"]}})"));
    past.verticalScrollBar()->setValue(past.verticalScrollBar()->maximum());
    check(click("giant planet") && sent == "at p4", "a click on a row does not send its command");
    check(seen("p1") && seen("giant planet"), "a click on a row shuts the list");
    sent.clear(), click("kind"), check(sent.isEmpty(), "a click on the heads sends something");

    // A registered diagnostic prepares a command. Only a deliberate report
    // click can reach the desktop, even when the entry is replayed.
    past.clear(), past.resize(600, 280);
    QString inserted;
    past.insertTool = [&](const QString& name) { inserted = name; };
    QList<QUrl> opened;
    past.openReport = [&](const QUrl& url) { opened << url; return true; };
    past.entry(object(R"({"id":801,"by":"line","command":"tool","done":true,"open":true,"summary":"Registered tools",
        "details":{"tools":[{"name":"measure","usage":"measure SPEED","summary":"Estimate the waves."}],"text":"fallback"}})"));
    check(past.text().contains("tool measure SPEED") && !past.text().contains("fallback")
          && click("Insert") && inserted == "measure" && sent.isEmpty(), "insert prepares a registered tool");

    QTemporaryDir output;
    if (!output.isValid()) return 1;
    const auto root = QDir(output.path()).canonicalPath();
    qputenv("SPLATIVERSE_OUTPUT", root.toUtf8());
    const auto folder = root + "/reports/sample/";
    check(QDir().mkpath(folder + "deep"), "create private output");
    const auto one = folder + "a #1.html", two = folder + "b.html";
    const auto other = root + "/outside.html";
    for (const auto& path : {one, two, other, folder + "data.json", folder + "deep/nested.html"})
        check(QFile(path).open(QIODevice::WriteOnly), "write fixture");
    check(QFile::link(one, folder + "link.html") && QFile::link(folder, root + "/reports/alias"), "symlink fixtures");
    QJsonObject result{{"id",802},{"command","tool measure 4"},{"done",true},{"summary","Two samples"}};
    result["details"] = QJsonObject{{"reports",QJsonArray{other, "https://example.org/page.html",
             "file://" + one, folder + "link.html", root + "/reports/alias/b.html", folder + "deep/nested.html",
             folder + "../sample/b.html", folder + "data.json", folder + "gone.html"}}};
    past.entry(result);
    check(!past.text().contains("Open report"), "invalid paths become links");
    result["details"] = QJsonObject{{"reports",QJsonArray{one,two}},{"text","Data available"}};
    result["command"] = "other";
    past.entry(result);
    check(!past.text().contains("Open report"), "non-tool results expose links");
    result["command"] = "tool measure 4";
    result["done"] = false;
    past.entry(result);
    check(!past.text().contains("Open report"), "unfinished results expose links");
    result["done"] = true;
    past.entry(result);
    check(seen("Open report 1") && seen("Open report 2") && opened.isEmpty(), "offer both reports without opening");
    if (argc > 2) past.grab().save(argv[2]);
    check(click("Open report 1") && opened == QList{QUrl::fromLocalFile(one)} && sent.isEmpty()
          && !past.text().contains("Data available"), "report click opens only the exact local file");
    check(QFile::remove(two) && QFile::link(other, two), "replace a report before the click");
    check(click("Open report 2") && opened.size() == 1 && past.text().contains("no longer available"),
          "revalidate a stale link at click");
    past.clear();
    const auto survey = root + "/reports/survey-0123456789abcdef0123456789abcdef.html";
    check(QFile(survey).open(QIODevice::WriteOnly), "create a field report");
    past.note("Wrong directory",one);
    past.note("Wrong name",other);
    check(!past.text().contains("Open report"), "survey links must be session-generated files");
    past.clear();
    past.note("p12 · 100.00 m survey radius · 4.00 m relief · 2.00 m above the filtered surface\n"
              "Nearest in current region · grass · ground · 0.26 m tall · shoot-1\n" + survey,survey);
    check(seen("Nearest") && seen("Open report") && !past.text().contains(root), "show survey and link");
    if (argc > 3) past.grab().save(argv[3]);
    check(click("Open report") && opened.size() == 2 && opened.last() == QUrl::fromLocalFile(survey),
          "open only the requested survey");
    check(QFile::remove(survey) && QFile::link(other,survey), "replace survey before click");
    check(click("Open report") && opened.size() == 2 && !past.text().contains("Open report"),
          "revalidate a replaced survey");
    printf("%s\n", bad ? "failed" : "The history opens, shuts and keeps its place.");
    return bad != 0;
}
