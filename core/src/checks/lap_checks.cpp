#include "rcd/checks/lap_checks.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <sstream>
#include <string>
#include <tuple>

namespace rcd::checks {
namespace {

constexpr double kTol = 1.0;  // mm: bars meeting end to end at a joint do not overlap

// A straight piece of a bar on its line: [t0, t1] along the line's direction.
struct Piece1D {
    const Bar* bar;
    double t0, t1;
    Vec3 dir;
};

// Lines by member: unit direction (sign fixed) and the line's foot from the origin, to 1 mm.
using LineKey = std::tuple<std::string, long, long, long, long, long, long>;

LineKey lineKey(const std::string& member, Vec3 dir, Vec3 p) {
    const Vec3 foot = p - dir * dot(p, dir);
    auto r = [](double v, double unit) { return std::lround(v / unit); };
    return {member, r(dir.x, 1e-4), r(dir.y, 1e-4), r(dir.z, 1e-4), r(foot.x, kTol), r(foot.y, kTol), r(foot.z, kTol)};
}

Vec3 canonical(Vec3 d) {
    const double l = length(d);
    d = d * (1.0 / l);
    const bool flip = d.x < -1e-9 || (std::abs(d.x) <= 1e-9 && (d.y < -1e-9 || (std::abs(d.y) <= 1e-9 && d.z < 0)));
    return flip ? d * -1.0 : d;
}

struct Group {
    int places = 0;
    double stretch = 1e18, lap = 0;
    std::vector<std::string> bars;
    Vec3 at;
};

std::string mm(double v) { return std::to_string(std::lround(v)); }

void note(Group& g, double stretch, double lap, const std::vector<const Bar*>& bars, Vec3 at) {
    ++g.places;
    for (const auto* b : bars)
        if (std::find(g.bars.begin(), g.bars.end(), b->id) == g.bars.end()) g.bars.push_back(b->id);
    if (stretch < g.stretch) {
        g.stretch = stretch;
        g.lap = lap;
        g.at = at;
    }
}

}  // namespace

std::vector<Issue> lapFit(const std::vector<Bar>& bars) {
    std::map<LineKey, std::vector<Piece1D>> lines;
    for (const auto& bar : bars) {
        if (bar.role == BarRole::Link) continue;
        for (std::size_t i = 0; i + 1 < bar.path.size(); ++i) {
            const Vec3 a = bar.path[i], b = bar.path[i + 1];
            if (length(b - a) < 4.0 * bar.dia) continue;  // bobs and feet are not lapped
            const Vec3 dir = canonical(b - a);
            const double ta = dot(a, dir), tb = dot(b, dir);
            lines[lineKey(bar.memberId, dir, a)].push_back({&bar, std::min(ta, tb), std::max(ta, tb), dir});
        }
    }

    std::map<std::string, Group> overlapping, inside;  // by key
    std::map<std::string, std::string> memberOf;
    for (auto& [key, pieces] : lines) {
        if (pieces.size() < 2) continue;
        std::sort(pieces.begin(), pieces.end(), [](const Piece1D& p, const Piece1D& q) {
            return std::tie(p.t0, p.t1, p.bar->id) < std::tie(q.t0, q.t1, q.bar->id);
        });
        const Vec3 dir = pieces.front().dir;
        const Vec3 foot = pieces.front().bar->path.front() - dir * dot(pieces.front().bar->path.front(), dir);
        auto pointAt = [&](double t) {
            // The point on the line at t (the pieces share the line; any bar point gives its foot).
            const auto& b = *pieces.front().bar;
            for (std::size_t i = 0; i + 1 < b.path.size(); ++i) {
                const Vec3 d = b.path[i + 1] - b.path[i];
                if (length(cross(canonical(d), dir)) < 1e-6) {
                    const Vec3 f = b.path[i] - dir * dot(b.path[i], dir);
                    return f + dir * t;
                }
            }
            return foot + dir * t;
        };
        const std::size_t n = pieces.size();
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = i + 1; j < n; ++j) {
                const auto& a = pieces[i];
                const auto& b = pieces[j];
                if (a.bar == b.bar || b.t0 > a.t1 - kTol) continue;  // no overlap
                // b wholly inside a (or a inside b when they start together).
                const Piece1D* outer = &a;
                const Piece1D* inner = &b;
                if (std::abs(a.t0 - b.t0) <= kTol && a.t1 < b.t1) std::swap(outer, inner);
                if (inner->t0 >= outer->t0 - kTol && inner->t1 <= outer->t1 + kTol) {
                    const std::string k = "lapinside:" + inner->bar->mark + "|" + outer->bar->mark;
                    memberOf[k] = a.bar->memberId;
                    note(inside[k], inner->t1 - inner->t0, inner->t1 - inner->t0, {inner->bar, outer->bar},
                         pointAt((inner->t0 + inner->t1) / 2));
                    continue;
                }
                // A third bar starting inside both: three bars at one section.
                for (std::size_t l = j + 1; l < n; ++l) {
                    const auto& c = pieces[l];
                    if (c.bar == a.bar || c.bar == b.bar) continue;
                    if (c.t0 > a.t1 - kTol || c.t0 > b.t1 - kTol) continue;
                    if (c.t0 < b.t0 + kTol) continue;  // starts with b: inside check covers it
                    const std::string k = "lapfit:" + a.bar->mark + "|" + b.bar->mark + "|" + c.bar->mark;
                    memberOf[k] = a.bar->memberId;
                    note(overlapping[k], c.t0 - b.t0, a.t1 - b.t0, {a.bar, b.bar, c.bar},
                         pointAt((c.t0 + std::min(a.t1, b.t1)) / 2));
                }
            }
    }

    std::vector<Issue> issues;
    auto marksOf = [](const std::string& key) { return key.substr(key.find(':') + 1); };
    for (const auto& [key, g] : overlapping) {
        std::ostringstream msg;
        std::string marks = marksOf(key);
        std::replace(marks.begin(), marks.end(), '|', ',');
        msg << "Lap does not fit between joints: " << marks << " overlap three deep (" << g.places << " place"
            << (g.places == 1 ? "" : "s") << "); the stretch between joints is " << mm(g.stretch)
            << " mm, shorter than the " << mm(g.lap) << " mm lap. Move the joint or use couplers";
        issues.push_back({Severity::Warning, memberOf[key], msg.str(), g.bars, g.at, key});
    }
    for (const auto& [key, g] : inside) {
        const std::string marks = marksOf(key);
        const auto bar = marks.find('|');
        std::ostringstream msg;
        msg << "Lap does not fit between joints: " << marks.substr(0, bar) << " (" << mm(g.stretch)
            << " mm) lies wholly inside the bars it laps with, " << marks.substr(bar + 1) << " (" << g.places
            << " place" << (g.places == 1 ? "" : "s") << "): the stretch after the joint is shorter than the lap."
            << " Move the joint or use couplers";
        issues.push_back({Severity::Warning, memberOf[key], msg.str(), g.bars, g.at, key});
    }
    return issues;
}

}  // namespace rcd::checks
