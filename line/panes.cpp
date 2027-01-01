#include "panes.h"
#include "ball.h"
#include "settings.h"
#include "card.h"
#include "entry.h"
#include "past.h"
#include "figure.h"
#include "known.h"
#include "value_text.h"
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QHeaderView>
#include <QHelpEvent>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QToolTip>
#include <QTreeWidget>
#include <QTextEdit>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <utility>

// ---- The connection

bool Link::open(const QString& path) {
    socket.connectToServer(path);
    if (!socket.waitForConnected(5000)) return false;
    // The first line says all there is. It stays, and the panes hear it later.
    while (!socket.canReadLine() && socket.waitForReadyRead(5000)) {}
    first = QJsonDocument::fromJson(socket.peek(socket.bytesAvailable()).split('\n')[0]).object()["now"].toObject();
    QObject::connect(&socket, &QLocalSocket::readyRead, &socket, [this] { hear(); });
    QObject::connect(&socket, &QLocalSocket::disconnected, qApp, &QCoreApplication::quit);
    send("hello navigator");
    return true;
}

namespace {
QString written(const QJsonObject& entry) { return entry[entry.contains("typed") ? "typed" : "command"].toString(); }
}
QImage Link::portrait(const QString& id) {
    const auto folder = now["plates"].toString();
    if (folder.isEmpty() || id.isEmpty() || id.contains('/')) return {};
    if (portraitId != id) {
        portraitId = id;
        portraitImage = QImage(QDir(folder).filePath(id + ".png"));
    }
    return portraitImage;
}

void Link::hear() {
    while (socket.canReadLine()) {
        const auto o = QJsonDocument::fromJson(socket.readLine()).object();
        if (o.contains("now")) {
            now = o["now"].toObject();
            for (const auto& e : now["entries"].toArray())
                if (e.toObject()["by"].toString().isEmpty()) history << written(e.toObject());
        }
        if (const auto key = o["changed"].toString(); key == "motion") {
            const auto motion = o["to"].toObject();
            now["illumination"] = motion["illumination"];
            now["debris"] = motion["debris"];
            const auto positions = motion["positions"].toObject();
            auto bodies = now["bodies"].toArray();
            for (auto item : bodies) {
                auto row = item.toObject();
                const auto place = positions.value(row["id"].toString());
                if (place.isObject()) row["place"] = place, item = row;
            }
            now["bodies"] = bodies;
        } else if (!key.isEmpty()) now[key] = o["to"];
        if (o.contains("now") || o["changed"] == "bodies" || o["changed"] == "seed" ||
            (o["changed"] == "plates" && portraitImage.isNull())) portraitId.clear();
        if (o["changed"] == "selection") now["spot"] = o["spot"].toString();
        if (o.contains("prompt")) now["prompt"] = o["prompt"], now["asks"] = o["asks"], now["options"] = o["options"];
        // What the arrow up brings back is what somebody typed.
        if (const auto e = o["entry"].toObject(); !e.isEmpty() && !e["done"].toBool() && e["by"].toString().isEmpty()) history << written(e);
        for (const auto& listener : listeners) listener(o);
    }
}

void Link::menu(QMenu& menu, const QString& id, View from) {
    const auto word = [this](QMenu* in, const QString& label, const QString& text) { in->addAction(label, [this, text] { send(text, text.isEmpty() ? "" : "system"); }); };
    menu.addSection(id);
    for (const auto& way : card::waysOf(*this, id, from)) {
        if (from == View::Spatial && showView && way.line.startsWith("at "))
            menu.addAction(way.name, [this,id] { showView(id, View::Spatial); });
        else if (!way.line.isEmpty()) word(&menu, way.name, way.line);
        else if (way.submenu) card::fillTravel(*menu.addMenu(way.name), *this, id);
        else menu.addAction(way.name, [&menu, action = way.local] { action(&menu, {}); });
    }
    menu.addSeparator();
    word(&menu, "Snapshot", "snapshot " + id);
    menu.addAction("State a value", [this, id] { send("state " + id, "system"); if (typing) typing(); });
    word(&menu, "Why a value", "why " + id);
    menu.addAction("Copy its data", [this, id] {
        for (const auto& b : now["bodies"].toArray())
            if (b.toObject()["id"] == id) QApplication::clipboard()->setText(QString::fromUtf8(QJsonDocument(b.toObject()).toJson(QJsonDocument::Compact)));
    });
}

// ---- What is gray in a pane that is not the active one

void rest(QWidget* w, bool is) { w->setProperty("rest", is), restyle(w); }

