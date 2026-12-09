#include "rcd/detailing/vertical_runs.hpp"

#include <algorithm>
#include <cmath>

namespace rcd::detailing {
namespace {
constexpr double kEps = 1.0;  // mm
}

bool isSupportPour(const Pour& p) { return p.kind != PourKind::Vertical; }

const Pour* supportPourBelow(double x, double y, double zBase, const std::vector<Pour>& pours) {
    for (const auto& p : pours)
        if (isSupportPour(p))
            if (auto top = p.solid.topAt(x, y); top && std::abs(*top - zBase) < kEps) return &p;
    return nullptr;
}

std::vector<double> spliceLevelsAt(double x, double y, double zBase, double zTop, const std::vector<Pour>& pours) {
    std::vector<double> levels{zBase};
    for (const auto& p : pours) {
        if (!isSupportPour(p)) continue;
        const auto top = p.solid.topAt(x, y);
        if (!top || *top <= zBase + kEps || *top >= zTop - kEps) continue;
        const Vec3 justBelow{x, y, *top - 2 * kEps};
        const bool ownedEarlier = std::any_of(pours.begin(), pours.end(), [&](const Pour& q) {
            return q.sequence < p.sequence && q.solid.contains(justBelow);
        });
        if (!ownedEarlier) levels.push_back(*top);
    }
    std::sort(levels.begin(), levels.end());
    levels.erase(std::unique(levels.begin(), levels.end(), [](double a, double b) { return std::abs(a - b) < kEps; }),
                 levels.end());
    return levels;
}

}  // namespace rcd::detailing
