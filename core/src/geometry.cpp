#include "rcd/geometry.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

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

namespace {

constexpr double kGeomEps = 1e-9;

// The 6 faces of a box as planes (outward normals).
std::array<Plane, 6> boxPlanes(const Box3& b) {
    return {{{{-1, 0, 0}, -b.min.x}, {{1, 0, 0}, b.max.x}, {{0, -1, 0}, -b.min.y},
             {{0, 1, 0}, b.max.y}, {{0, 0, -1}, -b.min.z}, {{0, 0, 1}, b.max.z}}};
}

// Point where three planes meet, if they are independent (Cramer's rule).
std::optional<Vec3> meet(const Plane& a, const Plane& b, const Plane& c) {
    const Vec3 bc = cross(b.normal, c.normal);
    const double det = dot(a.normal, bc);
    if (std::abs(det) < 1e-12) return std::nullopt;
    const Vec3 p = (bc * a.offset + cross(c.normal, a.normal) * b.offset + cross(a.normal, b.normal) * c.offset) *
                   (1.0 / det);
    return Vec3{p.x + 0.0, p.y + 0.0, p.z + 0.0};  // no -0 in outputs
}

// Vertices of the convex region inside `box` and below every cut.
std::vector<Vec3> regionVertices(const Box3& box, const std::vector<Plane>& cuts) {
    std::vector<Plane> all(cuts.begin(), cuts.end());
    for (const auto& p : boxPlanes(box)) all.push_back(p);
    const double tol = 1e-7 * std::max(1.0, length(box.max - box.min));
    std::vector<Vec3> out;
    for (std::size_t i = 0; i < all.size(); ++i)
        for (std::size_t j = i + 1; j < all.size(); ++j)
            for (std::size_t k = j + 1; k < all.size(); ++k) {
                const auto p = meet(all[i], all[j], all[k]);
                if (!p) continue;
                if (std::all_of(all.begin(), all.end(), [&](const Plane& q) { return q.side(*p) <= tol; })) {
                    const bool dup = std::any_of(out.begin(), out.end(), [&](Vec3 v) { return length(v - *p) <= tol; });
                    if (!dup) out.push_back(*p);
                }
            }
    return out;
}

Box3 boundsOf(const std::vector<Vec3>& pts) {
    Box3 r{pts.front(), pts.front()};
    for (const auto& p : pts) {
        r.min = {std::min(r.min.x, p.x), std::min(r.min.y, p.y), std::min(r.min.z, p.z)};
        r.max = {std::max(r.max.x, p.x), std::max(r.max.y, p.y), std::max(r.max.z, p.z)};
    }
    return r;
}

// An axis-aligned plane as (axis, value), so box pieces stay boxes when split.
std::optional<std::pair<Axis, double>> axisOf(const Plane& p) {
    const Vec3 n = p.normal;
    if (std::abs(n.x) > 1 - 1e-12) return std::pair{Axis::X, p.offset / n.x};
    if (std::abs(n.y) > 1 - 1e-12) return std::pair{Axis::Y, p.offset / n.y};
    if (std::abs(n.z) > 1 - 1e-12) return std::pair{Axis::Z, p.offset / n.z};
    return std::nullopt;
}

}  // namespace

Plane Plane::through(Vec3 point, Vec3 normal) {
    const double len = length(normal);
    if (len < 1e-12) throw std::invalid_argument("Plane normal is zero");
    const Vec3 n = normal * (1.0 / len);
    return {n, dot(n, point)};
}

Plane BreakPlane::plane() const {
    if (tilted) return *tilted;
    switch (axis) {
        case Axis::X: return {{1, 0, 0}, value};
        case Axis::Y: return {{0, 1, 0}, value};
        case Axis::Z: break;
    }
    return {{0, 0, 1}, value};
}

BreakPlane BreakPlane::of(const Plane& p) {
    const Vec3 n = p.normal;
    if (std::abs(n.x) > 1 - 1e-12) return {Axis::X, p.offset / n.x};
    if (std::abs(n.y) > 1 - 1e-12) return {Axis::Y, p.offset / n.y};
    if (std::abs(n.z) > 1 - 1e-12) return {Axis::Z, p.offset / n.z};
    return {Axis::Z, 0, p};
}

std::vector<Plane> Piece::faces() const {
    const auto b = boxPlanes(box_);
    std::vector<Plane> out(b.begin(), b.end());
    out.insert(out.end(), cuts_.begin(), cuts_.end());
    return out;
}

