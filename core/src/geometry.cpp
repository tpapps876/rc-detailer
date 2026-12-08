#include "rcd/geometry.hpp"

#include <algorithm>
#include <cmath>

namespace rcd {

double length(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

double polylineLength(const std::vector<Vec3>& path) {
    double sum = 0.0;
    for (size_t i = 1; i < path.size(); ++i) sum += length(path[i] - path[i - 1]);
    return sum;
}

std::pair<Vec3, Vec3> segmentClosestPoints(Vec3 p0, Vec3 p1, Vec3 q0, Vec3 q1) {
    // Closest points of two segments (Ericson, Real-Time Collision Detection, 5.1.9).
    const Vec3 d1 = p1 - p0, d2 = q1 - q0, r = p0 - q0;
    const double a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r);
    constexpr double kEps = 1e-12;
    double s = 0, t = 0;
    if (a <= kEps && e <= kEps) return {p0, q0};
    if (a <= kEps) {
        t = std::clamp(f / e, 0.0, 1.0);
    } else {
        const double c = dot(d1, r);
        if (e <= kEps) {
            s = std::clamp(-c / a, 0.0, 1.0);
        } else {
            const double b = dot(d1, d2), denom = a * e - b * b;
            s = denom > kEps ? std::clamp((b * f - c * e) / denom, 0.0, 1.0) : 0.0;
            t = (b * s + f) / e;
            if (t < 0) {
                t = 0;
                s = std::clamp(-c / a, 0.0, 1.0);
            } else if (t > 1) {
                t = 1;
                s = std::clamp((b - c) / a, 0.0, 1.0);
            }
        }
    }
    return {p0 + d1 * s, q0 + d2 * t};
}

double segmentDistance(Vec3 p0, Vec3 p1, Vec3 q0, Vec3 q1) {
    const auto [p, q] = segmentClosestPoints(p0, p1, q0, q1);
    return length(p - q);
}

std::size_t longestVerticalSegment(const std::vector<Vec3>& path) {
    std::size_t best = 0;
    double rise = -1;
    for (std::size_t i = 0; i + 1 < path.size(); ++i) {
        const double r = std::abs(path[i + 1].z - path[i].z);
        if (r > rise) {
            rise = r;
            best = i;
        }
    }
    return best;
}

bool Box3::containsPlanPoint(double x, double y) const {
    return x >= min.x && x <= max.x && y >= min.y && y <= max.y;
}

bool Box3::valid() const { return max.x > min.x && max.y > min.y && max.z > min.z; }

SpanSet unite(SpanSet spans) {
    std::sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) { return a.t0 < b.t0; });
    SpanSet out;
    for (const auto& s : spans) {
        if (s.t1 <= s.t0) continue;
        if (!out.empty() && s.t0 <= out.back().t1)
            out.back().t1 = std::max(out.back().t1, s.t1);
        else
            out.push_back(s);
    }
    return out;
}

SpanSet subtract(const SpanSet& a, const SpanSet& b) {
    SpanSet out;
    for (auto s : a) {
        for (const auto& c : b) {
            if (c.t1 <= s.t0 || c.t0 >= s.t1) continue;
            if (c.t0 > s.t0) out.push_back({s.t0, c.t0});
            s.t0 = std::max(s.t0, c.t1);
            if (s.t0 >= s.t1) break;
        }
        if (s.t1 > s.t0) out.push_back(s);
    }
    return out;
}

double measure(const SpanSet& s) {
    double m = 0;
    for (const auto& x : s) m += x.t1 - x.t0;
    return m;
}