QPixmap rested(const QPixmap& picture, const QJsonArray& where, const Look& look) {
    auto image = picture.toImage().convertToFormat(QImage::Format_RGB32);
    const QColor page(look.page), accent(look.accent), thin(look.thin);
    const auto mixed = [&](const QColor& to, double part) { return qRgb(int(std::lround(page.red() + part * (to.red() - page.red()))), int(std::lround(page.green() + part * (to.green() - page.green()))), int(std::lround(page.blue() + part * (to.blue() - page.blue())))); };
    for (const auto& w : where) {
        const auto box = w.toArray();
        const auto at = QRect(QPoint(box[0].toInt(), box[1].toInt()), QPoint(box[2].toInt(), box[3].toInt())) & image.rect();
        for (int y = at.top(); y <= at.bottom(); ++y)
            for (auto* p = reinterpret_cast<QRgb*>(image.scanLine(y)) + at.left(), *end = p + at.width(); p < end; ++p) {
                // The edges of a line on the light page are mixed with it.
                const double part = std::clamp(double(qRed(*p) - page.red()) / (accent.red() - page.red()), 0., 1.), green = std::clamp(double(qGreen(*p) - page.green()) / (accent.green() - page.green()), 0., 1.);
                const double share = std::max(part, green);
                const auto is = mixed(accent, share);
                if (std::abs(qRed(is) - qRed(*p)) < 8 && std::abs(qGreen(is) - qGreen(*p)) < 8 && std::abs(qBlue(is) - qBlue(*p)) < 8) *p = mixed(thin, share);
            }
    }
    auto done = QPixmap::fromImage(image);
    done.setDevicePixelRatio(picture.devicePixelRatio());
    return done;
}

// ---- The figure

struct FigurePane::Page : QWidget {
    Ball ball; // the body at the left
    QPixmap picture, gray;
    bool resting = false;
    QJsonArray places;
    std::function<void(const QString&)> chosen; // go there at once
    std::function<void(const QString&)> kept;   // a body that is clicked keeps its card
    std::function<void(const QString& line)> goes;
    std::function<card::Drawn(QPainter&, const QString&, const QRectF& at)> draws;
    QString open; // the body with the card
    card::Drawn card;
    std::function<void(const QString&, QPoint, const QString&)> asked;
    // A long line of bodies is a strip that one can pull along.
    QJsonObject strip;
    std::function<void(double columns, bool over)> pulled; // since the pull began
    std::optional<QPointF> held;
    bool pulling = false;
    double column() const { return strip["column"].toDouble(); }
    bool onStrip(QPointF p) const {
        p *= picture.devicePixelRatio();
        return !strip.isEmpty() && p.x() >= strip["left"].toDouble() && p.x() <= strip["right"].toDouble();
    }

    explicit Page(const Look& look) : ball(this, look) { setMouseTracking(true), ball.changed = [this] { update(); }; }
    static QRectF area(const QJsonObject& o) { return {o["x"].toDouble(), o["y"].toDouble(), o["width"].toDouble(), o["height"].toDouble()}; }
    void paintEvent(QPaintEvent*) override {
        QPainter g(this);
        g.drawPixmap(0, 0, resting ? gray : picture);
        ball.paint(g, resting);
        card = {};
        for (const auto& v : places) {
            const auto o = v.toObject();
            if (open.isEmpty() || o["what"] != "body" || o["body"] != open) continue;
            const auto at = area(o);
            const double fine = picture.devicePixelRatio();
            card = draws(g, open, {at.topLeft() / fine, at.size() / fine});
            break;
        }
    }
    void close() { open.clear(), card = {}, update(); }
    // The smallest place that holds the point, a little wider than it is drawn.
    QJsonObject place(QPointF p) const {
        p *= picture.devicePixelRatio(); // the map counts the pixels of the picture
        QJsonObject found;
        double least = 0;
        for (const auto& v : places) {
            const auto o = v.toObject();
            const auto at = area(o);
            const double wide = at.width() * at.height();
            if (o.contains("body") && at.adjusted(-5, -5, 5, 5).contains(p) && (found.isEmpty() || wide < least)) found = o, least = wide;
        }
        return found;
    }
    QString body(QPointF p) const { return card.box.contains(p) ? QString() : place(p)["body"].toString(); }
    const card::Way* way(QPointF p) const {
        for (const auto& w : card.ways)
            if (w.box.contains(p)) return &w;
        return nullptr;
    }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton && !card.box.contains(e->position()) && ball.press(e->position())) return;
        if (e->button() == Qt::LeftButton && onStrip(e->position()) && !card.box.contains(e->position())) held = e->globalPosition();
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        const double far = held ? (held->x() - e->globalPosition().x()) * picture.devicePixelRatio() : 0;
        if (held && (pulling || std::abs(far) > 6)) return pulling = true, setCursor(Qt::ClosedHandCursor), pulled(far / column(), false);
        if (ball.holds()) return void(ball.move(e->position()));
        if (card.box.contains(e->position())) return ball.leave(), setCursor(way(e->position()) ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (ball.move(e->position())) return;
        setCursor(body(e->position()).isEmpty() ? onStrip(e->position()) ? Qt::OpenHandCursor : Qt::ArrowCursor : Qt::PointingHandCursor);
    }
    bool opened = false;
    void mouseDoubleClickEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton) return;
        const auto id = body(e->position());
        if (!id.isEmpty() && id == open) {
            opened = true;
            chosen(id);
        }
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (std::exchange(opened, false)) return;
        const auto from = std::exchange(held, {});
        if (std::exchange(pulling, false)) return setCursor(Qt::OpenHandCursor), pulled((from->x() - e->globalPosition().x()) * picture.devicePixelRatio() / column(), true);
        if (e->button() != Qt::LeftButton || ball.release(e->position())) return;
        if (const auto* to = way(e->position())) {
            if (auto local = to->local) return local(this, mapToGlobal(to->box.bottomLeft().toPoint()));
            const auto line = to->line; // the card goes with it
            if (!line.startsWith("at ") && !line.startsWith("site ")) kept({});
            return goes(line);
        }
        if (card.box.contains(e->position())) return;
        ball.clearSelection();
        const auto at = place(e->position());
        const auto id = at["body"].toString(), what = at["what"].toString();
        if (id.isEmpty()) return kept({});
        // The path at the top and the sign for the way up lead there at once.
        what == "breadcrumb" || what == "up" ? chosen(id) : kept(id);
    }
    void leaveEvent(QEvent*) override { ball.leave(); }
    void contextMenuEvent(QContextMenuEvent* e) override {
        if (card.box.contains(e->pos())) return asked(open, e->globalPos(), ball.spot(open));
        const auto [id, spot] = ball.destination(e->pos());
        asked(id.isEmpty() ? body(e->pos()) : id, e->globalPos(), spot);
    }
    bool event(QEvent* e) override {
        if (e->type() != QEvent::ToolTip) return QWidget::event(e);
        const auto* help = static_cast<QHelpEvent*>(e);
        QToolTip::showText(help->globalPos(), body(help->pos()), this);
        return true;
    }
};