std::optional<Piece> Piece::clipped(const Box3& box, std::vector<Plane> cuts) {
    if (!box.valid()) return std::nullopt;
    // Drop cuts that keep the whole box; tighten the box to what is left.
    const auto corners = regionVertices(box, {});
    const double tol = 1e-7 * std::max(1.0, length(box.max - box.min));
    std::erase_if(cuts, [&](const Plane& c) {
        return std::all_of(corners.begin(), corners.end(), [&](Vec3 v) { return c.side(v) <= tol; });
    });
    if (cuts.empty()) return Piece(box);
    const auto verts = regionVertices(box, cuts);
    if (verts.size() < 4) return std::nullopt;
    Piece p;
    p.box_ = boundsOf(verts);
    if (!p.box_.valid()) return std::nullopt;
    p.cuts_ = std::move(cuts);
    return p;
}

std::vector<Vec3> Piece::vertices() const { return regionVertices(box_, cuts_); }

std::vector<Vec3> Piece::section(const Plane& plane) const {
    auto c = cuts_;
    c.push_back(plane);
    c.push_back(plane.flipped());
    auto pts = regionVertices(box_, c);
    if (pts.size() < 3) return {};
    Vec3 mid{};
    for (const auto& p : pts) mid = mid + p;
    mid = mid * (1.0 / static_cast<double>(pts.size()));
    // In-plane axes: any vector not along the normal, made perpendicular.
    const Vec3 n = plane.normal;
    const Vec3 seed = std::abs(n.z) < 0.9 ? Vec3{0, 0, 1} : Vec3{1, 0, 0};
    const Vec3 e1 = cross(seed, n), e2 = cross(n, e1);
    std::sort(pts.begin(), pts.end(), [&](Vec3 a, Vec3 b) {
        return std::atan2(dot(a - mid, e2), dot(a - mid, e1)) < std::atan2(dot(b - mid, e2), dot(b - mid, e1));
    });
    return pts;
}

double Piece::volume() const {
    const Vec3 d = box_.max - box_.min;
    if (isBox()) return d.x * d.y * d.z;
    // Between consecutive vertex levels the cross-section area of a convex polyhedron is
    // quadratic in z, so Simpson's rule per band is exact.
    std::vector<double> levels;
    for (const auto& v : vertices()) levels.push_back(v.z);
    std::sort(levels.begin(), levels.end());
    auto area = [&](double z) {
        // Cross-section polygon: vertices of the piece cut by z = level, in plan.
        std::vector<Plane> c = cuts_;
        c.push_back({{0, 0, 1}, z});
        c.push_back({{0, 0, -1}, -z});
        auto pts = regionVertices(box_, c);
        if (pts.size() < 3) return 0.0;
        Vec3 mid{};
        for (const auto& p : pts) mid = mid + p;
        mid = mid * (1.0 / static_cast<double>(pts.size()));
        std::sort(pts.begin(), pts.end(), [&](Vec3 a, Vec3 b) {
            return std::atan2(a.y - mid.y, a.x - mid.x) < std::atan2(b.y - mid.y, b.x - mid.x);
        });
        double a2 = 0;
        for (std::size_t i = 0; i < pts.size(); ++i) {
            const Vec3 p = pts[i], q = pts[(i + 1) % pts.size()];
            a2 += p.x * q.y - q.x * p.y;
        }
        return std::abs(a2) / 2;
    };
    double v = 0;
    for (std::size_t i = 0; i + 1 < levels.size(); ++i) {
        const double z0 = levels[i], z1 = levels[i + 1];
        if (z1 - z0 < 1e-9) continue;
        v += (z1 - z0) / 6 * (area(z0) + 4 * area((z0 + z1) / 2) + area(z1));
    }
    return v;
}

std::optional<Span> Piece::clip(Vec3 a, Vec3 b) const {
    auto s = rcd::clip(a, b, box_);
    if (!s) return std::nullopt;
    const Vec3 d = b - a;
    for (const auto& c : cuts_) {
        // side(a + d t) = side(a) + dot(n, d) t <= 0
        const double s0 = c.side(a), k = dot(c.normal, d);
        if (std::abs(k) < 1e-12) {
            if (s0 > kGeomEps) return std::nullopt;
            continue;
        }
        const double t = -s0 / k;
        if (k > 0) s->t1 = std::min(s->t1, t);
        else s->t0 = std::max(s->t0, t);
        if (s->t0 > s->t1) return std::nullopt;
    }
    return s;
}

