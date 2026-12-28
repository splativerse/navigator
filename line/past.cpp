#include "past.h"
#include <QDir>
#include <QFileInfo>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollBar>
#include <QUrl>
#include <algorithm>
#include <climits>

namespace {
constexpr int most = 500;                        // entries and notes
constexpr int row = 26, small = 17, under = 20;  // pixels of the figure from one line to the next
constexpr int sign = 14, words = 32, name = 54;  // where signs, words, and the words behind the name of a pane begin
const QMap<QString, QString> paints{{"red", "#ff4646"}, {"green", "#46ff46"}, {"blue", "#4646ff"}};

// Tools write in one generated subdirectory. The session writes surveys
// directly under reports. Check both kinds again on activation.
bool localReport(const QString& path, bool survey = false) {
    const auto output = qEnvironmentVariable("SPLATIVERSE_OUTPUT", survey ? "output" : "");
    if (output.isEmpty() || !path.endsWith(".html") || path.contains(QChar::Null)) return false;
    const auto prefix = QDir(output).absoluteFilePath("reports") + '/';
    if (!path.startsWith(prefix) || QDir::cleanPath(path) != path) return false;
    const auto relative = QStringView(path).sliced(prefix.size());
    if (survey) {
        static const QRegularExpression name("^survey-[0-9a-f]{32}\\.html\\z");
        if (!name.matchView(relative).hasMatch()) return false;
    } else if (relative.count('/') != 1) return false;
    const QFileInfo file(path);
    return file.isFile() && file.canonicalFilePath() == path;
}

QStringList wrapped(const QString& text, int letters) {
    QStringList out;
    for (auto line : text.split('\n')) {
        while (line.size() > letters && letters > 4) {
            auto cut = line.lastIndexOf(' ', letters);
            if (cut < letters / 2) cut = letters;
            out << line.left(cut);
            line = line.mid(cut).trimmed();
        }
        out << line;
    }
    return out;
}
} // namespace

Past::Past(const Look& look) : look(look) {
    setFrameShape(QFrame::NoFrame), setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    resized();
    viewport()->setMouseTracking(true);
}

void Past::resized() { setFont(letters::font(look.small, look.scale)), setMinimumHeight(lines(2)), arrange(); }

double Past::unit() const { return letters::unit(look.small, look.scale); }
std::pair<int, int> Past::begins() const { return {u(sign) - fontMetrics().horizontalAdvance('m') / 2, u(words)}; }
int Past::room() const { return viewport()->width() - u(words) - u(8); }

bool Past::shows(const Item& i) const {
    if (i.entry.isEmpty()) return amount != "quiet" || !i.picture.isNull() || !i.reports.isEmpty();
    if (i.entry.contains("refused") || i.entry["by"].toString().isEmpty()) return true;
    return amount == "all" || (amount == "summary" && !i.entry["view"].toBool());
}

void Past::showing(const QString& to) {
    if (std::exchange(amount, to.isEmpty() ? "summary" : to) != amount) arrange();
}

void Past::entry(const QJsonObject& e) {
    auto it = std::find_if(items.rbegin(), items.rend(), [&](const Item& i) { return i.entry["id"] == e["id"] && !i.entry.isEmpty(); });
    const bool fresh = it == items.rend();
    if (fresh) items.push_back({}), it = items.rbegin();
    if (e["open"].toBool() && !it->entry["open"].toBool()) it->open = true;
    it->entry = e;
    it->reports.clear();
    if (e["done"].toBool() && !e.contains("refused") && e["command"].toString().startsWith("tool ")) {
        for (const auto& value : e["details"].toObject()["reports"].toArray())
            if (const auto path = value.toString(); localReport(path)) it->reports << path;
    }
    const bool last = it == items.rbegin();
    if (items.size() > most) items.erase(items.begin());
    // Who types wants to see what comes of it. What a pane does tears nobody away who reads above.
    if (fresh && shows(items.back())) holds = false, follows |= e["by"].toString().isEmpty();
    arrange();
    if (last && follows && shows(items.back())) reveal(items.back()), holds = items.back().bottom - items.back().top > viewport()->height();
}