FigurePane::FigurePane(Link& link, const Look& look, const QString& program) : link(link), look(look), program(program), page(new Page(look)), scroll(new QScrollArea),
      // In memory, where there is such a folder.
      folder((QFileInfo("/dev/shm").isWritable() ? QString("/dev/shm") : QDir::tempPath()) + "/navigator-XXXXXX") {
    auto* all = new QVBoxLayout(this);
    all->setContentsMargins(0, 0, 0, 0), all->addWidget(scroll);
    scroll->setWidget(page), scroll->setFrameShape(QFrame::NoFrame), scroll->setAlignment(Qt::AlignCenter), scroll->setFocusPolicy(Qt::NoFocus);
    setFocusProxy(scroll); // the arrows move it, if it is larger than the pane
    page->chosen = [this](const QString& id) { this->link.now["asks"].toString() == "body" ? this->link.send(id) : this->link.send("at " + id, "system"); };
    page->kept = [this](const QString& id) {
        if (!id.isEmpty() && this->link.now["asks"].toString() == "body") return page->chosen(id);
        highlight(id);
        if (selected) selected(id);
    };
    page->ball.send = [this](const QString& line) { this->link.send(line, "system"); };
    page->ball.chosen = [this](const QString& id) {
        if (!surfacePick || this->link.now["asks"].toString() == "body") return page->kept(id);
        surfacePick(id,page->ball.spot(id));
    };
    page->goes = [this](const QString& line) { this->link.send(line, "system"); };
    page->draws = [this](QPainter& g, const QString& id, const QRectF& at) {
        for (const auto& b : this->link.now["bodies"].toArray()) {
            if (b.toObject()["id"] != id) continue;
            const auto room = page->ball.beside(id, QRectF(page->visibleRegion().boundingRect()).adjusted(8, 8, -8, -8));
            const auto drawn = card::draw(g, this->look, QColor(page->resting ? this->look.thin : this->look.accent), b.toObject(), at.center(), std::min(at.width(), at.height()) / 2, room, card::waysOf(this->link, id, Link::View::System, page->ball.spot(id)), page->ball.rows(id), this->link.portrait(id));
            if (this->link.tell) {
                QJsonArray ways;
                for (const auto& w : drawn.ways) {
                    const auto screen = page->mapToGlobal(w.box.center());
                    ways.append(QJsonObject{{"way", w.name}, {"line", w.line}, {"x", w.box.center().x()},
                                            {"y", w.box.center().y()}, {"screen", QJsonArray{screen.x(),screen.y()}}});
                }
                this->link.tell(QJsonDocument(QJsonObject{{"card", id}, {"ways", ways}}).toJson(QJsonDocument::Compact));
            }
            return drawn;
        }
        return card::Drawn{};
    };
    page->pulled = [this](double columns, bool over) {
        if (!moving) moving = true, begun = page->strip["from"].toDouble();
        move(begun + columns, over);
    };
    // The wheel moves the strip along, if it is turned sideways or with Shift.
    // Flush the departure column ahead of a focus change on this socket.
    // A delayed reply must never let the timer pan the destination.
    link.finishPan = [this] { if (settle.isActive()) move(from, true); };
    settle.setSingleShot(true), settle.setInterval(400);
    settle.callOnTimeout(this, [this] { move(from, true); });
    page->asked = [this](const QString& id, QPoint at, const QString& spot) { ask(at, id, spot); };
    soon.setSingleShot(true), soon.setInterval(150);
    soon.callOnTimeout(this, [this] { draw(); });
    connect(&drawing, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) trouble("The figure needs python3: " + drawing.errorString());
    });
    // It stays and draws one picture after another. It ends with this window.
    connect(&drawing, &QProcess::readyReadStandardOutput, this, [this] {
        while (drawing.canReadLine()) take(QJsonDocument::fromJson(drawing.readLine()).object()["error"].toString());
    });
    connect(&drawing, &QProcess::finished, this, [this] {
        busy = false;
        trouble("The figure is no longer drawn: " + QString::fromUtf8(drawing.readAllStandardError()).trimmed().section('\n', -1));
    });
    link.listeners.push_back([this](const QJsonObject& o) {
        const auto key = o["changed"].toString();
        if (o.contains("now") || key == "at" || key == "illumination" || key == "motion" || key == "settings") {
            const auto& now = this->link.now;
            const auto sources = now["illumination"].toObject()[now["at"].toString()].toArray();
            page->ball.illumination(now["settings"].toObject()["night"].toString(Settings::nightDefault) == "on" ? sources : QJsonArray{});
            page->update();
        }
        if (o.contains("now") || key == "observer" || key == "at" || key == "settings") {
            const auto& now = this->link.now;
            page->ball.follow(now["settings"].toObject()["follow"] == "on" ? now["observer"].toObject() : QJsonObject{});
            page->update();
        }
        if (key == "selection" && (o["origin"] == "navigator" || o["sync"].toBool() || o["to"].toString().isEmpty())) {
            page->ball.restoreSpot(o["to"].toString(),o["spot"].toString());
            page->update();
        }
        if (key == "shown" || key == "loading" || key == "running" || key == "canSampleShore") page->update();
        if (key == "at" || key == "seed") {
            if (key == "seed") endPan();
            page->close();
            page->ball.clearSelection();
            for (auto* menu : findChildren<QMenu*>()) menu->close();
        }
        if (o.contains("now") || key == "at" || key == "bodies" || key == "passing" || key == "seed" || key == "about") written = false;
        if (o.contains("now") || key == "at" || key == "bodies" || key == "plates" || key == "passing" || key == "from" || key == "seed" || key == "about" || key == "settings") QTimer::singleShot(0, this, [this] { draw(); });
    });
}

