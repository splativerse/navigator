#include "scale.h"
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
    QTest::mouseClick(&pane, Qt::LeftButton, Qt::NoModifier, QPoint(144, 476));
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
    return failures != 0;
}
