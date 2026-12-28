#include "nearby_search.h"
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>

NearbySearch::NearbySearch(Link& source, const Look& style)
    : link(source), look(style), radius(new QDoubleSpinBox), budget(new QSpinBox),
      type(new QComboBox), star(new QComboBox), center(new QLabel), hint(new QLabel),
      search(new QPushButton("Search")), next(new QPushButton("Next page")), closeBar(new QPushButton("Close")) {
    setObjectName("nearbySearch");
    hide();
    auto* layout = new QVBoxLayout(this);
    auto* controls = new QHBoxLayout;
    layout->setContentsMargins(12,6,12,6);
    layout->setSpacing(4);
    layout->addLayout(controls);
    layout->addWidget(hint);
    hint->setWordWrap(true);
    hint->setTextFormat(Qt::PlainText);
    center->setTextFormat(Qt::PlainText);
    radius->setDecimals(1);
    radius->setMinimum(.1);
    radius->setSuffix(" pc");
    radius->setValue(5);
    radius->setAccessibleName("Search radius in parsecs");
    radius->setToolTip("Distance from the system you are browsing, in parsecs");
    budget->setMinimum(1);
    budget->setSuffix(" hosts");
    budget->setValue(16);
    budget->setAccessibleName("Host stars per page");
    budget->setToolTip("Maximum stars to check per page. Fewer stars means a quicker search.");
    type->setAccessibleName("Look for");
    type->addItem("Stars");
    type->addItem("Planets","kind=planet");
    type->addItem("Moons","kind=moon");
    type->addItem("Belts","kind=belt");
    star->setAccessibleName("Stellar class");
    star->addItem("Any class");
    for (const auto letter : QString("OBAFGKM")) star->addItem("Class " + QString(letter), "star.class=" + QString(letter));
    controls->addWidget(center);
    controls->addWidget(radius);
    controls->addWidget(budget);
    controls->addWidget(type);
    controls->addWidget(star);
    controls->addWidget(search);
    controls->addWidget(next);
    controls->addStretch();
    controls->addWidget(closeBar);
    search->setObjectName("submit");
    connect(search, &QPushButton::clicked, this, [this] {
        if (!pending.isEmpty()) return link.send("\x1b");
        submit(command());
    });
    connect(next, &QPushButton::clicked, this, [this] { submit("find near more"); });
    connect(closeBar, &QPushButton::clicked, this, [this] { hide(); if (closed) closed(); });
    connect(radius, &QDoubleSpinBox::valueChanged, this, &NearbySearch::updateControls);
    connect(budget, &QSpinBox::valueChanged, this, &NearbySearch::updateControls);
    for (auto* box : {type, star}) connect(box, &QComboBox::currentIndexChanged, this, &NearbySearch::updateControls);
    link.listeners.push_back([this](const QJsonObject& event) { hear(event); });
    refresh();
}

void NearbySearch::refresh() {
    setFont(letters::font(look.small,look.scale));
    setStyleSheet(QString(
        "#nearbySearch {background:%1; border-bottom:1px solid %4;}"
        "#nearbySearch QLabel {color:%3;}"
        "QComboBox, QAbstractSpinBox, QPushButton {color:%2; background:%1; border:1px solid %4; padding:4px 7px;}"
        "QAbstractSpinBox {padding:0 7px;}"
        "QPushButton:hover, QComboBox:hover, QAbstractSpinBox:focus, QPushButton:focus, QComboBox:focus {border-color:%5;}"
        "QPushButton#submit {color:%5;} QPushButton:disabled, QPushButton#submit:disabled {color:%4;}"
        "QComboBox QAbstractItemView {background:%1; color:%2; selection-background-color:%4; selection-color:%2;}")
        .arg(look.page,look.ink,look.thin,look.faint,look.accent));
}

void NearbySearch::open() {
    updateControls();
    show();
    radius->setFocus();
    radius->selectAll();
}

QString NearbySearch::command() const {
    auto text = QString("find near %1 %2").arg(radius->value()).arg(budget->value());
    for (auto* box : {star, type})
        if (box->currentIndex() > 0) text += " " + box->currentData().toString();
    return text;
}

void NearbySearch::submit(const QString& text) {
    pending = text;
    updateControls();
    link.send(text);
}

void NearbySearch::hear(const QJsonObject& event) {
    const auto e = event["entry"].toObject();
    const auto text = e["command"].toString();
    if (e["done"].toBool() && text.startsWith("find near ")) {
        const auto result = e["details"].toObject()["search"].toObject();
        if (!result.isEmpty()) {
            page = result;
            last = text == pending ? command() : QString();
        }
        if (pending == text) pending.clear();
    } else if (!event.contains("now") && !event.contains("prompt") &&
               event["changed"] != "preparing" && event["changed"] != "neighborhood") return;
    updateControls();
}

void NearbySearch::updateControls() {
    const auto field = link.now["neighborhood"].toObject();
    const auto limits = field["search"].toObject();
    const auto host = field["current"].toString();
    if (!limits.isEmpty()) {
        radius->setMaximum(limits["maxPc"].toInt());
        budget->setMaximum(limits["maxHosts"].toInt());
    }
    const auto work = link.now["preparing"].toObject();
    const bool busy = !pending.isEmpty();
    const bool ready = !busy && work.isEmpty() && !limits.isEmpty() && link.now["prompt"].toString().isEmpty();
    const bool same = last == command() && page["center"] == host && page["revision"] == limits["revision"];
    center->setText("Near " + host);
    radius->setEnabled(!busy);
    budget->setEnabled(!busy);
    type->setEnabled(!busy);
    star->setEnabled(!busy);
    search->setText(busy ? "Cancel" : "Search");
    search->setEnabled(ready || (busy && work["command"] == "find"));
    next->setEnabled(ready && same && page["more"].toBool());
    closeBar->setEnabled(!busy);
    if (limits.isEmpty()) hint->setText("No neighborhood available in this system.");
    else if (busy) hint->setText("Searching nearby systems…");
    else if (same) {
        const auto checked = page["offset"].toInt() + page["examined"].toInt();
        hint->setText(QString("%1 of %2 hosts checked. %3%4")
            .arg(checked).arg(page["eligible"].toInt())
            .arg(page["completeVolume"].toBool() ? "Complete catalogue within this radius." : "Fainter stars may be missing.")
            .arg(page["matches"].toInt() ? " Open a row to inspect it without moving Ray." : " No matches on this page."));
    } else {
        const auto cost = type->currentIndex() ? "Generate up to %1 systems per page." : "List up to %1 stars per page.";
        hint->setText(QString(cost).arg(budget->value()) + QString(" Nearest first. The catalogue includes all stars within %1 pc of home and brighter stars beyond.")
            .arg(limits["completePc"].toDouble()));
    }
}