FigurePane::~FigurePane() { link.finishPan = {}; figure::end(drawing); }

double FigurePane::column() const {
    return moving ? from : link.now["from"].toDouble();
}

void FigurePane::highlight(const QString& id) {
    if (id == page->open) return;
    page->close();
    page->open = id;
}

void FigurePane::active(bool is) { page->resting = !is, page->update(); }

void FigurePane::keyPressEvent(QKeyEvent* e) {
    if (e->key() != Qt::Key_Escape || page->open.isEmpty()) return e->ignore();
    page->ball.clearSelection();
    page->kept({});
}

void FigurePane::move(double to, bool over) {
    const double most = std::max(0., page->strip["of"].toDouble() - page->strip["columns"].toDouble());
    from = std::clamp(to, 0., most);
    if (!over) return draw();
    moving = false, settle.stop();
    link.send("pan " + QString::number(from, 'f', 2), "system");
}

void FigurePane::wheelEvent(QWheelEvent* e) {
    const auto turned = e->angleDelta();
    const double notches = (turned.x() ? turned.x() : e->modifiers() & Qt::ShiftModifier ? turned.y() : 0) / 120.;
    if (!notches || page->strip.isEmpty()) return e->ignore();
    if (!moving) moving = true, from = page->strip["from"].toDouble();
    settle.start();
    move(from - notches, false);
}

void FigurePane::ask(const QPoint& at, const QString& id, const QString& spot) {
    QMenu menu(this);
    if (!spot.isEmpty()) {
        menu.addSection(id + "   " + spot);
        for (const auto& way : card::inspections(link, id, spot))
            menu.addAction(way.name, this, [this, command = way.line] { link.send(command, "system"); });
        for (const auto& way : card::destinations(link, id, spot))
            if (way.line.startsWith("go " + id + " " + spot))
                menu.addAction(way.name, this, [this, command = way.line] { link.send(command, "system"); });
        menu.addAction("Copy coordinates", [spot] { QApplication::clipboard()->setText(spot); });
        menu.addSeparator();
    }
    if (!id.isEmpty()) link.menu(menu, id, Link::View::System), menu.addSeparator();
    if (more) more(menu);
    menu.exec(at);
}

void FigurePane::draw() {
    if (!isVisible()) return;
    // A nearby hop can deliver focus and catalogue in separate socket
    // reads. Wait for the matching row before asking either renderer.
    const auto bodies = link.now["bodies"].toArray();
    const auto at = link.now["at"].toString();
    if (at.isEmpty() || std::none_of(bodies.begin(), bodies.end(), [&](const auto& row) {
        return row.toObject()["id"] == at;
    })) return;
    if (busy) return void(stale = true);
    stale = false;
    // An upright scroll bar takes room, and always has it.
    const int width = int((scroll->maximumViewportSize().width() - scroll->verticalScrollBar()->sizeHint().width()) * devicePixelRatioF() / letters::whole(devicePixelRatioF()));
    const auto data = folder.filePath("system.jsonl");
    if (!std::exchange(written, true)) {
        title = figure::title(link.now);
        if (const auto why = figure::write(data, link.now, link.now["at"].toString()); !why.isEmpty()) return trouble(why);
        page->ball.tell = link.tell;
        page->ball.ask(link.now["at"].toString(), data);
    }
    auto now = link.now;
    if (moving) now["from"] = from; // the line hears of it when the move is over
    auto words = figure::arguments(program, data, now, now["at"].toString(), look.mode, width, folder.filePath("figure"), folder.filePath("map")).mid(1);
    // The map beside a body: open where nothing circles it, unless somebody has decided otherwise.
    const auto all = now["bodies"].toArray();
    const bool others = std::any_of(all.begin(), all.end(), [&](const auto& b) { const auto o = b.toObject(); return o["parent"] == now["at"] && o["kind"] != "ring"; });
    words << "--turning" << "--atlas" << now["settings"].toObject()[others ? "atlas-with-others" : "atlas"].toString(others ? "closed" : "open");
    // Bare bytes are faster than a PNG, but there are only dark ones.
    if (look.mode == "dark") words.replace(words.indexOf("--draw"), "--raw");
    if (drawing.state() == QProcess::NotRunning) drawing.start("python3", {program, "--serve"});
    drawing.write(QJsonDocument(QJsonArray::fromStringList(words)).toJson(QJsonDocument::Compact) + "\n");
    busy = true, asked = now["at"].toString();
}