int Past::note(const QString& text, const QString& surveyReport) {
    items.push_back({{}, text, {}, false, false});
    if (!surveyReport.isEmpty() && localReport(surveyReport,true)) {
        items.back().reports << surveyReport;
        if (text.endsWith("\n" + surveyReport)) items.back().note.chop(1 + surveyReport.size());
        holds = false;
        follows = true;
    }
    arrange();
    return int(items.size()) - 1;
}
void Past::picture(int place, const QImage& of) {
    if (place >= int(items.size())) return;
    items[place].note.clear(), items[place].picture = of;
    arrange();
}

// Everything gets its place here, and painting only looks it up.
void Past::arrange() {
    auto* bar = verticalScrollBar();
    const QFontMetrics metrics(font());
    const int cell = std::max(1, metrics.horizontalAdvance('m')), right = viewport()->width() - u(8);
    const QColor ink(look.ink), thin(look.thin), faint(look.faint), accent(look.accent);
    pieces.clear(), spots.clear();
    int y = u(4), item = 0;
    const auto put = [&](int x, int middle, const QString& text, const QColor& color) {
        const QRect at(x, middle - metrics.height() / 2, metrics.horizontalAdvance(text) + 1, metrics.height());
        pieces.push_back({Piece::Words, at, text, color, false, item});
        return at.right();
    };
    const auto rule = [&](int x0, int y0, int x1, int y1) { pieces.push_back({Piece::Line, QRect(QPoint(x0, y0), QPoint(x1, y1)), {}, faint, false, item}); };
    const auto link = [&](int x, int middle, const QString& label, Action action, const QString& value) {
        const int end = put(x, middle, label, accent);
        rule(x, middle + u(8), end, middle + u(8));
        spots.push_back({QRect(x, middle - u(9), end - x, u(18)), item, action, value});
        return end + 2 * cell;
    };
    const auto caret = [&](int x, int middle, bool open) { pieces.push_back({Piece::Caret, QRect(x - u(9), middle - u(9), 2 * u(9) + 1, 2 * u(9) + 1), {}, ink, open, item}); };
    // Text over as many lines as it needs. Returns the height below the first.
    const auto text = [&](int x, int middle, const QString& said, const QColor& color, int step) {
        int down = 0;
        for (const auto& line : wrapped(said, std::max(10, (right - x) / cell))) put(x, middle + down, line, color), down += u(step);
        return down - u(step);
    };
    const auto details = [&](const Item& i, int x, int top) {
        const auto d = i.entry["details"].toObject();
        int at = top;
        const auto tools = d["tools"].toArray();
        if (i.entry["command"] == "tool" && !tools.isEmpty()) {
            for (const auto& tool : tools) {
                const auto spec = tool.toObject();
                const auto start = link(x, at, "Insert", Insert, spec["name"].toString());
                const auto usage = "tool " + spec["usage"].toString();
                const auto summary = spec["summary"].toString();
                if (start + metrics.horizontalAdvance(usage + "  " + summary) <= right) {
                    put(put(start, at, usage, ink) + 2 * cell, at, summary, thin);
                } else {
                    at += text(start, at, usage, ink, small) + u(small);
                    at += text(start, at, summary, thin, small);
                }
                at += u(under);
            }
        } else if (d.contains("text")) at += text(x, at, d["text"].toString(), d.contains("rows") ? thin : ink, small) + u(small);
        if (d.contains("rows")) {
            auto heads = d["columns"].toVariant().toStringList();
            // The prompt keeps the original machine-readable field names.
            // In the window, tell the visitor what selecting a row will do.
            if (i.entry["command"].toString().startsWith("find ") && !heads.isEmpty()) {
                if (heads.first() == "kind") heads.first() = "Choose a kind";
                else if (heads.first() == "seed") heads.first() = "Open system";
                else if (heads.first() == "host") heads.first() = "Open system";
            }
            const auto rows = d["rows"].toArray(), clicks = d["clicks"].toArray();
            const int first = d["first"].toInt(int(rows.size())), all = int(rows.size()), count = i.rest ? all : first;
            std::vector<int> wide;
            for (const auto& h : heads) wide.push_back(int(h.size()));
            for (int k = 0; k < count; ++k)
                for (int c = 0; c < int(wide.size()); ++c) wide[c] = std::max(wide[c], int(rows[k].toArray()[c].toString().size()) + (paints.contains(rows[k].toArray()[c].toString()) ? 2 : 0));
            if (count) {
                int total = x;
                std::vector<int> begin, most;
                for (const int w : wide) { // the last column has what is left
                    most.push_back(begin.size() + 1 < wide.size() ? 40 : std::max(40, (right - total) / cell - 1));
                    begin.push_back(total), total += (std::min(w, most.back()) + 3) * cell;
                }
                for (int c = 0; c < int(heads.size()); ++c) put(begin[c], at, heads[c], thin);
                rule(x, at + u(9), std::min(total, right), at + u(9));
                at += u(small + 3);
                for (int k = 0; k < count; ++k, at += u(small)) {
                    if (k < clicks.size()) spots.push_back({QRect(x - cell, at - u(small) / 2, std::min(total, right) - x, u(small)), item, Send, clicks[k].toString()});
                    for (int c = 0; c < int(heads.size()); ++c) {
                        const auto cell_ = rows[k].toArray()[c].toString();
                        const bool paint = paints.contains(cell_);
                        if (paint) pieces.push_back({Piece::Swatch, QRect(begin[c], at - u(4), u(8), u(8)), {}, QColor(paints[cell_]), false, item});
                        put(begin[c] + (paint ? 2 * cell + cell / 2 : 0), at, cell_.size() > most[c] ? cell_.left(most[c] - 2) + ".." : cell_, ink);
                    }
                }
            }
            if (first < all) {
                at += u(4);
                caret(x + u(9), at, i.rest);
                const int bodies = d["bodies"].toInt();
                put(x + u(28), at, i.rest ? "fewer" : QString("%1 more%2").arg(all - first).arg(bodies ? QString(", of %1 %2").arg(bodies).arg(bodies == 1 ? "body" : "bodies") : QString()), thin);
                spots.push_back({QRect(x, at - u(row / 2), right - x, u(row)), item, More, {}});
                at += u(row);
            }
        }
        for (const auto& c : d["commands"].toArray()) {
            const auto command = c.toString();
            const int x1 = put(x, at, command.size() * cell > right - x - 8 * cell ? command.left((right - x) / cell - 11) + ".." : command, thin) + 2 * cell;
            const int x2 = put(x1, at, "copy", ink);
            rule(x1, at + u(8), x2, at + u(8));
            spots.push_back({QRect(x1 - cell, at - u(9), x2 - x1 + 2 * cell, u(18)), item, Copy, command});
            at += u(small);
        }
        return at;
    };
    for (; item < int(items.size()); ++item) {
        auto& i = items[item];
        i.top = i.bottom = y;
        if (!shows(i)) continue;
        if (i.entry.isEmpty()) {
            if (!i.picture.isNull()) {
                const auto size = i.picture.deviceIndependentSize().toSize();
                pieces.push_back({Piece::Picture, QRect(QPoint(u(words), y), size), {}, {}, false, item});
                y += size.height() + u(8);
            } else {
                y += text(u(words), y + u(small / 2), i.note, thin, small) + u(small + 4);
                if (!i.reports.isEmpty()) {
                    link(u(words), y + u(small / 2), "Open report in browser", Report, i.reports.first());
                    y += u(row);
                }
            }
            continue;
        }
        const auto& e = i.entry;
        const auto by = e["by"].toString();
        const bool more = e.contains("details"), typed = by.isEmpty();
        const QColor said = i.open ? ink : thin;
        int middle = y + u(row / 2), left = 0; // left: the middle of the caret
        const int top = y;
        if (typed) {
            put(u(sign) - cell / 2, middle, ">", resting ? thin : accent);
            middle += text(u(words), middle, e[e.contains("typed") ? "typed" : "command"].toString(), ink, small) + u(more ? row : under);
        }
        if (e.contains("refused")) middle += text(typed ? u(words) : u(words + name), middle, e["refused"].toString(), accent, small) + u(under);
        else if (e.contains("summary") || more || !typed) {
            int x = u(words);
            if (typed && more) left = u(words + 9), x = u(words + 28);
            if (!typed) {
                if (more) left = u(sign);
                x = std::max(u(words + name), put(u(words), middle, by, thin) + 2 * cell);
            }
            const auto summary = e["summary"].toString() + (e.contains("more") && !i.open ? QString("   %1 more").arg(e["more"].toInt()) : QString());
            if (more) caret(left, middle, i.open), spots.push_back({QRect(0, (typed ? middle - u(row / 2) : top), viewport()->width(), u(row)), item, Toggle, {}});
            const int line = middle;
            middle += text(x, middle, summary, said, small) + u(more ? row : under);
            if (!i.reports.isEmpty()) {
                int from = x;
                for (int k = 0; k < i.reports.size(); ++k) {
                    const auto label = i.reports.size() == 1 ? QString("Open report in browser")
                                                            : QString("Open report %1 in browser").arg(k + 1);
                    if (from > x && from + metrics.horizontalAdvance(label) > right)
                        from = x, middle += u(under);
                    from = link(from, middle, label, Report, i.reports[k]);
                }
                middle += u(row);
            }
            if (i.open && more) {
                const int bottom = details(i, x, middle);
                rule(left, line + u(12), left, bottom - u(small));
                middle = bottom + u(6);
            }
        }
        for (const auto& n : e["notes"].toArray()) middle += text(u(typed ? words : words + name), middle, n.toString(), thin, small) + u(small);
        i.bottom = y = std::max(top + u(row), middle - u(row / 2));
    }
    tall = y + u(4);
    bar->setPageStep(viewport()->height()), bar->setSingleStep(u(small));
    own = true;
    bar->setRange(0, std::max(0, tall - viewport()->height()));
    own = false;
    if (follows && !holds) to(bar->maximum());
    viewport()->update();
    if (tell) tell(this->text());
}

