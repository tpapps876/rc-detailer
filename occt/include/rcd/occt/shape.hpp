#pragma once
// rcd_occt: Open CASCADE solids behind the engine's Solid queries (spans, contains, topAt,
// bottomAt, bounds, split), for concrete that is not a union of axis-aligned boxes: sloped and
// curved members, any-angle construction joints, real IFC / Revit solids.
//
// Phase 0 spike. The engine (core) stays box-based and dependency-free; this module sits at the
// edge (`occt → core`) and no OCCT type appears in this header (pimpl). It answers:
//   - do the OCCT queries agree with Solid on the engine's own geometry (tests: parity), and
//   - can a real solid be handed to the engine (asBoxes: exact when it is box-shaped, else none).
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "rcd/geometry.hpp"

namespace rcd::occt {

// A plane at any angle: a sloped or skewed construction joint. Normal need not be unit length.
struct Plane {
    Vec3 origin;
    Vec3 normal{0, 0, 1};
};
Plane toPlane(BreakPlane p);  // the engine's axis-aligned break plane

// An immutable solid (cheap to copy). Throws std::runtime_error when OCCT fails.
class Shape {
public:
    Shape();  // empty
    static Shape fromSolid(const Solid& solid);  // the boxes, fused
    static Shape box(const Box3& box);
    static Shape cylinder(Vec3 base, double radius, double height);  // vertical (round column)
    // Plan polygon (counter-clockwise or clockwise, z ignored) extruded from zBottom to zTop.
    static Shape prism(const std::vector<Vec3>& outline, double zBottom, double zTop);
    // Points' z are used: a planar polygon at any angle, extruded straight up by `thickness`
    // (a sloped slab).
    static Shape slab(const std::vector<Vec3>& soffit, double thickness);
    static Shape readBrep(const std::string& text);  // OCCT .brep text
    std::string writeBrep() const;

    bool empty() const;
    double volume() const;  // mm3
    Box3 bounds() const;
    bool contains(Vec3 p, double tolerance = 1e-6) const;  // inside or on the surface
    SpanSet spans(Vec3 a, Vec3 b) const;                    // parts of segment a-b inside, t in 0..1
    std::optional<double> topAt(double x, double y) const;    // highest material z over the point
    std::optional<double> bottomAt(double x, double y) const; // lowest material z under the point

    // first = the side the normal points away from, second = the side it points to.
    std::pair<Shape, Shape> split(const Plane& plane) const;
    Shape fused(const Shape& other) const;
    Shape cut(const Shape& other) const;  // openings, voids

    // The engine's representation when the shape is exactly a union of axis-aligned boxes
    // (every face planar and normal to X, Y or Z): the cells of the vertex grid that are inside,
    // merged along X then Y then Z. nullopt for sloped / curved shapes, which the engine cannot
    // detail yet.
    std::optional<Solid> asBoxes() const;

private:
    struct Impl;
    explicit Shape(std::shared_ptr<const Impl> impl);
    std::shared_ptr<const Impl> impl_;
};

}  // namespace rcd::occt
