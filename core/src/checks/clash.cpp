#include "rcd/checks/clash.hpp"

namespace rcd::checks {

std::vector<Issue> castInClashes(const std::vector<Bar>& bars, const std::vector<CastInItem>& items,
                                 double clearance) {
    std::vector<Issue> issues;
    for (const auto& item : items)
        for (const auto& bar : bars) {
            const double g = bar.dia / 2.0 + clearance;
            const Solid zone({{item.envelope.min - Vec3{g, g, g}, item.envelope.max + Vec3{g, g, g}}});
            if (lengthInside(bar.path, zone) > 0)
                issues.push_back({Severity::Warning, bar.memberId,
                                  "Bar " + bar.id + " (" + bar.mark + ") clashes with cast-in " +
                                      toString(item.type) + " " + item.id});
        }
    return issues;
}

}  // namespace rcd::checks
