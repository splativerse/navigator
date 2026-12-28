#pragma once
#include "panes.h"

class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QPushButton;

// A form for the session's find command. Past owns the result rows.
class NearbySearch : public QWidget {
  public:
    NearbySearch(Link& source, const Look& style);
    void open();
    void refresh();
    std::function<void()> closed;

  private:
    Link& link;
    const Look& look;
    QDoubleSpinBox* radius;
    QSpinBox* budget;
    QComboBox *type, *star;
    QLabel *center, *hint;
    QPushButton *search, *next, *closeBar;
    QJsonObject page;
    QString pending, last;
    QString command() const;
    void submit(const QString& text);
    void updateControls();
    void hear(const QJsonObject& event);
};
