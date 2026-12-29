#include "focus_frame.h"
#include "focus_sheet.h"
#include <QJsonArray>
#include <cstdio>

int main() {
    int bad = 0;
    const auto check = [&](bool ok, const char* message) {
        if (!ok) ++bad, printf("%s\n",message);
    };
    {
        const SessionClock time{2.5};
        FocusSheet layer;
        check(!layer.requested() && layer.update().isEmpty(), "ordinary preview asked for a sheet");
        layer.sheet = {{"epochSeconds",2.5},{"status","available"},{"actual","omitted"},{"depth",0}};
        check(layer.available(time) && layer.update()["sheet"].isNull(), "zero depth did not remove the sheet");
        check(!layer.available(SessionClock{2}), "wrong optical epoch");
        layer.sheet["status"] = "unknown";
        check(!layer.available(time), "unknown treated as clear");
        layer.sheet["status"] = "available";
        layer.sheet["depth"] = .1;
        check(!layer.available(time), "failed map treated as clear");
        layer.sheet["actual"] = "sheet";
        layer.sheet["phaseRad"] = .01;
        layer.sheet["rgbaSha256"] = "base";
        layer.sheet["detail"] = QJsonObject{{"rgbaSha256","tile"},{"repeats",8}};
        auto optics = layer.update()["sheet"].toObject();
        check(!optics.contains("status") && !optics.contains("epochSeconds") &&
              !optics.contains("phaseRad"), "provider state leaked into command");
        const auto receipt = [&](QString digest) {
            auto shown = optics;
            shown["status"] = "loaded";
            shown["phaseRad"] = .01;
            shown["detail"] = QJsonObject{{"status","loaded"},{"rgbaSha256",digest},{"repeats",8}};
            QJsonObject body{{"id","a"},{"sheet",shown}};
            return QJsonObject{{"epochSeconds",2.5},{"distant",QJsonObject{{"focusId","a"},{"spheres",QJsonArray{body}}}}};
        };
        check(layer.matches(receipt("tile")) && !layer.matches(receipt("old")), "detail check");
        check(!optics.contains("taper"), "invented a taper");
        layer.sheet["taper"] = 0;
        check(!layer.available(time), "accepted taper without a profile");
        layer.sheet["fractions"] = QJsonArray{.1,.2,.3,.4};
        layer.sheet["thicknessRatio"] = .005;
        optics = layer.update()["sheet"].toObject();
        check(layer.available(time) && optics["taper"] == 0 && layer.matches(receipt("tile")), "lost zero taper");
        const auto zero = receipt("tile");
        layer.sheet.remove("taper");
        check(!layer.matches(zero), "accepted unexpected zero taper");
        optics = layer.update()["sheet"].toObject();
        const auto absent = receipt("tile");
        layer.sheet["taper"] = 0;
        check(!layer.matches(absent), "accepted missing zero taper");
        layer.sheet["taper"] = .75;
        optics = layer.update()["sheet"].toObject();
        check(layer.available(time) && optics["taper"] == .75 && layer.matches(receipt("tile")) &&
              !layer.matches(zero), "taper mismatch");
        for (auto key : {"detail","fractions"}) {
            auto missing = layer;
            missing.sheet.remove(key);
            check(!missing.available(time), "accepted incomplete taper");
        }
        layer.sheet["upperDriftRadPerSec"] = 0;
        check(!layer.available(time), "accepted taper with a stationary upper layer");
        layer.sheet.remove("upperDriftRadPerSec");
        layer.sheet["taper"] = .76;
        check(!layer.available(time), "accepted excess taper");
        layer.sheet["taper"] = .75;
        layer.sheet["rgbaSha256"] = "new";
        check(!layer.matches(receipt("tile")), "old base map accepted");
    }
    const QJsonArray x{1,0,0}, y{0,1,0}, z{0,0,1}, west{-1,0,0};
    const QJsonObject sky{{"body","focus"},{"catalogue",QJsonObject{{"host",7}}},{"axes",QJsonArray{x,y,z}}};
    auto turned = sky;
    turned["axes"] = QJsonArray{z,y,west};
    check(loadedSkyAxes(sky,turned) == QJsonArray{0,0,-1,0,1,0,1,0,0}, "sky must index the loaded basis");
    check(loadedSkyAxes(turned,sky) == QJsonArray{0,0,1,0,1,0,-1,0,0}, "sky reversal");
    check(loadedSkyAxes(turned,turned) == QJsonArray{1,0,0,0,1,0,0,0,1}, "absolute sky transform");
    turned["axes"] = QJsonArray{z,y,x};
    check(loadedSkyAxes(sky,turned).isEmpty(), "reflected sky accepted");
    turned = sky;
    turned["catalogue"] = QJsonObject{{"host",8}};
    check(loadedSkyAxes(sky,turned).isEmpty(), "different sky catalogue accepted");
    turned = sky;
    turned["body"] = "other";
    check(loadedSkyAxes(sky,turned).isEmpty(), "different sky host accepted");
    const QJsonObject row{{"id","one"},{"center",x},{"radius",3.},{"axis",y},{"turnDeg",15.},
                          {"lightTowardWorld",z},{"lightStrength",2.},{"track",QJsonObject{{"center",x},{"u",y},{"v",z}}}};
    const QJsonArray expected{row};
    QJsonObject report{{"epochSeconds",12.},{"count",1},{"units","scene"},{"spheres",expected}};
    check(confirmedSpheres(expected,report,{12}) && !confirmedSpheres(expected,report,{0}),"sphere epoch mismatch");
    for (const auto field : {"id","center","radius","axis","turnDeg","lightTowardWorld","lightStrength","track"}) {
        auto missing = row;
        missing.remove(field);
        report["spheres"] = QJsonArray{missing};
        check(!confirmedSpheres(expected,report,{12}),"partial moving sky receipt accepted");
    }

    const FocusFrame initial{{{"id","focus"},{"epochSeconds",0},{"axes",QJsonArray{x,y,z}},
                              {"axis",y},{"turnDeg",0},{"center",QJsonArray{10,20,30}},
                              {"radius",2},{"metresPerUnit",13}}};
    auto next = initial;
    next.data["epochSeconds"] = -3;
    next.data["center"] = QJsonArray{-4,6,42};
    next.data["axes"] = QJsonArray{z,y,west};
    next.data["turnDeg"] = -90;
    check(initial.valid("focus",{0}) && next.valid("focus",{-3}), "valid orthonormal frames refused");
    check(!initial.valid("other",{0}) && !initial.valid("focus",{}) && !initial.valid("focus",{-3}),
          "wrong identity or epoch accepted");
    auto wrong = next;
    wrong.data["axes"] = QJsonArray{x,y,QJsonArray{0,0,-1}};
    check(!wrong.valid("focus",{-3}), "left-handed frame accepted");
    wrong.data["axes"] = QJsonArray{x,x,z};
    check(!wrong.valid("focus",{-3}), "singular frame accepted");
    wrong = next;
    wrong.data["metresPerUnit"] = .25;
    check(!initial.compatible(wrong), "different scales accepted");

    auto sphere = initial.data;
    sphere.remove("axes");
    const QJsonObject distant{{"focusId","focus"},{"metresPerUnit",13},{"spheres",QJsonArray{sphere}}};
    QJsonObject view{{"epochSeconds",0},{"frame","world"},{"sceneSerial",20},{"sample","rendered"},
                     {"body","focus"},{"bodyCenter",initial.data["center"]},{"bodyRadius",2},
                     {"metresPerUnit",13},{"distant",distant},{"position",QJsonArray{10,20,35}},
                     {"forward",QJsonArray{0,0,-1}},{"up",x},{"distance",2},{"focalLengthMm",55}};
    check(initial.matches(view,20) && !initial.matches(view,19), "stale scene serial");
    {
        using Mode = FocusFrame::Mode;
        auto a = initial, b = next;
        // The view basis changes independently of the body's spin. This
        // non-unit scale also exercises subtraction of distant origins.
        const double far = 1.e13;
        a.data["reference"] = QJsonObject{{"id","system"},{"originM",QJsonArray{far,0,0}},
                                           {"axes",QJsonArray{x,y,z}}};
        b.data["reference"] = QJsonObject{{"id","system"},{"originM",QJsonArray{far+26,0,0}},
                                           {"axes",QJsonArray{x,z,QJsonArray{0,-1,0}}}};
        check(a.sameAttachment(initial.data) && initial.sameAttachment(a.data) &&
              !a.sameAttachment(initial.data,Mode::Inertial) && !initial.sameAttachment(a.data,Mode::Translating),
              "a legacy save can only recover a body-fixed frame");
        auto changed = a.data;
        changed["reference"] = b.data["reference"];
        check(!a.sameAttachment(changed), "accepted a changed system reference");
        auto pose = view;
        check(a.transform(pose,b,Mode::Translating) && pose["position"].toArray() == QJsonArray{-4,1,42} &&
              pose["up"].toArray() == x && pose["forward"].toArray() == y, "translation inherited body spin");
        pose = view;
        check(a.transform(pose,b,Mode::Inertial) && pose["position"].toArray() == QJsonArray{-6,1,42} &&
              pose["target"].toArray() == QJsonArray{-6,3,42}, "inertial eye moved with the system origin");
        check(b.transform(pose,a,Mode::Inertial) && pose["position"] == view["position"] &&
              pose["forward"] == view["forward"] && pose["up"] == view["up"], "reverse step drifted");
        auto ref = b.data["reference"].toObject();
        ref["id"] = "primary";
        b.data["reference"] = ref;
        check(!b.supports(Mode::Inertial) && b.supports(Mode::Translating) &&
              !a.transform(pose,b,Mode::Translating), "mixed or moving origins accepted");
        ref["axes"] = QJsonArray{x,x,z};
        b.data["reference"] = ref;
        check(!b.supports(Mode::Translating) && !initial.supports(Mode::Inertial),
              "missing or invalid reference accepted");
    }
    auto lit = initial;
    lit.data["lightTowardWorld"] = QJsonArray{0,0,2};
    lit.data["lightStrength"] = 0;
    check(initial.sameAttachment(lit.data) && lit.sameAttachment(initial.data) &&
          lit.matches(view,20) && !lit.matches(view,20,{},true), "legacy paused attachment");
    auto drifted = lit;
    drifted.data["lightStrength"] = 1;
    check(!lit.sameAttachment(drifted.data) && !next.sameAttachment(lit.data), "changed saved light or geometry");
    QJsonObject illuminated = sphere;
    illuminated["lightTowardWorld"] = z;
    illuminated["lightStrength"] = 0;
    auto spinning = view;
    auto withLight = distant;
    withLight["spheres"] = QJsonArray{illuminated};
    spinning["distant"] = withLight;
    spinning["epochScope"] = FocusFrame::previewScope();
    spinning["sceneEpochSeconds"] = -1;
    check(lit.matches(spinning,20,{-1}) && !drifted.matches(spinning,20,{-1}), "zero strength or direction normalization");
    lit.data["lightTowardWorld"] = QJsonArray{0,0,0};
    check(!lit.hasLight(), "zero direction accepted");
    auto missing = view;
    missing.remove("distant");
    check(!initial.matches(missing,20), "unconfirmed sphere accepted");
    // The transform at pause is an identity even for an oblique frame.
    auto tilted = initial;
    constexpr double a = .7071067811865476;
    tilted.data["axes"] = QJsonArray{QJsonArray{a,0,-a},y,QJsonArray{a,0,a}};
    tilted.data["turnDeg"] = 45;
    auto held = view;
    held["position"] = QJsonArray{42368941.23259127,47720858.65139586,72746815.06173788};
    const auto eye = held["position"].toArray();
    check(tilted.valid("focus",{0}) && tilted.transform(held,tilted)
          && held["position"].toArray() == eye && held["forward"] == view["forward"]
          && held["up"] == view["up"] && !held.contains("distant"),
          "resolving the same frame changed the camera or kept stale focus data");
    check(initial.transform(view,next) && view["position"].toArray() == QJsonArray{-9,6,42} &&
          view["target"].toArray() == QJsonArray{-7,6,42} && view["forward"].toArray() == x && view["up"].toArray() == z &&
          view["focalLengthMm"] == 55 && view["cartesian"] == true && view["rolled"] == true,
          "rotating and translating the camera lost its offset, target, roll or lens");
    return bad ? 1 : 0;
}