QString Past::text() const {
    QStringList all;
    int last = INT_MIN;
    auto sorted = pieces; // rows from the top, each from the left
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return std::pair(a.at.center().y(), a.at.x()) < std::pair(b.at.center().y(), b.at.x()); });
    for (const auto& p : sorted) {
        if (p.kind != Piece::Words && p.kind != Piece::Caret) continue;
        const auto word = p.kind == Piece::Caret ? QString(p.open ? "[v]" : "[>]") : p.text;
        if (p.at.center().y() != last) all << word, last = p.at.center().y();
        else all.last() += " " + word;
    }
    return all.join('\n');
}

QRect Past::find(const QString& word, int which) const {
    for (const auto& p : pieces)
        if (p.kind == Piece::Words && p.text.startsWith(word) && !which--) return p.at;
    return {};
}

void Past::paintEvent(QPaintEvent* event) {
    QPainter painter(viewport());
    painter.fillRect(event->rect(), QColor(look.page));
    painter.translate(0, -verticalScrollBar()->value());
    const auto seen = event->rect().translated(0, verticalScrollBar()->value());
    painter.setFont(font());
    if (hover >= 0 && hover < int(spots.size()) && spots[hover].what != Copy) {
        auto back = QColor(look.faint);
        back.setAlpha(70), painter.fillRect(spots[hover].at, back);
    }
    for (const auto& p : pieces) {
        if (!p.at.adjusted(-2, -2, 2, 2).intersects(seen)) continue;
        painter.setPen(p.color);
        switch (p.kind) {
        case Piece::Words: painter.drawText(p.at, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextDontClip, p.text); break;
        case Piece::Line: painter.drawLine(p.at.topLeft(), p.at.bottomRight()); break;
        case Piece::Swatch: painter.fillRect(p.at, p.color); break;
        case Piece::Picture: painter.drawImage(p.at.topLeft(), items[p.item].picture); break;
        case Piece::Caret: {
            painter.fillRect(p.at, QColor(look.page));
            painter.setPen(QColor(look.faint)), painter.drawRect(p.at.adjusted(0, 0, -1, -1));
            const auto c = p.at.center();
            for (int k = 0, n = u(5); k <= n; ++k) {
                painter.setPen(p.color);
                if (p.open) painter.drawLine(c.x() - n + k, c.y() - n / 2 + k, c.x() + n - k, c.y() - n / 2 + k);
                else painter.drawLine(c.x() - n / 2 + k, c.y() - n + k, c.x() - n / 2 + k, c.y() + n - k);
            }
        }
        }
    }
}