bool Piece::contains(Vec3 p, double tol) const {
    if (p.x < box_.min.x - tol || p.x > box_.max.x + tol || p.y < box_.min.y - tol || p.y > box_.max.y + tol ||
        p.z < box_.min.z - tol || p.z > box_.max.z + tol)
        return false;
    return std::all_of(cuts_.begin(), cuts_.end(), [&](const Plane& c) { return c.side(p) <= tol; });
}

std::optional<double> Piece::topAt(double x, double y) const {
    if (!box_.containsPlanPoint(x, y)) return std::nullopt;
    if (isBox()) return box_.max.z;
    const Vec3 lo{x, y, box_.min.z}, hi{x, y, box_.max.z};
    const auto s = clip(lo, hi);
    if (!s) return std::nullopt;
    return lo.z + (hi.z - lo.z) * s->t1;
}

std::optional<double> Piece::bottomAt(double x, double y) const {
    if (!box_.containsPlanPoint(x, y)) return std::nullopt;
    if (isBox()) return box_.min.z;
    const Vec3 lo{x, y, box_.min.z}, hi{x, y, box_.max.z};
    const auto s = clip(lo, hi);
    if (!s) return std::nullopt;
    return lo.z + (hi.z - lo.z) * s->t0;
}

std::pair<std::optional<Piece>, std::optional<Piece>> Piece::split(const Plane& plane) const {
    const auto verts = isBox() ? regionVertices(box_, {}) : vertices();
    const double tol = 1e-7 * std::max(1.0, length(box_.max - box_.min));
    const bool anyAbove = std::any_of(verts.begin(), verts.end(), [&](Vec3 v) { return plane.side(v) > tol; });
    const bool anyBelow = std::any_of(verts.begin(), verts.end(), [&](Vec3 v) { return plane.side(v) < -tol; });
    if (!anyAbove) return {*this, std::nullopt};
    if (!anyBelow) return {std::nullopt, *this};
    if (const auto ax = axisOf(plane)) {
        // Axis-aligned: trim the box, so box pieces stay boxes.
        auto coord = [&](Vec3& v) -> double& { return ax->first == Axis::X ? v.x : ax->first == Axis::Y ? v.y : v.z; };
        Box3 lo = box_, hi = box_;
        coord(lo.max) = ax->second;
        coord(hi.min) = ax->second;
        if (dot(plane.normal, Vec3{1, 1, 1}) < 0) std::swap(lo, hi);  // normal points to -ve axis
        return {clipped(lo, cuts_), clipped(hi, cuts_)};
    }
    auto below = cuts_, above = cuts_;
    below.push_back(plane);
    above.push_back(plane.flipped());
    return {clipped(box_, below), clipped(box_, above)};
}

bool Solid::isBoxes() const {
    return std::all_of(pieces_.begin(), pieces_.end(), [](const Piece& p) { return p.isBox(); });
}

void Solid::add(const Solid& other) { pieces_.insert(pieces_.end(), other.pieces_.begin(), other.pieces_.end()); }

SpanSet Solid::spans(Vec3 a, Vec3 b) const {
    SpanSet s;
    for (const auto& p : pieces_)
        if (auto sp = p.clip(a, b)) s.push_back(*sp);
    return unite(std::move(s));
}

bool Solid::containsPlanPoint(double x, double y) const {
    return std::any_of(pieces_.begin(), pieces_.end(), [&](const Piece& p) { return p.topAt(x, y).has_value(); });
}

bool Solid::contains(Vec3 p) const {
    return std::any_of(pieces_.begin(), pieces_.end(), [&](const Piece& q) { return q.contains(p); });
}

std::optional<double> Solid::topAt(double x, double y) const {
    std::optional<double> z;
    for (const auto& p : pieces_)
        if (const auto t = p.topAt(x, y)) z = z ? std::max(*z, *t) : *t;
    return z;
}

std::optional<double> Solid::bottomAt(double x, double y) const {
    std::optional<double> z;
    for (const auto& p : pieces_)
        if (const auto t = p.bottomAt(x, y)) z = z ? std::min(*z, *t) : *t;
    return z;
}

