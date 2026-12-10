#include "rcd/detailing/clash_resolver.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <sstream>

#include "rcd/checks/clash.hpp"
#include "rcd/codes/bs8666.hpp"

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

// A straight bar cranked by `by` round the point nearest `at`: up at 1 in `slope`, flat for
// `flat`, back down. nullopt if the crank does not fit inside the bar (2 dia from each end).
std::optional<Bar> cranked(const Bar& bar, Vec3 at, Vec3 by, double flat, double slope) {
    if (bar.path.size() != 2) return std::nullopt;
    const Vec3 p0 = bar.path[0], p1 = bar.path[1];
    const double len = length(p1 - p0);
    const auto u = unit(p1 - p0);
    if (!u) return std::nullopt;
    const double t = dot(at - p0, *u);  // the crossing, along the bar
    const double half = flat / 2 + slope * length(by);
    if (t - half < 2.0 * bar.dia || t + half > len - 2.0 * bar.dia) return std::nullopt;
    Bar out = bar;
    out.path = {p0, p0 + *u * (t - half), p0 + *u * (t - flat / 2) + by, p0 + *u * (t + flat / 2) + by,
                p0 + *u * (t + half), p1};
    double developed = 0;
    for (size_t i = 0; i + 1 < out.path.size(); ++i) developed += length(out.path[i + 1] - out.path[i]);
    out.shape = bs8666::otherShape(developed);
    return out;
}

bool coverOk(const Bar& bar, const checks::Concrete& concrete, const std::map<std::string, double>& nominal) {
    return checks::concreteCover({bar}, concrete, nominal).empty();
}

// Directions a bar may move clear of a cast-in: a link along its member; otherwise the axes
// normal to its longest leg, horizontal first (stays in its mat / layer).
std::vector<Vec3> sideways(const Bar& bar) {
    if (bar.role == BarRole::Link) {
        if (auto n = linkNormal(bar)) return {*n};
        return {};
    }
    size_t longest = 0;
    double best = -1;
    for (size_t i = 0; i + 1 < bar.path.size(); ++i)
        if (const double l = length(bar.path[i + 1] - bar.path[i]); l > best) {
            best = l;
            longest = i;
        }
    const auto u = unit(bar.path[longest + 1] - bar.path[longest]);
    if (!u) return {};
    std::vector<Vec3> horizontal, vertical;
    for (const Vec3 axis : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}})
        if (std::abs(dot(axis, *u)) < 1e-6) (axis.z != 0 ? vertical : horizontal).push_back(axis);
    horizontal.insert(horizontal.end(), vertical.begin(), vertical.end());
    return horizontal;
}

bool hitsAnyKeepOut(const Bar& bar, const std::vector<checks::KeepOut>& keepOuts) {
    return std::any_of(keepOuts.begin(), keepOuts.end(), [&](const checks::KeepOut& k) { return checks::barHits(bar, k); });
}

}  // namespace

std::map<std::string, int> memberPriority(const Model& model) {
    std::map<std::string, int> rank;
    for (const auto& s : model.slabs) rank[s.id] = 1;
    for (const auto& b : model.beams) rank[b.id] = 2;
    for (const auto& w : model.walls) rank[w.id] = 3;
    for (const auto& c : model.columns) rank[c.column.id] = 4;
    // Piled foundations: cap mats give way to everything framing in; pile bars never move.
    for (const auto& c : model.pileCaps) rank[c.id] = 0;
    for (const auto& p : model.piles) rank[p.id] = 5;
    return rank;
}

