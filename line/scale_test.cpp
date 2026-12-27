#include "scale.h"
#include "scope_strip.h"
#include <QLineEdit>
#include <QApplication>
#include <QDir>
#include <QTest>
#include <cstdio>

int main(int argc, char **argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    const Look dark{"dark", "#07090d", "#d6d6cc", "#8b939e", "#3d4653", "#ff6b4a"};
    Look look = dark;
    Link link;
    link.now = {{"at", "home"},
                {"shown", "sun"},
                {"bodies", QJsonArray{QJsonObject{{"id", "sun"}, {"kind", "star"}, {"radius", QJsonObject{{"value", 109}, {"unit", "earth"}}}},
                                      QJsonObject{{"id", "home"},
                                                  {"kind", "planet"},
                                                  {"radius", QJsonObject{{"value", 1}, {"unit", "earth"}}},
                                                  {"orbit", QJsonObject{{"value", 1}, {"unit", "au"}}}}}}};
    const auto original = link.now;
    ScalePane pane(link, look);
    pane.resize(980, 520);
    pane.show();
    QApplication::processEvents();
    int failures = 0;
    const auto check = [&](bool ok, const char *text) {
        if (!ok) ++failures, std::puts(text);
    };
    const auto key = [&](Qt::Key k) { QTest::keyClick(&pane, k); };
    const auto capture = [&](const QString &label) {
        if (argc > 1) check(pane.grab().save(QDir(argv[1]).filePath(label + ".png")), "save capture");
    };
    check(pane.metres() == 1, "start at one metre");
    capture("metre");
    ScopeAxis axis(link, look);
    axis.resize(1200, axis.height());
    axis.show();
    QApplication::processEvents();
    int x = -1;
    axis.reveal = [&](int where) { x = where; };
    axis.reference = [&](int n) { pane.choose(n); };
    axis.mark(1, true);
    check(x > 0, "the inline scale cannot reach the explorer");
    QTest::mouseClick(&axis, Qt::LeftButton, Qt::NoModifier, QPoint(x, axis.height() - 9));
    check(pane.metres() == 10, "ten metres across");
    capture("explorer");
    key(Qt::Key_Left);
    key(Qt::Key_Left);
    check(pane.metres() == .1, "decimetre");
    QWheelEvent wheel(QPointF(20, 20), QPointF(20, 20), {}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&pane, &wheel);
    check(pane.metres() == 1, "wheel returns to one metre");
    key(Qt::Key_Right);
    key(Qt::Key_0);
    check(pane.metres() == 1, "back to the metre");
    for (int i = 0; i < 7; ++i)
        key(Qt::Key_Right);
    check(pane.subjectDiameter() == 12742000, "Earth diameter in metres");
    capture("planet");
    for (int i = 0; i < 5; ++i)
        key(Qt::Key_Right);
    check(pane.metres() == 1e12, "system scale");
    capture("system");
    for (int i = 0; i < 9; ++i)
        key(Qt::Key_Right);
    capture("galaxy");
    key(Qt::Key_End);
    key(Qt::Key_Right);
    check(pane.metres() == 1e27, "upper limit");
    capture("reality");
    const auto parts = periodic::split({.2, .4, .3}, {2, -1, 1});
    check(parts.size() == 4, "coincident wraps should split the path just once");
    for (size_t i = 0; i < parts.size(); ++i) {
        const auto& segment = parts[i];
        const auto& next = parts[(i + 1) % parts.size()];
        for (int k = 0; k < 3; ++k) {
            const double jump = segment.b[k] - next.a[k];
            check(segment.a[k] >= -1e-10 && segment.a[k] <= 1.00000001 && std::abs(jump - std::round(jump)) < 1e-10,
                  "a path crosses a mismatched face");
        }
    }
    auto* seed = pane.reality->findChild<QLineEdit*>();
    seed->setText("42");
    const auto before = pane.grab().toImage();
    seed->setText("43");
    check(before.copy(0, 80, 450, 320) != pane.grab().toImage().copy(0, 80, 450, 320), "preview seed did not change any points");
    seed->setText("42");
    check(before == pane.grab().toImage(), "the same preview seed moved the points");
    QTest::mousePress(pane.reality, Qt::LeftButton, Qt::NoModifier, QPoint(180, 174));
    check(before != pane.grab().toImage(), "a drag does not show a trace");
    QTest::mouseRelease(pane.reality, Qt::LeftButton, Qt::NoModifier, QPoint(315, 210));
    pane.resize(480, 320);
    look = {"light", "#ffffff", "#1a1a1a", "#707070", "#cdcdcd", "#b0341e"};
    capture("compact");
    key(Qt::Key_Home);
    key(Qt::Key_Left);
    check(pane.metres() == .001, "lower limit");
    check(link.now == original, "changing scale changed the session");
    link.now["at"] = "sun";
    check(pane.subjectDiameter() == 109 * 12742000., "follow the selected star");
    link.now["at"] = "absent";
    check(!pane.subjectDiameter(), "unknown diameter");
    link.now["bodies"] = QJsonArray{QJsonObject{{"id", "absent"}, {"radius", QJsonObject{{"value", 1}, {"unit", "km"}}}}};
    check(!pane.subjectDiameter(), "unsupported radius unit");
    const QJsonObject root{{"id", "world"}}, group{{"id", "group"}}, galaxy{{"id", "spiral"}};
    const auto frame = [&](const QJsonObject& object, QJsonArray route, QJsonArray spans, const char* reason) {
        axis.frame({{"path", route}, {"spans", spans}, {"focus", object}, {"reason", reason}});
    };
    QString opened;
    axis.browse = [&](const QString& id) { opened = id; };
    frame(galaxy, {root, group, galaxy}, {1e27,1e22,1e21}, "selected");
    const int galaxyX = x;
    frame(group, {root, group}, {1e27,1e22}, "selected");
    QTest::mouseClick(&axis, Qt::LeftButton, Qt::NoModifier, QPoint(galaxyX, 12));
    check(opened == "spiral", "return to the visited branch");
    opened.clear();
    frame(group, {root, group}, {1e27,1e22}, "nearest");
    QTest::mouseClick(&axis, Qt::LeftButton, Qt::NoModifier, QPoint(80, 12));
    check(opened.isEmpty(), "unresolved levels cannot pick an entity");
    // The same hit target extends through the exponent. A newly
    // selected child is reachable before it has ever been entered.
    axis.frame({{"focus", group}, {"path", QJsonArray{root, group}}, {"spans", QJsonArray{1e27,1e22}},
                {"children", QJsonArray{QJsonObject{{"id", "spiral"}, {"span", 1e21}}}}}, "spiral");
    QTest::mouseClick(&axis, Qt::LeftButton, Qt::NoModifier, QPoint(galaxyX, axis.height()-9));
    check(opened == "spiral", "selected child reachable from its width");
    return failures != 0;
}