void FigurePane::take(const QString& error) {
    busy = false;
    if (stale) QTimer::singleShot(0, this, [this] { draw(); }); // something changed meanwhile
    // A new graph or selection invalidated the submitted input file.
    // A thumbnail completion alone leaves that input valid.
    if (!written) return;
    if (!error.isEmpty()) return trouble(error);
    QFile map(folder.filePath("map")), bare(folder.filePath("figure"));
    if (!map.open(QIODevice::ReadOnly)) return trouble("The figure cannot be read.");
    const auto what = QJsonDocument::fromJson(map.readAll()).object();
    if (const int wide = what["width"].toInt(), high = what["height"].toInt(); look.mode != "dark") page->picture.load(folder.filePath("figure-light.png"));
    else if (bare.open(QIODevice::ReadOnly) && wide > 0 && bare.size() == qint64(wide) * high * 4) {
        const auto bytes = bare.readAll();
        page->picture = QPixmap::fromImage(QImage(reinterpret_cast<const uchar*>(bytes.constData()), wide, high, QImage::Format_RGBX8888).copy());
    } else return trouble("The figure cannot be read.");
    page->places = what["places"].toArray(), page->strip = what["strip"].toObject();
    page->picture.setDevicePixelRatio(devicePixelRatioF() / letters::whole(devicePixelRatioF()));
    page->gray = rested(page->picture, what["accents"].toArray(), look);
    page->resize(page->picture.deviceIndependentSize().toSize());
    page->ball.put(page->places, page->picture.devicePixelRatio());
    if (!link.now.contains("canSampleShore") && asked == link.now["at"] && card::partialSea(link, asked))
        link.send("@site-capabilities");
    if (link.now.value("settings").toObject()["follow"] == "on") page->ball.follow(link.now["observer"].toObject());
    if (link.now["settings"].toObject()["sync"] == "on")
        page->ball.restoreSpot(link.now["selection"].toString(), link.now["spot"].toString());
    page->update();
    const auto bodies = what["bodies"].toArray();
    if (drawn) drawn(page->size());
    if (!link.tell) return;
    const auto plates = std::count_if(page->places.begin(), page->places.end(), [](const auto& p) { return p.toObject()["drawn"].toBool(); });
    link.tell(QJsonDocument(QJsonObject{{"shows", asked}, {"title", title}, {"mode", look.mode}, {"width", page->width()}, {"room", scroll->viewport()->width()}, {"places", page->places.size()}, {"plates", int(plates)}, {"from", page->strip["from"]}, {"of", page->strip["of"]},
                                                 {"back", int(std::count_if(bodies.begin(), bodies.end(), [](const auto& b) { return b.toObject()["back"].toBool(); }))}}).toJson(QJsonDocument::Compact));
}

// ---- The line

LinePane::LinePane(Link& link, const Look& look, const QString& program)
    : link(link), look(look), program(program), past(new Past(look)), prompt(new QLabel(">")), choices(new QLabel), entry(new Entry) {
    entry->cursor = [this] { return QColor(entry->resting ? this->look.thin : this->look.accent); };
    past->installEventFilter(entry);
    past->copy = [this](const QString& text) { QGuiApplication::clipboard()->setText(text), note("Copied: " + text); };
    past->send = [this](const QString& text) { this->link.send(text); };
    past->openReport = QDesktopServices::openUrl;
    past->insertTool = [this](const QString& name) {
        if (!this->link.now["prompt"].toString().isEmpty() || !entry->text().isEmpty()) {
            note("Finish or clear the current prompt before inserting a diagnostic.");
            return;
        }
        entry->setText("tool " + name + " ");
        entry->setFocus();
    };
    if (link.tell) past->tell = [this, last = QString()](const QString& text) mutable { if (std::exchange(last, text) != text) this->link.tell(QJsonDocument(QJsonObject{{"past", text}}).toJson(QJsonDocument::Compact)); };
    choices->setTextFormat(Qt::RichText), choices->setWordWrap(true), choices->setFocusPolicy(Qt::NoFocus);
    choices->setTextInteractionFlags(Qt::LinksAccessibleByMouse), choices->hide();
    bottom->addWidget(prompt), bottom->addWidget(entry, 1);
    resized();
    auto* all = new QVBoxLayout(this);
    all->setContentsMargins(0, 0, 0, 0), all->setSpacing(0);
    all->addWidget(past, 1), all->addWidget(choices), all->addLayout(bottom);
    setFocusProxy(entry);

    entry->history = &link.history;
    entry->escape = [this] { this->link.send("\x1b"); };
    entry->tidy = [this] { past->clear(); };
    entry->ask = [this](const QString& text) { this->link.send("\t" + text); };
    entry->offer = [this](const QStringList& names) { offer(QJsonArray::fromStringList(names)); };
    connect(entry, &QLineEdit::returnPressed, this, [this] { this->link.send(entry->text()), entry->clear(), entry->back = 0; });
    // An answer goes off at once. A name that Tab has offered only completes the line.
    connect(choices, &QLabel::linkActivated, this, [this](const QString& to) {
        const auto option = QUrl::fromPercentEncoding(to.toLatin1()), text = entry->text();
        if (!this->link.now["prompt"].toString().isEmpty() && text.isEmpty()) return this->link.send(option);
        entry->setText(text.left(text.lastIndexOf(' ') + 1) + option + " ");
        entry->setFocus(), offer(this->link.now["options"].toArray());
    });
    past->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(past, &QWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        QMenu menu(this);
        // As for a command clicked in history, show the answer even in quiet mode.
        auto* tools = menu.addAction("List diagnostics", [this] { this->link.send("tool"); });
        tools->setEnabled(this->link.now["prompt"].toString().isEmpty());
        menu.addAction("Copy all that shows", [this] { QGuiApplication::clipboard()->setText(past->text()); });
        auto* how = menu.addMenu("How much shows");
        const auto is = this->link.now["settings"].toObject()["lines"].toString("summary");
        for (const auto& [word, what] : {std::pair{"quiet", "What was typed, and faults"}, {"summary", "Also what the panes did"}, {"all", "Everything, also how the view moved"}}) {
            auto* one = how->addAction(what, [this, word] { this->link.send(QString("set lines ") + word, "line"); });
            one->setCheckable(true), one->setChecked(is == word);
        }
        if (more) menu.addSeparator(), more(menu);
        menu.exec(past->mapToGlobal(at));
    });
    link.listeners.push_back([this](const QJsonObject& change) { hear(change); });
}

