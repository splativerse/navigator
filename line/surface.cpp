// Shared by the two map projections and the scene sidecar.
#include "surface.h"
#include <QJsonArray>
#include <algorithm>
#include <cmath>
#include <map>

namespace globe {
// ---- What is known of a surface

// A uniform classification has no boundaries to explore. A provider can
// offer measured elevation bands while retaining the original climate data.
QJsonObject Surface::displayLayer(const QJsonObject& source) {
    const auto layer = source["relief"].toObject();
    if (source["classes"].toArray().size() <= 1 && layer["layer"] == "relief" &&
        layer["classes"].toArray().size() > 1 && layer["terrain"].toObject()["id"].isString() &&
        layer["terrain"].toObject()["id"] == source["terrain"].toObject()["id"]) return layer;
    return source;
}

Surface Surface::read(const QJsonObject& o, bool fine) {
    Surface out;
    out.layer = o["layer"].toString(o["standpoint"].toObject()["layers"].toArray().contains("climate") ? "climate" : "regions");
    const char* set = fine ? "fine" : "coarse";
    for (const auto& [name, to] : {std::pair{"coasts", &out.coasts}, {"outlines", &out.borders}, {"snow", &out.snow}})
        for (const auto& v : o[name].toObject()[set].toArray()) {
            const auto l = v.toObject();
            Line line{l["left"].toString(), l["right"].toString(), {}};
            for (const auto& p : l["points"].toArray()) line.points.push_back({p.toArray()[0].toDouble(), p.toArray()[1].toDouble()});
            to->push_back(line);
        }
    std::map<QString, short> number;
    for (const auto& v : o["classes"].toArray()) {
        const auto c = v.toObject();
        number[c["letters"].toString()] = short(out.regions.size());
        out.regions.push_back({c["letters"].toString(), c["words"].toString(), c["share"].toDouble(), c.contains("warmth") ? std::optional(c["warmth"].toDouble()) : std::nullopt,
                               (o["layer"] == "relief" || c.contains("phase")) ? QColor(c["color"].toString()) : QColor{}});
    }
    for (const auto& s : o["says"].toArray()) out.says << s.toString();
    if (!out.known()) return out;
    // Up along each meridian from the south pole: every line it crosses says what comes next. With north
    // above, that is what lies on the left of a line that runs east, and on the right of one that runs west.
    struct Crossing { double north; short below, above; };
    std::vector<std::vector<Crossing>> crossed(wide);
    for (const auto* lines : {&out.coasts, &out.borders})
        for (const auto& l : *lines)
            for (size_t k = 1; k < l.points.size(); ++k) {
                const auto a = l.points[k - 1], b = l.points[k];
                const double from = std::min(a.x(), b.x()), to = std::max(a.x(), b.x());
                for (int i = std::max(0, int(std::ceil((from + 180) * wide / 360 - .5))); i < wide && (i + .5) * 360 / wide - 180 < to; ++i)
                    crossed[i].push_back({a.y() + (b.y() - a.y()) * ((i + .5) * 360 / wide - 180 - a.x()) / (b.x() - a.x()), number[b.x() > a.x() ? l.right : l.left], number[b.x() > a.x() ? l.left : l.right]});
            }
    out.cells.resize(size_t(wide) * high);
    const short south = number[o["poles"].toObject()[set].toObject()["south"].toString()];
    for (int i = 0; i < wide; ++i) {
        auto& c = crossed[i];
        std::sort(c.begin(), c.end(), [](const auto& a, const auto& b) { return a.north < b.north; });
        // The lines are simpler than the cells they come from, so two that run close may cross. Then the
        // next one is the one that begins with what is here, or a whole meridian gets the wrong region.
        short here = south;
        for (size_t k = 0; k < c.size(); here = c[k++].above)
            for (size_t n = k; n < c.size() && c[n].north < c[k].north + 3; ++n)
                if (c[n].below == here) {
                    std::rotate(c.begin() + k, c.begin() + n, c.begin() + n + 1);
                    break;
                }
        for (size_t k = 1; k < c.size(); ++k) c[k].north = std::max(c[k].north, c[k - 1].north);
        here = south;
        size_t k = 0;
        for (int j = 0; j < high; ++j) {
            while (k < c.size() && c[k].north <= (j + .5) * 180 / high - 90) here = c[k++].above;
            out.cells[size_t(j) * wide + i] = here;
        }
    }
    return out;
}

static int cellIndex(QPointF p) {
    const int i = std::clamp(int((p.x() + 180) * Surface::wide / 360), 0, Surface::wide - 1);
    const int j = std::clamp(int((p.y() + 90) * Surface::high / 180), 0, Surface::high - 1);
    return j * Surface::wide + i;
}

const Region* Surface::at(QPointF p) const {
    return cells.empty() ? nullptr : &regions[cells[cellIndex(p)]];
}

namespace {
QColor mixed(const QColor& a, const QColor& b, double part) {
    const auto one = [part](int x, int y) { return int(std::lround(x + part * (y - x))); };
    return QColor(one(a.red(), b.red()), one(a.green(), b.green()), one(a.blue(), b.blue()));
}
} // namespace

QColor regionColor(bool dark, const Region& region) {
    // Physical layers can supply a color directly. Ordinary seas recede
    // against the page so climate bands remain legible on land.
    if (region.color.isValid()) return region.color;
    if (!region.warmth) return dark ? "#131c28" : "#eaf0f6";
    return mixed(dark ? "#3f4246" : "#cdccc8", *region.warmth < 0 ? (dark ? "#30639c" : "#82aee8") : (dark ? "#a05c37" : "#f0a67c"), std::abs(*region.warmth));
}

static QJsonObject category(const Region& r, bool dark) {
    return {{"letters", r.letters}, {"words", r.words}, {"color", regionColor(dark, r).name()}};
}

QJsonObject Surface::mapCell(QPointF place) const {
    const auto* r = at(place);
    if (!r) return {{"status","missing"}, {"none",says.value(0, "No region map is available.")}};
    const int k = cellIndex(place);
    auto cell = category(*r, true);
    cell["status"] = "available";
    cell["layer"] = layer;
    cell["index"] = cells[k];
    cell["column"] = k % wide;
    cell["row"] = k / wide;
    cell["width"] = wide;
    cell["height"] = high;
    cell["provenance"] = "Standpoint · fine region boundaries, dark palette";
    cell["validity"] = "Map category at the centre only. Local terrain and sea coverage can differ.";
    return cell;
}

QJsonObject Surface::raster(bool dark) const {
    if (cells.empty() || regions.size() > 256) return {};
    QJsonArray palette, classes;
    for (const auto& region : regions) {
        const auto item = category(region, dark);
        palette.append(item["color"]);
        classes.append(item);
    }
    QByteArray indices;
    indices.reserve(qsizetype(cells.size()));
    for (auto cell : cells) indices.append(char(cell));
    return {{"width",wide},{"height",high},{"palette",palette},{"classes",classes},
            {"indices",QString::fromLatin1(indices.toBase64())}};
}
} // namespace globe
