#pragma once
// Geometry for the engine, dependency-free. A Solid is a union of convex pieces: boxes,
// optionally clipped by planes at any angle (sloped soffits, raking joints, polygonal
// sections). Real solids from IFC / Revit are converted to pieces at the edge (occt/).
#include <cstddef>
#include <initializer_list>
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

// A plane dot(normal, p) = offset, normal unit length. "Below" (the -ve side) is
// dot(normal, p) <= offset.
struct Plane {
    Vec3 normal{0, 0, 1};
    double offset = 0;
    static Plane through(Vec3 point, Vec3 normal);  // normal need not be unit length
    double side(Vec3 p) const { return dot(normal, p) - offset; }  // signed distance
    Plane flipped() const { return {normal * -1.0, -offset}; }
};

// A break line / plane drawn by the user. Usually axis-aligned: Z = a level (horizontal
// construction joint), X/Y = a vertical break line in plan. `tilted` (any angle: a raking or
// skewed joint) overrides axis / value.
struct BreakPlane {
    Axis axis = Axis::Z;
    double value = 0;
    std::optional<Plane> tilted{};
    Plane plane() const;
    // The break plane for a plane: axis-aligned when it is, else tilted.
    static BreakPlane of(const Plane& p);
};

// A convex piece of concrete: a box clipped by planes (keeping each plane's -ve side). The box
// is always the piece's tight bounds; a piece with no cuts is just its box.
class Piece {
public:
    Piece() = default;
    Piece(const Box3& box) : box_(box) {}  // a box is a piece (implicit on purpose)
    // nullopt when nothing is left.
    static std::optional<Piece> clipped(const Box3& box, std::vector<Plane> cuts);

    const Box3& bounds() const { return box_; }
    const std::vector<Plane>& cuts() const { return cuts_; }
    bool isBox() const { return cuts_.empty(); }
    // Planes that may carry a face: the bounds' six (outward) and the cuts.
    std::vector<Plane> faces() const;
    std::vector<Vec3> vertices() const;
    double volume() const;
    // The piece cut by a plane: a convex polygon in order round its centre (empty if missed).
    std::vector<Vec3> section(const Plane& plane) const;

    std::optional<Span> clip(Vec3 a, Vec3 b) const;  // part of segment a-b inside
    bool contains(Vec3 p, double tol = 1e-9) const;
    std::optional<double> topAt(double x, double y) const;
    std::optional<double> bottomAt(double x, double y) const;
    // first = -ve side, second = +ve side; either may be empty.
    std::pair<std::optional<Piece>, std::optional<Piece>> split(const Plane& plane) const;

private:
    Box3 box_;
    std::vector<Plane> cuts_;
};

// A volume of concrete: union of convex pieces (pieces may overlap).
class Solid {
public:
    Solid() = default;
    explicit Solid(std::vector<Piece> pieces) : pieces_(std::move(pieces)) {}
    explicit Solid(std::initializer_list<Box3> boxes) : pieces_(boxes.begin(), boxes.end()) {}

    const std::vector<Piece>& pieces() const { return pieces_; }
    bool empty() const { return pieces_.empty(); }
    bool isBoxes() const;  // every piece is a plain box
    void add(const Solid& other);

    SpanSet spans(Vec3 a, Vec3 b) const;  // parts of segment a-b inside
    bool containsPlanPoint(double x, double y) const;
    bool contains(Vec3 p) const;
    std::optional<double> topAt(double x, double y) const;     // highest z over the point
    std::optional<double> bottomAt(double x, double y) const;  // lowest z under the point
    Box3 bounds() const;

    // Cuts the solid; first = below / -ve side, second = above / +ve side.
    std::pair<Solid, Solid> split(const BreakPlane& plane) const;
    std::pair<Solid, Solid> split(const Plane& plane) const;

private:
    std::vector<Piece> pieces_;
};

// The concrete two pieces share, if it has volume (more than `minVolume` mm3): touching
// pieces (a shared face, edge or corner) do not overlap.
std::optional<Piece> intersect(const Piece& a, const Piece& b, double minVolume = 1.0);

// Plan polygon (z ignored, either winding, convex) extruded from zBottom to zTop: a convex
// column or pier section. Throws std::invalid_argument for fewer than 3 points or a
// non-convex outline.
Piece prismPiece(const std::vector<Vec3>& outline, double zBottom, double zTop);
// A vertical round column as a regular polygon of `sides` sides with its vertices on the
// circle (inscribed, so the concrete is never overstated: cover checks stay safe).
Piece roundPiece(double x, double y, double radius, double zBottom, double zTop, int sides = 32);

// The solid grown by `by` (mm) on every face: each piece's box and cuts pushed out. Sharp
// edges stay sharp, so it holds the true offset volume (a keep-out zone) with a margin at
// edges and corners.
Solid grown(const Solid& solid, double by);

// Length of a polyline inside `solid`, excluding any part inside `exclude`.
double lengthInside(const std::vector<Vec3>& path, const Solid& solid,
                    const std::vector<const Solid*>& exclude = {});

}  // namespace rcd