void LinePane::resized() {
    past->resized();
    for (QWidget* w : {static_cast<QWidget*>(choices), static_cast<QWidget*>(prompt), static_cast<QWidget*>(entry)}) w->setFont(letters::font(look.small, look.scale));
    // The sign and the words begin where they do in the history.
    const auto [sign, words] = past->begins();
    const int gap = words - sign - prompt->fontMetrics().horizontalAdvance('>') - 2; // 2: inside of a QLineEdit
    bottom->setContentsMargins(sign, 2, 4, int(std::lround(8 * letters::unit(look.small, look.scale)))), bottom->setSpacing(std::max(0, gap));
    choices->setContentsMargins(words, 2, 4, 2);
}

// With Ctrl the wheel changes the size, as elsewhere. The history lets it through.
void LinePane::wheelEvent(QWheelEvent* e) {
    if (!(e->modifiers() & Qt::ControlModifier) || !sized) return e->ignore();
    turned += e->angleDelta().y();
    if (const int steps = turned / 120) turned -= 120 * steps, sized(steps);
}

void LinePane::active(bool is) {
    past->active(is), rest(prompt, !is);
    entry->resting = !is, entry->update();
}

int LinePane::lowest() const { return past->lines(8) + 12 + entry->sizeHint().height() + 4; }

void LinePane::hear(const QJsonObject& o) {
    if (o.contains("now")) {
        past->showing(link.now["settings"].toObject()["lines"].toString());
        for (const auto& e : link.now["entries"].toArray()) past->entry(e.toObject());
    }
    if (o["changed"] == "settings") past->showing(o["to"].toObject()["lines"].toString());
    if (o.contains("now") || o.contains("prompt") || o["changed"] == "at" || o["changed"] == "bodies") ask();
    if (o.contains("diagnostic")) note(o["diagnostic"].toString());
    if (o.contains("entry")) past->entry(o["entry"].toObject()), inside = !o["entry"].toObject()["done"].toBool();
    if (o["from"] == "survey" && o.contains("survey") && !o.contains("refused"))
        past->note(o["said"].toString(), o["survey"].toObject()["report"].toString());
    else for (const char* key : {"said", "refused"}) // the entry says it, unless no command did
        if (!inside && o.contains(key)) note(o[key].toString());
    if (o.contains("picture")) {
        if (o["plate"].toBool() || o["rendered"].toBool()) paste(o["picture"].toString(), o["of"].toString());
        else put(o["of"].toString());
    }
    if (o.contains("completed")) entry->answer(o["of"].toString(), o["completed"].toString(), o["offers"].toVariant().toStringList());
}

void LinePane::ask() {
    const auto question = link.now["prompt"].toString();
    // Where one is, from where short names go.
    const auto at = link.now["at"].toString();
    const auto root = link.now["bodies"].toArray().at(0).toObject()["id"].toString();
    prompt->setText(!question.isEmpty() ? question : root.isEmpty() || at.isEmpty() || at == root ? ">" : at + " >");
    entry->setPlaceholderText(question.isEmpty() ? "type a word, or help" : "");
    offer(link.now["options"].toArray());
}

void LinePane::offer(const QJsonArray& options) {
    QStringList links;
    for (const auto& o : options)
        links << QString("<a href=\"%1\" style=\"color:%2; text-decoration:none\">%3</a>").arg(QString::fromLatin1(QUrl::toPercentEncoding(o.toString())), look.thin, o.toString().toHtmlEscaped());
    choices->setText(links.join("&nbsp; ")), choices->setVisible(!links.isEmpty());
}

