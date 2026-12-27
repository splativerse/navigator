#pragma once
#include "card.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <algorithm>
#include <cmath>

// Reference widths for browsing. An object belongs to a scope through graph
// relationships, never merely because it fits a particular width.
namespace scope {
constexpr double parsec = 3.085677581491367e16, lightYear = 9460730472580800.;
constexpr int first = -3, local = 12, region = 18, reality = 27;
struct Stop { int power; const char* name; };
constexpr Stop levels[] = {{-3, "mm"}, {0, "1 m"}, {1, "Room"}, {3, "Town"}, {5, "Region"}, {7, "Planet"}, {9, "Star"},
                           {local, "System"}, {region, "Nearby stars"}, {21, "Galaxy"}, {22, "Galaxy group"},
                           {23, "Cluster"}, {24, "Supercluster"}, {reality, "Reality"}};
inline int level(double width) {
    if (width < 1e16) return local;
    if (width < 1e20) return region;
    const int n = int(std::round(std::log10(width)));
    return n < 22 ? 21 : n < 24 ? n : n < 26 ? 24 : reality;
}
inline QString distance(double m) {
    const auto unit = [m](double by, const char *suffix) {
        const double n = m / by;
        const int decimals = std::clamp(3 - int(std::floor(std::log10(n))), 0, 5);
        QString number = QLocale(QLocale::English).toString(n, 'f', decimals);
        if (decimals) {
            while (number.endsWith('0'))
                number.chop(1);
            if (number.endsWith('.')) number.chop(1);
        }
        return number + " " + suffix;
    };
    if (m >= 1e25) return unit(1e9 * lightYear, "Gly");
    if (m >= 1e22) return unit(1e6 * lightYear, "Mly");
    if (m >= 1e19) return unit(1e3 * lightYear, "kly");
    if (m >= 1e16) return unit(lightYear, "ly");
    if (m >= 1e11) return unit(card::kilometers * 1000, "au");
    if (m >= 1e9) return unit(1e9, "million km");
    if (m >= 1e3) return unit(1e3, "km");
    if (m >= 1) return unit(1, "m");
    return m >= .01 ? unit(.01, "cm") : unit(.001, "mm");
}

} // namespace scope