std::vector<Issue> resolveClashes(std::vector<Bar>& bars, const std::vector<checks::KeepOut>& keepOuts,
                                  const checks::Concrete& concrete,
                                  const std::map<std::string, double>& nominalCover,
                                  const std::map<std::string, int>& priority, const ClashResolveOptions& opt) {
    // A moved bar must be clear of every bar and keep-out and keep its cover.
    auto clear = [&](size_t i) {
        return !checks::clashesWithAny(bars, i, opt.barTolerance) && !hitsAnyKeepOut(bars[i], keepOuts) &&
               coverOk(bars[i], concrete, nominalCover);
    };
    // Tries the moves in order (smallest first, both ways); keeps the first that is clear.
    auto tryMoves = [&](size_t i, const std::vector<Vec3>& dirs, double limit) -> std::optional<Vec3> {
        const Bar original = bars[i];
        for (double s = opt.step; s <= limit + 1e-9; s += opt.step)
            for (const Vec3 d : dirs)
                for (double sign : {1.0, -1.0}) {
                    const Vec3 by = d * (sign * s);
                    translate(bars[i], by);
                    if (clear(i)) return by;
                    bars[i] = original;
                }
        return std::nullopt;
    };
    std::vector<Issue> notes;

    // Keep-outs first: they cannot move, and bars moved clear of them then take part in the bar checks.
    for (const auto& k : keepOuts)
        for (size_t i = 0; i < bars.size(); ++i) {
            if (bars[i].userEdited || !checks::barHits(bars[i], k)) continue;
            const auto by = tryMoves(i, sideways(bars[i]), opt.maxCastInShift);
            if (!by) continue;
            std::ostringstream msg;
            msg << "Clash resolved: " << (bars[i].role == BarRole::Link ? "link " : "bar ") << bars[i].id << " ("
                << bars[i].mark << ") moved " << std::lround(length(*by)) << " mm clear of " << k.label;
            notes.push_back({Severity::Info, bars[i].memberId, msg.str(), {bars[i].id}, k.centre});
        }

    auto rankOf = [&](const Bar& b) {
        const auto it = priority.find(b.memberId);
        return it == priority.end() ? 0 : it->second;
    };
    for (int pass = 0; pass < opt.maxPasses; ++pass) {
        bool moved = false;
        for (const auto& c : checks::findBarClashes(bars, opt.barTolerance)) {
            // Earlier moves in this pass may have cleared it already.
            if (!checks::clashesWithAny(bars, c.a, opt.barTolerance) || !checks::clashesWithAny(bars, c.b, opt.barTolerance))
                continue;
            const Bar& a = bars[c.a];
            const Bar& b = bars[c.b];
            const bool aLink = a.role == BarRole::Link, bLink = b.role == BarRole::Link;
            // Which bar moves: a link before a bar; else the lower-priority member's; else the later one.
            if (a.userEdited && b.userEdited) continue;  // both placed by the engineer: report only
            size_t mi = c.b;
            if (a.userEdited != b.userEdited) mi = a.userEdited ? c.b : c.a;
            else if (aLink != bLink) mi = aLink ? c.a : c.b;
            else if (rankOf(a) != rankOf(b)) mi = rankOf(a) < rankOf(b) ? c.a : c.b;
            const size_t oi = mi == c.a ? c.b : c.a;
            const bool nudgeLink = bars[mi].role == BarRole::Link;

            const auto dir = nudgeLink ? linkNormal(bars[mi]) : stepDirection(bars[mi], bars[oi]);
            if (!dir) continue;
            const Bar original = bars[mi];
            const double limit = nudgeLink ? opt.maxLinkShift : 2 * c.need + opt.step;
            // Straight bars: a local crank over/under the other bar, smallest first.
            std::optional<double> crank;
            if (opt.crank && !nudgeLink)
                for (double s = opt.step; s <= limit + 1e-9 && !crank; s += opt.step)
                    for (double sign : {1.0, -1.0}) {
                        const double flat = 2.0 * (bars[mi].dia + bars[oi].dia);
                        auto k = cranked(original, c.at, *dir * (sign * s), flat, opt.crankSlope);
                        if (!k) break;  // does not fit: no crank of this size or larger
                        bars[mi] = *k;
                        if (clear(mi)) {
                            crank = s;
                            break;
                        }
                        bars[mi] = original;
                    }
            const auto by = crank ? std::optional<Vec3>{} : tryMoves(mi, {*dir}, limit);
            if (!crank && !by) continue;
            moved = true;
            std::ostringstream msg;
            msg << "Clash resolved: " << (nudgeLink ? "link " : "bar ") << original.id << " (" << original.mark << ") "
                << (crank ? "cranked " : "moved ") << std::lround(crank ? *crank : length(*by)) << " mm "
                << (nudgeLink ? "along the member" : "over/under") << " clear of " << bars[oi].id;
            notes.push_back({Severity::Info, original.memberId, msg.str(), {original.id, bars[oi].id}, c.at});
        }
        if (!moved) break;
    }
    return notes;
}

}  // namespace rcd::detailing