void LinePane::note(const QString& text) { past->note(text); }

// Drawn here once more, for the width of the history, since letters of whole
// pixels do not shrink well. It stays as it was.
void LinePane::put(const QString& of) {
    if (!pictures++ && past->sight() < past->lines(12) && grow) grow();
    const auto file = folder.filePath(QString("snapshot-%1").arg(pictures));
    if (const auto why = figure::write(file + ".jsonl", link.now, of); !why.isEmpty()) return note(why);
    const int place = past->note("the figure is being drawn"); // more lines may come before it is there
    const double fine = devicePixelRatioF() / letters::whole(devicePixelRatioF()); // pixels of the picture for one of Qt's
    const int room = int(past->room() * fine);
    auto* run = new QProcess(this);
    connect(run, &QProcess::finished, this, [=, this](int) {
        QImage picture(file + "-" + look.mode + ".png");
        picture.setDevicePixelRatio(fine);
        run->deleteLater();
        if (picture.isNull()) return void(note("The snapshot cannot be drawn."));
        past->picture(place, picture);
        if (link.tell) link.tell(QString("{\"snapshot\":\"%1\",\"width\":%2,\"room\":%3}").arg(of).arg(picture.width()).arg(room));
    });
    run->start("python3", figure::arguments(program, file + ".jsonl", link.now, of, look.mode, room, file));
}

// A body drawn large is there already, and only gets smaller here.
void LinePane::paste(const QString& file, const QString& of) {
    if (!pictures++ && past->sight() < past->lines(12) && grow) grow();
    QImage picture(file);
    if (picture.isNull()) return note("The picture of " + of + " cannot be read.");
    const int place = past->note(of);
    QTimer::singleShot(100, this, [=, this]() mutable { // the pane has its new height then
        const double fine = devicePixelRatioF() / letters::whole(devicePixelRatioF());
        const QSize room(int(past->room() * fine), int(std::max(past->sight(), past->lines(8)) * fine));
        if (picture.width() > room.width() || picture.height() > room.height()) picture = picture.scaled(room, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        picture.setDevicePixelRatio(fine);
        past->picture(place, picture);
        if (link.tell) link.tell(QString("{\"pasted\":\"%1\",\"width\":%2}").arg(of).arg(picture.width()));
    });
}

// ---- The values

ValuesPane::ValuesPane(Link& link, const Look& look) : link(link), look(look), title(new QLabel), rows(new QTreeWidget), explanation(new QTextEdit) {
    explanation->setReadOnly(true);
    explanation->setAccessibleName("Property explanation");
    explanation->setFrameShape(QFrame::NoFrame);
    explanation->hide();
    title->setTextFormat(Qt::PlainText);
    setFocusProxy(rows);
    resized();
    rows->setColumnCount(3), rows->setHeaderHidden(true), rows->setRootIsDecorated(false), rows->setIndentation(0);
    rows->setFrameShape(QFrame::NoFrame), rows->setFocusPolicy(Qt::NoFocus), rows->setSelectionMode(QAbstractItemView::NoSelection), rows->setContextMenuPolicy(Qt::CustomContextMenu);
    rows->header()->setStretchLastSection(false), rows->header()->setSectionResizeMode(QHeaderView::ResizeToContents), rows->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* all = new QVBoxLayout(this);
    all->setContentsMargins(0, 0, 0, 0), all->setSpacing(0), all->addWidget(title), all->addWidget(rows, 3);
    all->addWidget(explanation, 2);
    rows->setCursor(Qt::PointingHandCursor);
    rows->setHeaderHidden(false);
    rows->setHeaderLabels({"Explain", "Value", "Unit"});
    connect(rows, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* row) {
        if (row->data(0, Qt::UserRole).toBool()) return whole = !whole, QTimer::singleShot(0, this, [this] { show(); });
        if (const auto key = row->data(0, Qt::UserRole + 1).toString(); !key.isEmpty()) explain(key);
    });
    connect(rows, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        const auto* row = rows->itemAt(at);
        if (!row) return;
        const auto key = row->data(0, Qt::UserRole + 1).toString();
        if (key.isEmpty() || key == "map") return;
        const auto name = subject() + "." + key;
        QMenu menu(this);
        menu.addSection(name);
        menu.addAction("State it", [this, name] { this->link.send("state " + name, "values"); if (this->link.typing) this->link.typing(); });
        menu.exec(rows->viewport()->mapToGlobal(at));
    });
    link.listeners.push_back([this](const QJsonObject& o) {
        const auto key = o["changed"].toString();
        if (o.contains("now") || key == "at" || key == "bodies") {
            requested.clear();
            explanation->hide();
            show();
        }
        const auto e = o["entry"].toObject();
        if (requested.isEmpty() || !e["done"].toBool() || e["by"] != "values" || e["command"] != requested) return;
        const auto text = e["details"].toObject()["text"].toString();
        auto answer = e["summary"].toString();
        if (!text.isEmpty()) answer += "\n" + text;
        if (e.contains("refused")) answer = e["refused"].toString();
        explanation->setPlainText(answer.trimmed());
    });
}

