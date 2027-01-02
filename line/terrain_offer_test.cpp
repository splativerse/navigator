#include "terrain_offer.h"
#include <QTemporaryDir>

int main() {
    QTemporaryDir root;
    if (!root.isValid()) return 1;
    qputenv("SPLATIVERSE_TERRAIN_SESSION",root.path().toUtf8());
    const auto write = [&](const QString& name, QJsonObject data) {
        QFile f(root.filePath(name));
        return f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(data).toJson()) > 0;
    };
    const QJsonObject bindings{{"selected","joined"},{"selectedDigest","a"},{"sideDigest","b"}};
    QJsonObject status{{"state","preparing"},{"requestId","1"},{"bindings",bindings}};
    if (!write("request.json",{{"requestId","1"}}) || !write("status.json",status) ||
        !terrain_offer::ready("1").isEmpty()) return 2;
    status["state"] = "ready";
    if (!write("status.json",status) || terrain_offer::ready("1") != bindings ||
        !terrain_offer::ready("2").isEmpty()) return 3;
    if (!write("request.json",{{"requestId","2"}}) || !terrain_offer::ready("1").isEmpty()) return 4;
    auto selected = bindings;
    selected["requestId"] = "new";
    if (!terrain_offer::complete(bindings,selected)) return 5;
    selected["sideDigest"] = "c";
    if (terrain_offer::complete(bindings,selected)) return 6;
    selected.remove("sideDigest");
    if (terrain_offer::complete(bindings,selected) || terrain_offer::complete({},selected)) return 7;

    const SurfaceDatum body{"one",6000000,false};
    const QJsonObject pose{{"sceneSerial",2},{"frame","world"},{"navigation","flight"},
        {"address","one@0,0,200000,0,0"},{"heightM",200000},{"position",QJsonArray{0,0,6200000}}};
    if (!terrain_offer::high(body,pose) || !terrain_offer::held(pose,pose)) return 8;
    auto changed = pose;
    changed["heightM"] = 500;
    changed["position"] = QJsonArray{0,0,6000500};
    if (terrain_offer::high(body,changed) || terrain_offer::held(pose,changed)) return 9;
    changed = pose;
    changed["navigation"] = "journey";
    if (terrain_offer::high(body,changed) || terrain_offer::held(pose,changed)) return 10;
    changed = pose;
    changed["sceneSerial"] = 3;
    if (terrain_offer::held(pose,changed)) return 11;
    changed["address"] = "two@0,0,200000,0,0";
    if (terrain_offer::high(body,changed)) return 12;
}
