#include "rcd/codes/bs8666.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <stdexcept>

namespace rcd::bs8666 {

double minRadius(int dia) {
    // BS 8666 Table 2: r = 2d for d <= 16, 3.5d above (values rounded as tabulated).
    switch (dia) {
        case 6: return 12;
        case 8: return 16;
        case 10: return 20;
        case 12: return 24;
        case 16: return 32;
        case 20: return 70;
        case 25: return 87;
        case 32: return 112;
        case 40: return 140;
        case 50: return 175;
        default: return dia <= 16 ? 2.0 * dia : 3.5 * dia;
    }
}

bool standardSize(int dia) {
    // BS 8666 Table 2 (the sizes it tabulates radii for; BS 4449 preferred sizes).
    constexpr int sizes[] = {6, 8, 10, 12, 16, 20, 25, 32, 40, 50};
    return std::find(std::begin(sizes), std::end(sizes), dia) != std::end(sizes);
}

double minHookLength(int dia) { return std::max(10.0 * dia, 70.0); }

double totalLength(const BarShape& s, int dia) {
    const double r = minRadius(dia);
    const auto& d = s.dims;
    if (s.code == "00") return d[0];
    if (s.code == "11") return d[0] + d[1] - 0.5 * r - dia;
    if (s.code == "21") return d[0] + d[1] + d[2] - r - 2.0 * dia;
    if (s.code == "51") return 2.0 * (d[0] + d[1] + d[2]) - 2.5 * r - 5.0 * dia;
    if (s.code == "99") return d[0];
    // Shape 75 (circle with lap): L = pi (A - d) + B, A = outside diameter, B = lap.
    if (s.code == "75") return 3.14159265358979323846 * (d[0] - dia) + d[1];
    throw std::invalid_argument("Unsupported BS 8666 shape code: " + s.code);
}

double roundDim(double mm) { return std::round(mm / 5.0) * 5.0; }

double roundUp(double mm, double increment) {
    return std::ceil(mm / increment - 1e-9) * increment;
}

BarShape straight(double a) { return {"00", {roundDim(a), 0, 0, 0, 0}}; }

BarShape lBar(double a, double b) { return {"11", {roundDim(a), roundDim(b), 0, 0, 0}}; }

BarShape uBar(double a, double b, double c) { return {"21", {roundDim(a), roundDim(b), roundDim(c), 0, 0}}; }

BarShape closedLink(double a, double b, int dia) {
    return {"51", {roundDim(a), roundDim(b), roundDim(minHookLength(dia)), 0, 0}};
}

BarShape circularLink(double outsideDia, double lap) { return {"75", {roundDim(outsideDia), roundDim(lap), 0, 0, 0}}; }

BarShape otherShape(double developedLength) { return {"99", {roundDim(developedLength), 0, 0, 0, 0}}; }

BarShape crossTie(double straight, int dia) {
    const double arc = 0.75 * 3.14159265358979323846 * (minRadius(dia) + dia / 2.0);
    return otherShape(straight + 2.0 * (arc + minHookLength(dia)));
}

BarShape shapeFromPath(const std::vector<Vec3>& path, int dia) {
    std::vector<double> legs;
    for (size_t i = 0; i + 1 < path.size(); ++i) legs.push_back(length(path[i + 1] - path[i]));
    const double h = dia / 2.0;
    switch (legs.size()) {
        case 1: return straight(legs[0]);
        case 2: return lBar(legs[0] + h, legs[1] + h);
        case 3: return uBar(legs[0] + h, legs[1] + 2 * h, legs[2] + h);
        default: throw std::invalid_argument("shapeFromPath: unsupported bar path");
    }
}

}  // namespace rcd::bs8666
