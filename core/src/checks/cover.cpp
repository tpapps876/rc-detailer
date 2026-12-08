#include "rcd/checks/cover.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

#include "rcd/codes/ec2.hpp"

namespace rcd::checks {
namespace {

constexpr double kEps = 1e-6;

double get(Vec3 p, int axis) { return axis == 0 ? p.x : axis == 1 ? p.y : p.z; }

bool inside(const Box3& b, Vec3 p, double tol) {
    for (int a = 0; a < 3; ++a)
        if (get(p, a) < get(b.min, a) - tol || get(p, a) > get(b.max, a) + tol) return false;
    return true;
}

bool strictlyInside(const Box3& b, Vec3 p) { return inside(b, p, -kEps); }

Vec3 along(Vec3 p, int axis, double sign, double t) {
    Vec3 q = p;
    (axis == 0 ? q.x : axis == 1 ? q.y : q.z) += sign * t;
    return q;
}

// Distance along the ray at which it first enters a void box (infinity if never).
double voidEntry(const std::vector<Box3>& voids, Vec3 p, int axis, double sign) {
    double best = std::numeric_limits<double>::infinity();
    for (const auto& v : voids) {
        // The ray must lie within the void's extent on the two other axes.
        bool inPlane = true;
        for (int a = 0; a < 3; ++a)
            if (a != axis && (get(p, a) <= get(v.min, a) + kEps || get(p, a) >= get(v.max, a) - kEps)) inPlane = false;
        if (!inPlane) continue;
        const double face = sign > 0 ? get(v.min, axis) : get(v.max, axis);
        const double t = sign * (face - get(p, axis));
        if (t >= -kEps) best = std::min(best, std::max(t, 0.0));
    }
    return best;
}

// Distance along the unit direction d until the ray leaves the union of pieces.
double solidExit(const std::vector<Piece>& solid, Vec3 p, Vec3 d) {
    constexpr double kFar = 1e7;  // mm: longer than any member
    double t = 0;
    for (bool advanced = true; advanced;) {
        advanced = false;
        const Vec3 q = p + d * t;
        for (const auto& piece : solid) {
            if (!piece.contains(q, kEps)) continue;
            const auto s = piece.clip(q, q + d * kFar);
            if (!s) continue;
            const double exit = t + s->t1 * kFar;
            if (exit > t + kEps) {
                t = exit;
                advanced = true;
            }
        }
    }
    return t;
}

std::string fmt(double v) {
    std::ostringstream os;
    os << std::lround(v);
    return os.str();
}

// How far a point outside the concrete is from it: to the nearest solid box, or, inside a
// void, to the void's nearest face.
double distanceOutside(const Concrete& c, Vec3 p) {
    double d = std::numeric_limits<double>::infinity();
    bool inSolid = false;
    for (const auto& piece : c.solid) {
        const Box3& b = piece.bounds();
        double sq = 0;
        for (int a = 0; a < 3; ++a) {
            const double out = std::max({get(b.min, a) - get(p, a), 0.0, get(p, a) - get(b.max, a)});
            sq += out * out;
        }
        // Outside a sloped face: at least the distance to its plane (exact off a face).
        double dist = std::sqrt(sq);
        for (const auto& cut : piece.cuts()) dist = std::max(dist, cut.side(p));
        d = std::min(d, dist);
        inSolid = inSolid || dist <= 0;
    }
    if (!inSolid) return d;
    d = 0;
    for (const auto& v : c.voids) {
        if (!strictlyInside(v, p)) continue;
        double toFace = std::numeric_limits<double>::infinity();
        for (int a = 0; a < 3; ++a)
            toFace = std::min({toFace, get(p, a) - get(v.min, a), get(v.max, a) - get(p, a)});
        d = std::max(d, toFace);
    }
    return d;
}

struct Worst {
    int bars = 0;
    double value = 0;  // worst cover, or worst distance outside
    std::string barId;
    Vec3 at;
};

}  // namespace

bool Concrete::contains(Vec3 p) const {
    const bool inSolid = std::any_of(solid.begin(), solid.end(), [&](const Piece& b) { return b.contains(p, kEps); });
    return inSolid && std::none_of(voids.begin(), voids.end(), [&](const Box3& v) { return strictlyInside(v, p); });
}

double Concrete::depth(Vec3 p) const {
    if (!contains(p)) return 0;
    double best = std::numeric_limits<double>::infinity();
    for (int axis = 0; axis < 3; ++axis)
        for (double sign : {-1.0, 1.0})
            best = std::min({best, solidExit(solid, p, along({}, axis, sign, 1)), voidEntry(voids, p, axis, sign)});
    for (const auto& piece : solid)
        if (piece.contains(p, kEps))
            for (const auto& cut : piece.cuts()) best = std::min(best, solidExit(solid, p, cut.normal));
    return best;
}

std::vector<Issue> concreteCover(const std::vector<Bar>& bars, const Concrete& concrete,
                                 const std::map<std::string, double>& nominalCover, double step) {
    // Keyed by (member, mark) so a schedule line gets one message.
    std::map<std::pair<std::string, std::string>, Worst> outside, shortCover;
    std::map<std::pair<std::string, std::string>, double> required;
    for (const auto& bar : bars) {
        const auto nominal = nominalCover.find(bar.memberId);
        const double need = nominal == nominalCover.end() ? 0 : ec2::minPlacedCover(nominal->second, bar.dia);
        double worstOut = 0, worstCover = std::numeric_limits<double>::infinity();
        Vec3 outAt, coverAt;
        auto check = [&](Vec3 p) {
            if (!concrete.contains(p)) {
                if (const double d = std::max(distanceOutside(concrete, p), kCoverTolerance); d > worstOut) {
                    worstOut = d;
                    outAt = p;
                }
                return;
            }
            if (const double c = concrete.depth(p) - bar.dia / 2.0; c < worstCover) {
                worstCover = c;
                coverAt = p;
            }
        };
        for (size_t i = 0; i + 1 < bar.path.size(); ++i) {
            const Vec3 a = bar.path[i], b = bar.path[i + 1];
            const double len = length(b - a);
            const int n = std::max(1, static_cast<int>(std::ceil(len / step)));
            for (int k = 0; k < n; ++k) check(a + (b - a) * (static_cast<double>(k) / n));
        }
        if (!bar.path.empty()) check(bar.path.back());

        const std::pair key{bar.memberId, bar.mark};
        if (worstOut > 0) {
            auto& w = outside[key];
            if (++w.bars == 1 || worstOut > w.value) {
                w.value = worstOut;
                w.barId = bar.id;
                w.at = outAt;
            }
        } else if (need > 0 && worstCover < need - kCoverTolerance) {
            auto& w = shortCover[key];
            if (++w.bars == 1 || worstCover < w.value) {
                w.value = worstCover;
                w.barId = bar.id;
                w.at = coverAt;
            }
            required[key] = std::max(required[key], need);
        }
    }

    std::vector<Issue> issues;
    for (const auto& [key, w] : outside)
        issues.push_back({Severity::Error, key.first,
                          std::to_string(w.bars) + " bar(s) of mark " + key.second +
                              " leave the concrete (worst " + w.barId + ", up to " + fmt(w.value) + " mm outside)",
                          {w.barId}, w.at, "outside:" + key.second});
    for (const auto& [key, w] : shortCover)
        issues.push_back({Severity::Warning, key.first,
                          std::to_string(w.bars) + " bar(s) of mark " + key.second + " have " + fmt(w.value) +
                              " mm cover, below the " + fmt(required.at(key)) + " mm allowed (worst " + w.barId +
                              "; EC2 4.4.1: c_nom - 10 mm, not below the bar diameter)",
                          {w.barId}, w.at, "cover:" + key.second});
    return issues;
}

}  // namespace rcd::checks