void ValuesPane::explain(const QString& property) {
    const auto query = "why " + subject() + "." + property;
    if (requested == query) {
        requested.clear();
        return explanation->hide();
    }
    requested = query;
    explanation->setPlainText(property == "map" ? "Reading Standpoint…" : "Reading " + property + "…");
    explanation->show();
    link.send(query, "values");
}

void ValuesPane::resized() {
    explanation->setFont(letters::font(look.small, look.scale));
    explanation->setStyleSheet(QString("QTextEdit {background:%1; color:%2; border-top:1px solid %3; padding:4px;}")
                                  .arg(look.page, look.ink, look.faint));
    rows->header()->setFont(explanation->font());
    rows->header()->setStyleSheet(QString("QHeaderView::section {background:%1; color:%2; border:0; padding:3px;}")
                                      .arg(look.page, look.thin));
    title->setFont(letters::font(look.large, look.scale)), title->setContentsMargins(8, 8, 8, 4);
    rows->setFont(letters::font(look.small, look.scale)), rows->setMinimumWidth(0);
    show();
}

void ValuesPane::active(bool is) { resting = !is, rest(title, resting), show(); }

void ValuesPane::show() {
    const auto at = subject();
    if (requested.section('.', 0, -2) != "why " + at) {
        requested.clear();
        explanation->hide();
    }
    title->setText((selected.isEmpty() ? "Focus   " : "Selected   ") + at);
    rows->clear();
    for (const auto& b : link.now["bodies"].toArray()) {
        const auto body = b.toObject();
        if (body["id"] != at) continue;
        const auto property = [&](const QString& name, const QString& label = {}) {
            const auto v = body[name].toObject();
            const auto origin = v["origin"].toString();
            const bool none = v["value"].isNull() || v["value"].isUndefined();
            // The signs of the figure.
            const auto sign = none ? "" : origin == "drawn" ? "*" : origin == "follows" ? "=" : "";
            const auto value = sign + valueText(v.value("value"));
            auto* row = new QTreeWidgetItem(rows, {label.isEmpty() ? name : label, valueCell(value), none ? QString() : v["unit"].toString()});
            row->setData(0, Qt::UserRole + 1, name);
            const auto note = v[none ? "none" : "note"].toString();
            const auto source = origin.isEmpty() ? QString() : " · " + origin;
            for (int column = 0; column < 3; ++column)
                row->setToolTip(column, "Why " + name + "?  " + value + source + (note.isEmpty() ? "" : "\n" + note));
        };
        auto* standpoint = new QTreeWidgetItem(rows, {"Standpoint", "View"});
        standpoint->setData(0, Qt::UserRole + 1, "map");
        standpoint->setForeground(1, QColor(resting ? look.thin : look.accent));
        standpoint->setToolTip(0, "Show available measurements, map layers and model limits");
        auto names = knownFirst(body.keys());
        // Keep the surface and the interior distinct. The provider owns
        // applicability, units, limits and the reason for a missing value.
        if (body["heat-below"].isObject() || body["buried-water"].isObject()) {
            const auto caption = [&](QString line, const QString& color) {
                // Spanned rows only get the combined width of the three
                // content-sized columns. Wrap at a word in the fixed font.
                for (int start = 0; line.size() - start > 28;) {
                    const int end = line.lastIndexOf(' ', start + 28);
                    if (end <= start) break;
                    line[end] = '\n';
                    start = end + 1;
                }
                auto* row = new QTreeWidgetItem(rows, {line});
                row->setFirstColumnSpanned(true);
                row->setForeground(0, QColor(color));
            };
            caption("Water and heat estimates", look.accent);
            QStringList notes;
            for (const auto& [key, label] : std::initializer_list<std::pair<QString,QString>>{
                    {"water","Surface water"}, {"buried-water","Buried water"}, {"ice-shell","Ice shell"},
                    {"ice-column","Ice inventory"}, {"heat-below","Heat flux"}, {"heat-rock","Rock heat"}, {"heat-tide","Tidal heat"}}) {
                if (!body[key].isObject()) continue;
                property(key, label);
                names.removeAll(key);
                for (const auto* reason : {"none", "note"}) {
                    const auto text = body[key].toObject()[reason].toString();
                    // A derived value may already include an input's reason.
                    if (text.isEmpty() || std::any_of(notes.cbegin(), notes.cend(), [&](const auto& note) {
                            return note == text || note.endsWith(", " + text);
                        })) continue;
                    notes << text;
                    caption(text, look.thin);
                }
            }
            caption("Other properties", look.accent);
        }
        int left = 0;
        for (const auto& name : names) {
            if (!body[name].isObject()) continue;
            if (!whole && !known.contains(name) && !name.startsWith("envelope-") &&
                body[name].toObject()["origin"] != "stated") { ++left; continue; }
            property(name);
        }
        auto* more = new QTreeWidgetItem(rows, {whole ? "fewer" : "more", whole ? QString() : QString::number(left)});
        more->setData(0, Qt::UserRole, true), more->setForeground(0, QColor(resting ? look.thin : look.accent)), more->setForeground(1, more->foreground(0));
        int wide = rows->verticalScrollBar()->sizeHint().width() + 8;
        for (int k = 0; k < 3; ++k) rows->resizeColumnToContents(k), wide += rows->columnWidth(k);
        rows->setMinimumWidth(std::max(rows->minimumWidth(), wide)); // so that it does not jump from body to body
    }
}