std::optional<Span> clip(Vec3 a, Vec3 b, const Box3& box) {
    const Vec3 d = b - a;
    double t0 = 0.0, t1 = 1.0;
    const double p[6] = {-d.x, d.x, -d.y, d.y, -d.z, d.z};
    const double q[6] = {a.x - box.min.x, box.max.x - a.x, a.y - box.min.y,
                         box.max.y - a.y, a.z - box.min.z, box.max.z - a.z};
    for (int i = 0; i < 6; ++i) {
        if (std::abs(p[i]) < 1e-12) {
            if (q[i] < 0) return std::nullopt;  // parallel and outside
            continue;
        }
        const double t = q[i] / p[i];
        if (p[i] < 0) {
            if (t > t1) return std::nullopt;
            t0 = std::max(t0, t);
        } else {
            if (t < t0) return std::nullopt;
            t1 = std::min(t1, t);
        }
    }
    if (t1 <= t0) return std::nullopt;
    return Span{t0, t1};
}

void Solid::add(const Solid& other) {
    boxes_.insert(boxes_.end(), other.boxes_.begin(), other.boxes_.end());
}

SpanSet Solid::spans(Vec3 a, Vec3 b) const {
    SpanSet s;
    for (const auto& box : boxes_)
        if (auto sp = clip(a, b, box)) s.push_back(*sp);
    return unite(std::move(s));
}

bool Solid::containsPlanPoint(double x, double y) const {
    return std::any_of(boxes_.begin(), boxes_.end(),
                       [&](const Box3& b) { return b.containsPlanPoint(x, y); });
}

bool Solid::contains(Vec3 p) const {
    return std::any_of(boxes_.begin(), boxes_.end(), [&](const Box3& b) {
        return p.x >= b.min.x && p.x <= b.max.x && p.y >= b.min.y && p.y <= b.max.y && p.z >= b.min.z &&
               p.z <= b.max.z;
    });
}

std::optional<double> Solid::topAt(double x, double y) const {
    std::optional<double> z;
    for (const auto& b : boxes_)
        if (b.containsPlanPoint(x, y)) z = z ? std::max(*z, b.max.z) : b.max.z;
    return z;
}

std::optional<double> Solid::bottomAt(double x, double y) const {
    std::optional<double> z;
    for (const auto& b : boxes_)
        if (b.containsPlanPoint(x, y)) z = z ? std::min(*z, b.min.z) : b.min.z;
    return z;
}

Box3 Solid::bounds() const {
    if (boxes_.empty()) return {};
    Box3 r = boxes_.front();
    for (const auto& b : boxes_) {
        r.min = {std::min(r.min.x, b.min.x), std::min(r.min.y, b.min.y), std::min(r.min.z, b.min.z)};
        r.max = {std::max(r.max.x, b.max.x), std::max(r.max.y, b.max.y), std::max(r.max.z, b.max.z)};
    }
    return r;
}

std::pair<Solid, Solid> Solid::split(BreakPlane plane) const {
    auto coord = [&](Vec3& v) -> double& {
        return plane.axis == Axis::X ? v.x : plane.axis == Axis::Y ? v.y : v.z;
    };
    std::vector<Box3> lo, hi;
    for (auto box : boxes_) {
        const double bmin = coord(box.min), bmax = coord(box.max);
        if (bmax <= plane.value) {
            lo.push_back(box);
        } else if (bmin >= plane.value) {
            hi.push_back(box);
        } else {
            Box3 a = box, b = box;
            coord(a.max) = plane.value;
            coord(b.min) = plane.value;
            lo.push_back(a);
            hi.push_back(b);
        }
    }
    return {Solid(std::move(lo)), Solid(std::move(hi))};
}

double lengthInside(const std::vector<Vec3>& path, const Solid& solid,
                    const std::vector<const Solid*>& exclude) {
    double sum = 0.0;
    for (size_t i = 1; i < path.size(); ++i) {
        SpanSet in = solid.spans(path[i - 1], path[i]);
        for (const auto* ex : exclude) in = subtract(in, ex->spans(path[i - 1], path[i]));
        sum += measure(in) * length(path[i] - path[i - 1]);
    }
    return sum;
}

}  // namespace rcd
