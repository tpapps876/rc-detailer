#include "rcd/occt/shape.hpp"

#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepGProp.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeHalfSpace.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <IntCurvesFace_ShapeIntersector.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Lin.hxx>
#include <gp_Pln.hxx>

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>
#include <stdexcept>

namespace rcd::occt {

struct Shape::Impl {
    TopoDS_Shape shape;
};

namespace {

constexpr double kLinear = 1e-6;  // mm: OCCT confusion tolerance scale for our coordinates

gp_Pnt pnt(Vec3 v) { return {v.x, v.y, v.z}; }

// Fuses solids and merges coplanar faces, so later queries see clean topology.
TopoDS_Shape unify(const TopoDS_Shape& s) {
    ShapeUpgrade_UnifySameDomain u(s, true, true, false);
    u.Build();
    return u.Shape();
}

template <class Op>
TopoDS_Shape boolean(const TopoDS_Shape& a, const TopoDS_Shape& b, const char* what) {
    Op op(a, b);
    if (!op.IsDone()) throw std::runtime_error(std::string("Open CASCADE ") + what + " failed");
    return unify(op.Shape());
}

bool isInside(const TopoDS_Shape& shape, const gp_Pnt& p, double tol) {
    for (TopExp_Explorer e(shape, TopAbs_SOLID); e.More(); e.Next()) {
        BRepClass3d_SolidClassifier c(e.Current(), p, tol);
        if (c.State() == TopAbs_IN || c.State() == TopAbs_ON) return true;
    }
    return false;
}

// The half-space below an engine plane (dot(n, p) <= d) as an OCCT solid.
TopoDS_Shape halfSpace(const Plane& p) {
    const Vec3 o = p.normal * p.offset;
    const gp_Pln pln(pnt(o), gp_Dir(p.normal.x, p.normal.y, p.normal.z));
    const TopoDS_Face f = BRepBuilderAPI_MakeFace(pln).Face();
    return BRepPrimAPI_MakeHalfSpace(f, pnt(o - p.normal)).Solid();
}

// Keeps the part of `s` below the plane.
TopoDS_Shape halfSpaceCut(const TopoDS_Shape& s, const Plane& p) {
    BRepAlgoAPI_Common op(s, halfSpace(p));
    if (!op.IsDone()) throw std::runtime_error("Open CASCADE half-space cut failed");
    return op.Shape();
}

TopoDS_Shape face(const std::vector<Vec3>& pts) {
    if (pts.size() < 3) throw std::invalid_argument("A polygon needs at least 3 points");
    BRepBuilderAPI_MakePolygon poly;
    for (const auto& p : pts) poly.Add(pnt(p));
    poly.Close();
    BRepBuilderAPI_MakeFace f(poly.Wire(), true);
    if (!f.IsDone()) throw std::invalid_argument("Polygon is not planar");
    return f.Shape();
}

}  // namespace

Shape::Shape() : impl_(std::make_shared<const Impl>()) {}
Shape::Shape(std::shared_ptr<const Impl> impl) : impl_(std::move(impl)) {}

Shape Shape::box(const Box3& b) {
    if (!b.valid()) throw std::invalid_argument("Invalid box");
    return Shape(std::make_shared<const Impl>(Impl{BRepPrimAPI_MakeBox(pnt(b.min), pnt(b.max)).Shape()}));
}

Shape Shape::fromSolid(const Solid& solid) {
    if (solid.empty()) return {};
    TopTools_ListOfShape args, tools;
    bool first = true;
    for (const auto& piece : solid.pieces()) {
        const Box3& b = piece.bounds();
        TopoDS_Shape s = BRepPrimAPI_MakeBox(pnt(b.min), pnt(b.max)).Shape();
        for (const auto& c : piece.cuts()) s = halfSpaceCut(s, c);
        (first ? args : tools).Append(s);
        first = false;
    }
    if (tools.IsEmpty()) return Shape(std::make_shared<const Impl>(Impl{unify(args.First())}));
    BRepAlgoAPI_Fuse fuse;
    fuse.SetArguments(args);
    fuse.SetTools(tools);
    fuse.Build();
    if (!fuse.IsDone()) throw std::runtime_error("Open CASCADE fuse failed");
    return Shape(std::make_shared<const Impl>(Impl{unify(fuse.Shape())}));
}

Shape Shape::cylinder(Vec3 base, double radius, double height) {
    const gp_Ax2 axis(pnt(base), gp::DZ());
    return Shape(std::make_shared<const Impl>(Impl{BRepPrimAPI_MakeCylinder(axis, radius, height).Shape()}));
}

Shape Shape::prism(const std::vector<Vec3>& outline, double zBottom, double zTop) {
    std::vector<Vec3> pts;
    for (const auto& p : outline) pts.push_back({p.x, p.y, zBottom});
    return Shape(std::make_shared<const Impl>(
        Impl{BRepPrimAPI_MakePrism(face(pts), gp_Vec(0, 0, zTop - zBottom)).Shape()}));
}

Shape Shape::slab(const std::vector<Vec3>& soffit, double thickness) {
    return Shape(std::make_shared<const Impl>(
        Impl{BRepPrimAPI_MakePrism(face(soffit), gp_Vec(0, 0, thickness)).Shape()}));
}

Shape Shape::readBrep(const std::string& text) {
    std::istringstream in(text);
    TopoDS_Shape s;
    BRep_Builder builder;
    BRepTools::Read(s, in, builder);
    if (s.IsNull()) throw std::runtime_error("Not an Open CASCADE .brep shape");
    return Shape(std::make_shared<const Impl>(Impl{s}));
}

Shape Shape::scaled(double factor) const {
    if (empty()) return *this;
    gp_Trsf t;
    t.SetScale(gp::Origin(), factor);
    return Shape(std::make_shared<const Impl>(Impl{BRepBuilderAPI_Transform(impl_->shape, t, true).Shape()}));
}

std::string Shape::writeBrep() const {
    std::ostringstream out;
    BRepTools::Write(impl_->shape, out);
    return out.str();
}

bool Shape::empty() const {
    if (impl_->shape.IsNull()) return true;
    TopExp_Explorer e(impl_->shape, TopAbs_SOLID);
    return !e.More();
}

double Shape::volume() const {
    if (empty()) return 0;
    GProp_GProps props;
    BRepGProp::VolumeProperties(impl_->shape, props);
    return props.Mass();
}

Box3 Shape::bounds() const {
    if (empty()) return {};
    Bnd_Box b;
    BRepBndLib::AddOptimal(impl_->shape, b, false, false);
    double x0, y0, z0, x1, y1, z1;
    b.Get(x0, y0, z0, x1, y1, z1);
    return {{x0, y0, z0}, {x1, y1, z1}};
}

bool Shape::contains(Vec3 p, double tolerance) const {
    return !empty() && isInside(impl_->shape, pnt(p), tolerance);
}

SpanSet Shape::spans(Vec3 a, Vec3 b) const {
    const double len = length(b - a);
    if (empty() || len < kLinear) return {};
    // Where the line crosses the surface, then which pieces between crossings are inside.
    const gp_Lin line(pnt(a), gp_Dir(b.x - a.x, b.y - a.y, b.z - a.z));
    IntCurvesFace_ShapeIntersector hit;
    hit.Load(impl_->shape, kLinear);
    hit.Perform(line, -kLinear, len + kLinear);
    std::vector<double> t{0.0, 1.0};
    for (int i = 1; i <= hit.NbPnt(); ++i) t.push_back(std::clamp(hit.WParameter(i) / len, 0.0, 1.0));
    std::sort(t.begin(), t.end());
    SpanSet s;
    for (std::size_t i = 0; i + 1 < t.size(); ++i) {
        if (t[i + 1] - t[i] < kLinear / len) continue;
        const Vec3 mid = a + (b - a) * ((t[i] + t[i + 1]) / 2);
        if (isInside(impl_->shape, pnt(mid), kLinear)) s.push_back({t[i], t[i + 1]});
    }
    return unite(std::move(s));
}

std::optional<double> Shape::topAt(double x, double y) const {
    if (empty()) return std::nullopt;
    const Box3 bb = bounds();
    const Vec3 lo{x, y, bb.min.z - 1}, hi{x, y, bb.max.z + 1};
    const auto s = spans(lo, hi);
    if (s.empty()) return std::nullopt;
    return lo.z + (hi.z - lo.z) * s.back().t1;
}

std::optional<double> Shape::bottomAt(double x, double y) const {
    if (empty()) return std::nullopt;
    const Box3 bb = bounds();
    const Vec3 lo{x, y, bb.min.z - 1}, hi{x, y, bb.max.z + 1};
    const auto s = spans(lo, hi);
    if (s.empty()) return std::nullopt;
    return lo.z + (hi.z - lo.z) * s.front().t0;
}

std::pair<Shape, Shape> Shape::split(const Plane& plane) const {
    if (empty()) return {};
    const TopoDS_Shape half = halfSpace(plane);
    return {Shape(std::make_shared<const Impl>(Impl{boolean<BRepAlgoAPI_Common>(impl_->shape, half, "split")})),
            Shape(std::make_shared<const Impl>(Impl{boolean<BRepAlgoAPI_Cut>(impl_->shape, half, "split")}))};
}

Shape Shape::fused(const Shape& other) const {
    if (empty()) return other;
    if (other.empty()) return *this;
    return Shape(std::make_shared<const Impl>(Impl{boolean<BRepAlgoAPI_Fuse>(impl_->shape, other.impl_->shape, "fuse")}));
}

Shape Shape::cut(const Shape& other) const {
    if (empty() || other.empty()) return *this;
    return Shape(std::make_shared<const Impl>(Impl{boolean<BRepAlgoAPI_Cut>(impl_->shape, other.impl_->shape, "cut")}));
}

namespace {

// Outward plane of a planar face (engine convention: material on the -ve side), or none.
std::optional<Plane> outwardPlane(const TopoDS_Face& f) {
    const BRepAdaptor_Surface surf(f);
    if (surf.GetType() != GeomAbs_Plane) return std::nullopt;
    const gp_Pln pl = surf.Plane();
    gp_Dir n = pl.Axis().Direction();
    if (f.Orientation() == TopAbs_REVERSED) n.Reverse();
    const gp_Pnt o = pl.Location();
    return Plane::through({o.X(), o.Y(), o.Z()}, {n.X(), n.Y(), n.Z()});
}

std::vector<Vec3> verticesOf(const TopoDS_Shape& s) {
    std::vector<Vec3> out;
    for (TopExp_Explorer e(s, TopAbs_VERTEX); e.More(); e.Next()) {
        const gp_Pnt p = BRep_Tool::Pnt(TopoDS::Vertex(e.Current()));
        out.push_back({p.X(), p.Y(), p.Z()});
    }
    return out;
}

// Convex decomposition of a planar solid: a solid is convex when no face plane has vertices
// outside it; otherwise split it by such a (re-entrant) face plane and recurse.
bool decompose(const TopoDS_Shape& shape, std::vector<Piece>& out, int depth) {
    if (depth > 64) return false;
    for (TopExp_Explorer se(shape, TopAbs_SOLID); se.More(); se.Next()) {
        const TopoDS_Shape solid = se.Current();
        std::vector<Plane> planes;
        for (TopExp_Explorer fe(solid, TopAbs_FACE); fe.More(); fe.Next()) {
            const auto p = outwardPlane(TopoDS::Face(fe.Current()));
            if (!p) return false;  // curved
            planes.push_back(*p);
        }
        const auto verts = verticesOf(solid);
        if (verts.empty()) continue;
        Box3 bounds{verts.front(), verts.front()};
        for (const auto& v : verts) {
            bounds.min = {std::min(bounds.min.x, v.x), std::min(bounds.min.y, v.y), std::min(bounds.min.z, v.z)};
            bounds.max = {std::max(bounds.max.x, v.x), std::max(bounds.max.y, v.y), std::max(bounds.max.z, v.z)};
        }
        const double tol = 1e-6 * std::max(1.0, length(bounds.max - bounds.min));
        const auto reentrant = std::find_if(planes.begin(), planes.end(), [&](const Plane& p) {
            return std::any_of(verts.begin(), verts.end(), [&](Vec3 v) { return p.side(v) > tol; });
        });
        if (reentrant == planes.end()) {
            if (auto piece = Piece::clipped(bounds, planes)) out.push_back(*piece);
            continue;
        }
        const TopoDS_Shape half = halfSpace(*reentrant);
        if (!decompose(boolean<BRepAlgoAPI_Common>(solid, half, "decompose"), out, depth + 1) ||
            !decompose(boolean<BRepAlgoAPI_Cut>(solid, half, "decompose"), out, depth + 1))
            return false;
    }
    return true;
}

}  // namespace

std::optional<Solid> Shape::asPieces() const {
    if (empty()) return Solid{};
    std::vector<Piece> pieces;
    if (!decompose(impl_->shape, pieces, 0)) return std::nullopt;
    Solid result(std::move(pieces));
    // Guard: the pieces must hold the same concrete.
    double v = 0;
    for (const auto& p : result.pieces()) v += p.volume();
    if (std::abs(v - volume()) > 1e-6 * std::max(1.0, volume())) return std::nullopt;
    return result;
}

}  // namespace rcd::occt
