#include "focus_frame.h"
#include <QJsonArray>
#include <array>

namespace {
using Vec = std::array<double,3>;
bool number(QJsonValue value) { return value.isDouble() && std::isfinite(value.toDouble()); }
bool vector(QJsonValue value) {
    const auto a = value.toArray();
    return a.size() == 3 && number(a[0]) && number(a[1]) && number(a[2]);
}
Vec xyz(QJsonValue value) {
    const auto a = value.toArray();
    return {a[0].toDouble(),a[1].toDouble(),a[2].toDouble()};
}
QJsonArray array(Vec a) { return {a[0],a[1],a[2]}; }
double dot(Vec a, Vec b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
Vec cross(Vec a, Vec b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
Vec add(Vec a, Vec b, double scale=1.) {
    for (int i=0; i<3; ++i) a[i] += b[i]*scale;
    return a;
}
bool close(Vec a, Vec b) {
    const auto error = add(a,b,-1.);
    return dot(error,error) < 1e-16;
}
bool validAxes(const QJsonArray& axes) {
    if (axes.size() != 3 || !vector(axes[0]) || !vector(axes[1]) || !vector(axes[2])) return false;
    const auto x = xyz(axes[0]), y = xyz(axes[1]), z = xyz(axes[2]);
    for (auto axis : {x,y,z}) if (std::abs(dot(axis,axis)-1) > 1e-9) return false;
    return std::abs(dot(x,y)) < 1e-9 && close(cross(x,y),z);
}
}

QJsonArray loadedSkyAxes(const QJsonObject& loaded, const QJsonObject& current) {
    if (loaded["body"].toString().isEmpty() || loaded["body"] != current["body"] ||
        loaded["catalogue"].toObject().isEmpty() || loaded["catalogue"] != current["catalogue"]) return {};
    const auto base = loaded["axes"].toArray(), target = current["axes"].toArray();
    if (!validAxes(base) || !validAxes(target)) return {};
    // Bases take catalogue directions into the world at each epoch.
    // Compose base * transpose(target) from scratch on every request.
    QJsonArray rotation;
    for (int j=0;j<3;++j) {
        Vec column{};
        for (int k=0;k<3;++k) column = add(column,xyz(base[k]),xyz(target[k])[j]);
        for (const auto v : column) rotation.append(v);
    }
    return rotation;
}

bool confirmedSpheres(const QJsonArray& expected, const QJsonObject& report, SessionClock clock) {
    const auto rows = report["spheres"].toArray();
    if (expected.isEmpty() || !clock.epoch || !clock.matches(report) || report["units"] != "scene" ||
        report["count"].toInteger() != expected.size() || rows.size() != expected.size()) return false;
    for (qsizetype i=0;i<rows.size();++i) {
        const auto a = expected[i].toObject(), b = rows[i].toObject();
        if (a["id"].toString().isEmpty() || !vector(a["center"]) || !number(a["radius"]) ||
            !number(a["lightStrength"]) || !number(a["turnDeg"]) || !number(b["turnDeg"]) ||
            std::abs(a["turnDeg"].toDouble()-b["turnDeg"].toDouble()) > 1e-8) return false;
        for (const auto key : {"id","radius","center","track","lightStrength"})
            if (a[key] != b[key]) return false;
        // Scene load and clock updates both normalize rounded directions.
        for (const auto key : {"axis","lightTowardWorld"})
            if (!vector(a[key]) || !vector(b[key]) || !close(xyz(a[key]),xyz(b[key]))) return false;
    }
    return true;
}

bool FocusFrame::valid(const QString& id, SessionClock clock) const {
    if (id.isEmpty() || data["id"] != id || !clock.epoch || !clock.matches(data) ||
        !vector(data["center"]) || !vector(data["axis"]) || !number(data["turnDeg"])) return false;
    for (const auto key : {"radius","metresPerUnit"})
        if (!number(data[key]) || data[key].toDouble() <= 0) return false;
    const auto axes = data["axes"].toArray();
    return validAxes(axes) && close(xyz(axes[1]),xyz(data["axis"]));
}

bool FocusFrame::compatible(const FocusFrame& next) const {
    for (const auto key : {"id","radius","metresPerUnit"})
        if (data[key] != next.data[key]) return false;
    return !data.isEmpty();
}

std::optional<FocusFrame::Mode> FocusFrame::mode(const QString& name) {
    if (name == "focus") return Mode::Focus;
    if (name == "translating") return Mode::Translating;
    if (name == "inertial") return Mode::Inertial;
    return {};
}

QString FocusFrame::label(Mode mode) {
    if (mode == Mode::Translating) return "translating";
    if (mode == Mode::Inertial) return "inertial";
    return "focus";
}

bool FocusFrame::supports(Mode mode) const {
    if (mode == Mode::Focus) return true;
    const auto ref = data["reference"].toObject();
    return (ref["id"] == "system" || (mode == Mode::Translating && ref["id"] == "primary")) &&
        vector(ref["originM"]) && validAxes(ref["axes"].toArray());
}

bool FocusFrame::sameAttachment(QJsonObject saved, Mode mode) const {
    if (!supports(mode)) return false;
    // Older body-fixed checkpoints predate the optional system reference.
    if (mode == Mode::Focus && saved.contains("reference") != data.contains("reference")) {
        if (data.contains("reference")) saved["reference"] = data["reference"];
        else saved.remove("reference");
    }
    if (data == saved) return true;
    // Adding or removing preview capability does not change a paused
    // attachment. Only a complete pair of preview fields is optional.
    auto legacy = [](const QJsonObject& frame) {
        return !frame.contains("lightTowardWorld") && !frame.contains("lightStrength");
    };
    if (legacy(data) == legacy(saved)) return false;
    auto extended = legacy(saved) ? data : saved;
    if (!FocusFrame{extended}.hasLight()) return false;
    extended.remove("lightTowardWorld");
    extended.remove("lightStrength");
    return extended == (legacy(saved) ? saved : data);
}

bool FocusFrame::hasLight() const {
    if (!vector(data["lightTowardWorld"]) || !number(data["lightStrength"])) return false;
    const auto [x,y,z] = xyz(data["lightTowardWorld"]);
    const auto size = std::hypot(x,y,z), strength = data["lightStrength"].toDouble();
    return size > 0 && std::isfinite(size) && strength >= 0 && strength <= 1e9;
}

bool FocusFrame::matches(const QJsonObject& view, qint64 serial, SessionClock base, bool requireLight) const {
    if (base.epoch) {
        if (view["epochScope"] != previewScope() || view["sceneEpochSeconds"] != *base.epoch) return false;
    } else if (view.contains("epochScope")) return false;
    if (serial <= 0 || view["sceneSerial"].toInteger() != serial || view["frame"] != "world" ||
        view["sample"] != "rendered" || view.contains("terrain") ||
        view["epochSeconds"] != data["epochSeconds"] || view["body"] != data["id"] ||
        view["bodyCenter"] != data["center"] || view["bodyRadius"] != data["radius"] ||
        view["metresPerUnit"] != data["metresPerUnit"]) return false;
    const auto distant = view["distant"].toObject();
    if (distant["focusId"] != data["id"] || distant["metresPerUnit"] != data["metresPerUnit"]) return false;
    int matches = 0;
    for (const auto item : distant["spheres"].toArray()) {
        const auto sphere = item.toObject();
        if (sphere["id"] != data["id"]) continue;
        // Ray normalizes the axis and converts degrees to radians and back.
        if (sphere["center"] != data["center"] || sphere["radius"] != data["radius"] ||
            !vector(sphere["axis"]) || !close(xyz(sphere["axis"]),xyz(data["axis"])) ||
            !number(sphere["turnDeg"]) || std::abs(sphere["turnDeg"].toDouble()-data["turnDeg"].toDouble()) > 1e-8)
            return false;
        if (base.epoch || requireLight) {
            if (!hasLight() || !vector(sphere["lightTowardWorld"]) || !number(sphere["lightStrength"])) return false;
            const auto [x,y,z] = xyz(data["lightTowardWorld"]);
            const auto size = std::hypot(x,y,z), strength = data["lightStrength"].toDouble();
            if (!close({x/size,y/size,z/size}, xyz(sphere["lightTowardWorld"])) ||
                std::abs(strength-sphere["lightStrength"].toDouble()) > strength*1e-7) return false;
        }
        ++matches;
    }
    return matches == 1;
}

// Both frames have already passed valid(). Express vectors in the old
// local axes, then expand them in the new ones. Only points translate.
bool FocusFrame::transform(QJsonObject& camera, const FocusFrame& next, Mode mode) const {
    if (!supports(mode) || !next.supports(mode) || !compatible(next) || !number(camera["distance"]) || camera["distance"].toDouble() <= 0) return false;
    for (const auto key : {"position","forward","up"}) if (!vector(camera[key])) return false;
    const auto source = mode == Mode::Focus ? data : data["reference"].toObject();
    const auto dest = mode == Mode::Focus ? next.data : next.data["reference"].toObject();
    if (source["id"] != dest["id"]) return false;
    const auto from = source["axes"].toArray(), to = dest["axes"].toArray();
    // A preview can resolve to exactly its own basis. Projecting out
    // and back changes low bits and invalidates an unchanged eye pose.
    const bool sameBasis = from == to;
    const auto rotate = [&](Vec v) {
        if (sameBasis) return v;
        Vec result{};
        for (int i=0; i<3; ++i) result = add(result,xyz(to[i]),dot(v,xyz(from[i])));
        return result;
    };
    const auto offset = add(xyz(camera["position"]),xyz(data["center"]),-1.);
    auto position = sameBasis && data["center"] == next.data["center"]
        ? xyz(camera["position"]) : add(xyz(next.data["center"]),rotate(offset));
    if (mode == Mode::Inertial) {
        // Subtract the two large origins before adding the small local pose.
        const auto shift = add(xyz(source["originM"]),xyz(dest["originM"]),-1.);
        for (int i=0; i<3; ++i)
            position = add(position,xyz(to[i]),shift[i]/data["metresPerUnit"].toDouble());
    }
    const auto forward = rotate(xyz(camera["forward"])), up = rotate(xyz(camera["up"]));
    const auto target = add(position,forward,camera["distance"].toDouble());
    if (std::abs(dot(forward,forward)-1) > 1e-6 || std::abs(dot(up,up)-1) > 1e-6 ||
        std::abs(dot(forward,up)) > 1e-6 || dot(position,position) < 1) return false;
    for (auto point : {position,target,forward,up})
        for (auto value : point) if (!std::isfinite(value) || std::abs(value)>1e18) return false;
    for (const auto key : {"address","latitudeDeg","longitudeDeg","heightM","headingDeg","pitchDeg","rollDeg",
                           "body","bodyCenter","bodyRadius","metresPerUnit","distant"}) camera.remove(key);
    camera["position"] = array(position);
    camera["target"] = array(target);
    camera["forward"] = array(forward);
    camera["up"] = array(up);
    camera["cartesian"] = true;
    camera["rolled"] = true;
    return true;
}
