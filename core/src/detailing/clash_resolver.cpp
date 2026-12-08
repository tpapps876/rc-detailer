#include "rcd/detailing/clash_resolver.hpp"

#include <cmath>
#include <optional>
#include <sstream>

#include "rcd/checks/clash.hpp"

namespace rcd::detailing {
namespace {

std::optional<Vec3> unit(Vec3 v) {
    const double l = length(v);
    if (l < 1e-9) return std::nullopt;
    return v * (1.0 / l);
}

// Normal of the plane a link lies in (the member axis): first non-parallel pair of legs.
std::optional<Vec3> linkNormal(const Bar& link) {
    for (size_t i = 0; i + 1 < link.path.size(); ++i)
        for (size_t j = i + 1; j + 1 < link.path.size(); ++j)
            if (auto n = unit(cross(link.path[i + 1] - link.path[i], link.path[j + 1] - link.path[j]))) return n;
    return std::nullopt;
}

// Direction to step `mover` clear of `other`: the common normal of their closest segments,
// signed away from `other`; for parallel segments, straight apart.
std::optional<Vec3> stepDirection(const Bar& mover, const Bar& other) {
    double best = 1e18;
    std::optional<Vec3> dir;
    for (size_t i = 0; i + 1 < mover.path.size(); ++i)
        for (size_t j = 0; j + 1 < other.path.size(); ++j) {
            const auto [p, q] =
                segmentClosestPoints(mover.path[i], mover.path[i + 1], other.path[j], other.path[j + 1]);
            const double d = length(p - q);
            if (d >= best) continue;
            best = d;
            auto n = unit(cross(mover.path[i + 1] - mover.path[i], other.path[j + 1] - other.path[j]));
            if (!n) n = unit(p - q);
            if (n && dot(*n, p - q) < 0) n = *n * -1.0;
            dir = n;
        }
    return dir;
}

void translate(Bar& bar, Vec3 by) {
    for (auto& p : bar.path) p = p + by;
}

bool coverOk(const Bar& bar, const checks::Concrete& concrete, const std::map<std::string, double>& nominal) {
    return checks::concreteCover({bar}, concrete, nominal).empty();
}

}  // namespace

std::map<std::string, int> memberPriority(const Model& model) {
    std::map<std::string, int> rank;
    for (const auto& s : model.slabs) rank[s.id] = 1;
    for (const auto& b : model.beams) rank[b.id] = 2;
    for (const auto& w : model.walls) rank[w.id] = 3;
    for (const auto& c : model.columns) rank[c.column.id] = 4;
    return rank;
}

std::vector<Issue> resolveClashes(std::vector<Bar>& bars, const checks::Concrete& concrete,
                                  const std::map<std::string, double>& nominalCover,
                                  const std::map<std::string, int>& priority, const ClashResolveOptions& opt) {
    auto rankOf = [&](const Bar& b) {
        const auto it = priority.find(b.memberId);
        return it == priority.end() ? 0 : it->second;
    };
    std::vector<Issue> notes;
    for (int pass = 0; pass < opt.maxPasses; ++pass) {
        bool moved = false;
        for (const auto& c : checks::findBarClashes(bars)) {
            // Earlier moves in this pass may have cleared it already.
            if (!checks::clashesWithAny(bars, c.a) || !checks::clashesWithAny(bars, c.b)) continue;
            const Bar& a = bars[c.a];
            const Bar& b = bars[c.b];
            const bool aLink = a.role == BarRole::Link, bLink = b.role == BarRole::Link;
            // Which bar moves: a link before a bar; else the lower-priority member's; else the later one.
            size_t mi = c.b;
            if (aLink != bLink) mi = aLink ? c.a : c.b;
            else if (rankOf(a) != rankOf(b)) mi = rankOf(a) < rankOf(b) ? c.a : c.b;
            const size_t oi = mi == c.a ? c.b : c.a;
            const bool nudgeLink = bars[mi].role == BarRole::Link;

            const auto dir = nudgeLink ? linkNormal(bars[mi]) : stepDirection(bars[mi], bars[oi]);
            if (!dir) continue;
            // Candidate moves, smallest first, both ways (links), or away first (steps).
            const double limit = nudgeLink ? opt.maxLinkShift : 2 * c.need + opt.step;
            const Bar original = bars[mi];
            std::optional<double> kept;
            for (double s = opt.step; s <= limit + 1e-9 && !kept; s += opt.step)
                for (double sign : {1.0, -1.0}) {
                    translate(bars[mi], *dir * (sign * s));
                    if (!checks::clashesWithAny(bars, mi) && coverOk(bars[mi], concrete, nominalCover)) {
                        kept = sign * s;
                        break;
                    }
                    bars[mi] = original;
                }
            if (!kept) continue;
            moved = true;
            std::ostringstream msg;
            msg << "Clash resolved: " << (nudgeLink ? "link " : "bar ") << original.id << " (" << original.mark
                << ") moved " << std::lround(std::abs(*kept)) << " mm " << (nudgeLink ? "along the member" : "over/under")
                << " clear of " << bars[oi].id;
            notes.push_back({Severity::Info, original.memberId, msg.str(), {original.id, bars[oi].id}, c.at});
        }
        if (!moved) break;
    }
    return notes;
}

}  // namespace rcd::detailing