const Past::Spot* Past::spot(const QPoint& at) const {
    const auto p = at + QPoint(0, verticalScrollBar()->value());
    for (auto it = spots.rbegin(); it != spots.rend(); ++it) // what lies inside of an entry comes later
        if (it->at.contains(p)) return &*it;
    return nullptr;
}
void Past::mouseMoveEvent(QMouseEvent* e) {
    const auto* s = spot(e->position().toPoint());
    if (std::exchange(hover, s ? int(s - spots.data()) : -1) == hover) return;
    viewport()->setCursor(s ? Qt::PointingHandCursor : Qt::ArrowCursor), viewport()->update();
}
void Past::mousePressEvent(QMouseEvent* e) {
    e->accept();
    const auto* s = e->button() == Qt::LeftButton ? spot(e->position().toPoint()) : nullptr;
    pressedReport = s && s->what == Report ? s->text : QString();
}
void Past::mouseReleaseEvent(QMouseEvent* e) {
    const auto pressed = std::exchange(pressedReport, {});
    const auto* s = e->button() == Qt::LeftButton ? spot(e->position().toPoint()) : nullptr;
    if (!s) return;
    if (s->what == Copy) return copy ? copy(s->text) : void();
    if (s->what == Send) return send ? send(QString(s->text)) : void(); // a copy, since an answer moves the rows
    if (s->what == Insert) return insertTool ? insertTool(QString(s->text)) : void();
    if (s->what == Report) {
        if (pressed != s->text) return;
        if (!localReport(pressed,items[s->item].entry.isEmpty())) {
            items[s->item].reports.removeAll(pressed);
            note("This local report is no longer available.");
        } else if (!openReport || !openReport(QUrl::fromLocalFile(pressed))) {
            note("Could not open the report in your browser.");
        }
        return;
    }
    auto& i = items[s->item];
    const bool rest = s->what == More;
    (rest ? i.rest : i.open) ^= true;
    follows = false; // the row under the hand stays where it is
    arrange();
    if (rest ? i.rest : i.open) reveal(i);
    follows = verticalScrollBar()->value() >= verticalScrollBar()->maximum() - u(row);
}
void Past::to(int value) {
    own = true, verticalScrollBar()->setValue(value), own = false;
}
void Past::scrollContentsBy(int, int) {
    if (!own) follows = verticalScrollBar()->value() >= verticalScrollBar()->maximum() - u(row), holds = false;
    viewport()->update();
}
void Past::reveal(const Item& i) {
    to(std::min(i.top, std::max(verticalScrollBar()->value(), i.bottom + u(4) - viewport()->height())));
}