Box3 Solid::bounds() const {
    if (pieces_.empty()) return {};
    Box3 r = pieces_.front().bounds();
    for (const auto& p : pieces_) {
        const Box3& b = p.bounds();
        r.min = {std::min(r.min.x, b.min.x), std::min(r.min.y, b.min.y), std::min(r.min.z, b.min.z)};
        r.max = {std::max(r.max.x, b.max.x), std::max(r.max.y, b.max.y), std::max(r.max.z, b.max.z)};
    }
    return r;
}

std::pair<Solid, Solid> Solid::split(const BreakPlane& plane) const { return split(plane.plane()); }

std::pair<Solid, Solid> Solid::split(const Plane& plane) const {
    std::vector<Piece> lo, hi;
    for (const auto& p : pieces_) {
        auto [a, b] = p.split(plane);
        if (a) lo.push_back(std::move(*a));
        if (b) hi.push_back(std::move(*b));
    }
    return {Solid(std::move(lo)), Solid(std::move(hi))};
}

std::optional<Piece> intersect(const Piece& a, const Piece& b, double minVolume) {
    const Box3 &x = a.bounds(), &y = b.bounds();
    const Box3 box{{std::max(x.min.x, y.min.x), std::max(x.min.y, y.min.y), std::max(x.min.z, y.min.z)},
                   {std::min(x.max.x, y.max.x), std::min(x.max.y, y.max.y), std::min(x.max.z, y.max.z)}};
    if (!box.valid()) return std::nullopt;
    auto cuts = a.cuts();
    cuts.insert(cuts.end(), b.cuts().begin(), b.cuts().end());
    auto p = Piece::clipped(box, std::move(cuts));
    if (!p || p->volume() <= minVolume) return std::nullopt;
    return p;
}

Piece prismPiece(const std::vector<Vec3>& outline, double zBottom, double zTop) {
    if (outline.size() < 3) throw std::invalid_argument("A prism outline needs at least 3 points");
    // Signed area gives the winding; each edge's outward normal keeps the inside.
    double a2 = 0;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const Vec3 p = outline[i], q = outline[(i + 1) % outline.size()];
        a2 += p.x * q.y - q.x * p.y;
    }
    if (std::abs(a2) < 1e-9) throw std::invalid_argument("A prism outline has no area");
    const double wind = a2 > 0 ? 1.0 : -1.0;  // +1 counter-clockwise
    std::vector<Plane> cuts;
    Box3 box{{outline[0].x, outline[0].y, zBottom}, {outline[0].x, outline[0].y, zTop}};
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const Vec3 p = outline[i], q = outline[(i + 1) % outline.size()];
        box.min = {std::min(box.min.x, p.x), std::min(box.min.y, p.y), zBottom};
        box.max = {std::max(box.max.x, p.x), std::max(box.max.y, p.y), zTop};
        const Vec3 out{(q.y - p.y) * wind, -(q.x - p.x) * wind, 0};
        cuts.push_back(Plane::through({p.x, p.y, 0}, out));
        // Convex: every other vertex on the inside of this edge.
        for (const auto& r : outline)
            if (cuts.back().side({r.x, r.y, 0}) > 1e-6 * std::max(1.0, length(q - p)))
                throw std::invalid_argument("A prism outline must be convex");
    }
    auto piece = Piece::clipped(box, std::move(cuts));
    if (!piece) throw std::invalid_argument("A prism outline has no area");
    return *piece;
}

Piece roundPiece(double x, double y, double radius, double zBottom, double zTop, int sides) {
    if (sides < 3 || radius <= 0) throw std::invalid_argument("A round piece needs a radius and 3+ sides");
    std::vector<Vec3> pts;
    constexpr double kPi = 3.14159265358979323846;
    for (int i = 0; i < sides; ++i) {
        const double a = 2 * kPi * i / sides;
        pts.push_back({x + radius * std::cos(a), y + radius * std::sin(a), 0});
    }
    return prismPiece(pts, zBottom, zTop);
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

Solid grown(const Solid& solid, double by) {
    if (by == 0) return solid;
    std::vector<Piece> pieces;
    for (const auto& p : solid.pieces()) {
        const Vec3 g{by, by, by};
        std::vector<Plane> cuts;
        for (const auto& c : p.cuts()) cuts.push_back({c.normal, c.offset + by});
        if (auto q = Piece::clipped({p.bounds().min - g, p.bounds().max + g}, std::move(cuts))) pieces.push_back(*q);
    }
    return Solid(std::move(pieces));
}

}  // namespace rcd
