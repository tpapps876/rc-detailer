#include "rcd/checks/clash.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <sstream>
#include <tuple>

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
                                      toString(item.type) + " " + item.id,
                                  {bar.id}, (item.envelope.min + item.envelope.max) * 0.5});
        }
    return issues;
}

namespace {

Box3 grownBounds(const Bar& b) {
    Box3 box{b.path.front(), b.path.front()};
    for (const auto& p : b.path) {
        box.min = {std::min(box.min.x, p.x), std::min(box.min.y, p.y), std::min(box.min.z, p.z)};
        box.max = {std::max(box.max.x, p.x), std::max(box.max.y, p.y), std::max(box.max.z, p.z)};
    }
    const double r = b.dia / 2.0;
    return {box.min - Vec3{r, r, r}, box.max + Vec3{r, r, r}};
}

bool overlaps(const Box3& a, const Box3& b) {
    return a.min.x <= b.max.x && b.min.x <= a.max.x && a.min.y <= b.max.y && b.min.y <= a.max.y &&
           a.min.z <= b.max.z && b.min.z <= a.max.z;
}

// Coaxial: parallel and on the same line (the prototype's representation of a lap).
bool coaxial(Vec3 p0, Vec3 p1, Vec3 q0, Vec3 q1) {
    const Vec3 d1 = p1 - p0, d2 = q1 - q0;
    const double l1 = length(d1), l2 = length(d2);
    if (l1 < 1e-9 || l2 < 1e-9) return false;
    const bool parallel = length(cross(d1, d2)) < 1e-6 * l1 * l2;
    return parallel && length(cross(d1, q0 - p0)) < 1e-3 * l1;
}

struct Closest {
    double distance = 1e18;
    Vec3 at;  // midway between the closest points
};

// Smallest centreline distance between two bars, ignoring same-member coaxial laps.
Closest barDistance(const Bar& a, const Bar& b) {
    Closest best;
    const bool sameMember = a.memberId == b.memberId;
    for (size_t i = 0; i + 1 < a.path.size(); ++i)
        for (size_t j = 0; j + 1 < b.path.size(); ++j) {
            if (sameMember && coaxial(a.path[i], a.path[i + 1], b.path[j], b.path[j + 1])) continue;
            const auto [p, q] = segmentClosestPoints(a.path[i], a.path[i + 1], b.path[j], b.path[j + 1]);
            if (const double d = length(p - q); d < best.distance) best = {d, (p + q) * 0.5};
        }
    return best;
}

}  // namespace

namespace {

std::optional<BarClash> pairClash(const Bar& a, const Bar& b, const Box3& boundsA, const Box3& boundsB,
                                  double tolerance) {
    if (a.path.size() < 2 || b.path.size() < 2 || !overlaps(boundsA, boundsB)) return std::nullopt;
    const double need = (a.dia + b.dia) / 2.0;
    const auto closest = barDistance(a, b);
    if (closest.distance >= need - tolerance) return std::nullopt;
    return BarClash{0, 0, closest.distance, need, closest.at};
}

}  // namespace

std::vector<BarClash> findBarClashes(const std::vector<Bar>& bars, double tolerance) {
    std::vector<Box3> bounds;
    bounds.reserve(bars.size());
    for (const auto& b : bars) bounds.push_back(grownBounds(b));
    std::vector<BarClash> out;
    for (size_t i = 0; i < bars.size(); ++i)
        for (size_t j = i + 1; j < bars.size(); ++j)
            if (auto c = pairClash(bars[i], bars[j], bounds[i], bounds[j], tolerance)) {
                c->a = i;
                c->b = j;
                out.push_back(*c);
            }
    return out;
}

bool clashesWithAny(const std::vector<Bar>& bars, std::size_t index, double tolerance) {
    const Box3 mine = grownBounds(bars[index]);
    for (size_t j = 0; j < bars.size(); ++j)
        if (j != index && pairClash(bars[index], bars[j], mine, grownBounds(bars[j]), tolerance)) return true;
    return false;
}

std::vector<Issue> barClashes(const std::vector<Bar>& bars, double tolerance) {
    struct Group {
        int pairs = 0;
        double worstGap = 0, need = 0;  // centre distance of the worst pair, and what it needs
        std::string memberA;
        std::string barA, barB;  // the worst pair
        Vec3 at;
    };
    std::map<std::pair<std::string, std::string>, Group> groups;  // by (mark a, mark b)
    for (const auto& c : findBarClashes(bars, tolerance)) {
        const Bar* a = &bars[c.a];
        const Bar* b = &bars[c.b];
        if (std::tie(b->mark, b->id) < std::tie(a->mark, a->id)) std::swap(a, b);
        auto& g = groups[{a->mark, b->mark}];
        if (g.pairs == 0 || c.need - c.distance > g.need - g.worstGap) {
            g.worstGap = c.distance;
            g.need = c.need;
            g.barA = a->id;
            g.barB = b->id;
            g.at = c.at;
        }
        g.memberA = a->memberId;
        ++g.pairs;
    }

    std::vector<Issue> issues;
    for (const auto& [marks, g] : groups) {
        std::ostringstream msg;
        msg << "Bar clash: " << marks.first << " with " << marks.second << " (" << g.pairs << " bar pair"
            << (g.pairs == 1 ? "" : "s") << "; worst " << std::lround(g.worstGap) << " mm c/c, needs "
            << std::lround(g.need) << ")";
        issues.push_back({Severity::Warning, g.memberA, msg.str(), {g.barA, g.barB}, g.at});
    }
    return issues;
}

}  // namespace rcd::checks
