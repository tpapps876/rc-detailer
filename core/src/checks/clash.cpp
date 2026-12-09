#include "rcd/checks/clash.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <tuple>

namespace rcd::checks {

KeepOut keepOutOf(const CastInItem& item, double clearance) {
    return {"castin:" + item.id, std::string("cast-in ") + toString(item.type) + " " + item.id,
            Solid({item.envelope}), clearance, (item.envelope.min + item.envelope.max) * 0.5};
}

KeepOut keepOutOf(const Obstruction& o, double clearance) {
    const Box3 b = o.solid().bounds();
    return {"obstruction:" + o.id, std::string(toString(o.discipline)) + " obstruction " + o.id, o.solid(), clearance,
            (b.min + b.max) * 0.5};
}

std::vector<KeepOut> keepOuts(const std::vector<CastInItem>& castIns, const std::vector<Obstruction>& obstructions,
                              const ClashRules& rules) {
    std::vector<KeepOut> out;
    for (const auto& c : castIns) out.push_back(keepOutOf(c, rules.castInClearance));
    for (const auto& o : obstructions) out.push_back(keepOutOf(o, rules.obstructionClearance));
    return out;
}

bool barHits(const Bar& bar, const KeepOut& keepOut) {
    return lengthInside(bar.path, grown(keepOut.zone, bar.dia / 2.0 + keepOut.clearance)) > 0;
}

std::vector<Issue> keepOutClashes(const std::vector<Bar>& bars, const std::vector<KeepOut>& keepOuts) {
    std::vector<Issue> issues;
    for (const auto& k : keepOuts) {
        std::map<std::string, std::vector<const Bar*>> byMark;
        for (const auto& bar : bars)
            if (barHits(bar, k)) byMark[bar.mark].push_back(&bar);
        for (const auto& [mark, hit] : byMark) {
            std::vector<std::string> ids;
            for (const auto* b : hit) ids.push_back(b->id);
            issues.push_back({Severity::Warning, hit.front()->memberId,
                              std::to_string(hit.size()) + " bar(s) of mark " + mark + " clash with " + k.label +
                                  " (first " + hit.front()->id + ")",
                              ids, k.centre, k.key + "|" + mark});
        }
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
        issues.push_back({Severity::Warning, g.memberA, msg.str(), {g.barA, g.barB}, g.at,
                          "bar:" + marks.first + "|" + marks.second});
    }
    return issues;
}

void applyApprovals(std::vector<Issue>& issues, const std::vector<ApprovedClash>& approved) {
    std::vector<Issue> stale;
    for (const auto& a : approved) {
        bool used = false;
        for (auto& i : issues) {
            if (i.key.empty() || i.key != a.key || i.severity == Severity::Info) continue;
            i.severity = Severity::Info;
            i.message = "Approved: " + i.message + (a.note.empty() ? "" : " (" + a.note + ")");
            used = true;
        }
        if (!used) stale.push_back({Severity::Info, "", "Clash approval " + a.key + " matches no finding; remove it"});
    }
    issues.insert(issues.end(), stale.begin(), stale.end());
}

namespace {
bool isOpenFinding(const Issue& i) { return !i.key.empty() && i.severity != Severity::Info; }
}  // namespace

void trackFindings(std::vector<Issue>& issues, const std::vector<std::string>& previousKeys) {
    const std::set<std::string> previous(previousKeys.begin(), previousKeys.end());
    std::set<std::string> open;
    for (auto& i : issues)
        if (isOpenFinding(i)) {
            i.status = previous.count(i.key) ? FindingStatus::Active : FindingStatus::New;
            open.insert(i.key);
        }
    for (const auto& key : previous)
        if (!open.count(key)) {
            Issue r{Severity::Info, "", "Resolved since the last run: " + key};
            r.key = key;
            r.status = FindingStatus::Resolved;
            issues.push_back(std::move(r));
        }
}

std::vector<std::string> openFindingKeys(const std::vector<Issue>& issues) {
    std::set<std::string> keys;
    for (const auto& i : issues)
        if (isOpenFinding(i)) keys.insert(i.key);
    return {keys.begin(), keys.end()};
}

}  // namespace rcd::checks
