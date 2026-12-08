#pragma once
// Minimal geometry for the prototype. A Solid is a union of axis-aligned boxes;
// the Phase 0 spike swaps this for Open CASCADE solids behind the same queries.
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace rcd {

struct Vec3 {
    double x = 0, y = 0, z = 0;
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double length(Vec3 v);
// Shortest distance between segments p0-p1 and q0-q1.
double segmentDistance(Vec3 p0, Vec3 p1, Vec3 q0, Vec3 q1);
// The closest points (on p, on q) of two segments.
std::pair<Vec3, Vec3> segmentClosestPoints(Vec3 p0, Vec3 p1, Vec3 q0, Vec3 q1);
double polylineLength(const std::vector<Vec3>& path);
// Index i of the segment (path[i], path[i+1]) with the largest rise; 0 for paths under 2 points.
std::size_t longestVerticalSegment(const std::vector<Vec3>& path);

struct Box3 {
    Vec3 min, max;
    bool containsPlanPoint(double x, double y) const;
    bool valid() const;
};

// Parameter range [t0, t1] along a segment.
struct Span {
    double t0 = 0, t1 = 0;
};
using SpanSet = std::vector<Span>;  // sorted, non-overlapping

SpanSet unite(SpanSet spans);
SpanSet subtract(const SpanSet& a, const SpanSet& b);
double measure(const SpanSet& s);

// Part of segment a-b inside the box (Liang-Barsky clip).
std::optional<Span> clip(Vec3 a, Vec3 b, const Box3& box);

enum class Axis { X, Y, Z };

// A break line / plane drawn by the user. Axis-aligned for now:
// Z = a level (horizontal construction joint), X/Y = a vertical break line in plan.
struct BreakPlane {
    Axis axis = Axis::Z;
    double value = 0;
};

// A volume of concrete: union of boxes (boxes may overlap).
class Solid {
public:
    Solid() = default;
    explicit Solid(std::vector<Box3> boxes) : boxes_(std::move(boxes)) {}

    const std::vector<Box3>& boxes() const { return boxes_; }
    bool empty() const { return boxes_.empty(); }
    void add(const Solid& other);

    SpanSet spans(Vec3 a, Vec3 b) const;  // parts of segment a-b inside
    bool containsPlanPoint(double x, double y) const;
    bool contains(Vec3 p) const;
    std::optional<double> topAt(double x, double y) const;     // highest z over the point
    std::optional<double> bottomAt(double x, double y) const;  // lowest z under the point
    Box3 bounds() const;

    // Cuts the solid; first = below / -ve side, second = above / +ve side.
    std::pair<Solid, Solid> split(BreakPlane plane) const;

private:
    std::vector<Box3> boxes_;
};

// Length of a polyline inside `solid`, excluding any part inside `exclude`.
double lengthInside(const std::vector<Vec3>& path, const Solid& solid,
                    const std::vector<const Solid*>& exclude = {});

}  // namespace rcd
