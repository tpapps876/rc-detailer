#include "rcd/occt/shape.hpp"

#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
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

bool strictlyInside(const TopoDS_Shape& shape, const gp_Pnt& p, double tol) {
    for (TopExp_Explorer e(shape, TopAbs_SOLID); e.More(); e.Next()) {
        BRepClass3d_SolidClassifier c(e.Current(), p, tol);
        if (c.State() == TopAbs_IN) return true;
    }
    return false;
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

Plane toPlane(BreakPlane p) {
    switch (p.axis) {
        case Axis::X: return {{p.value, 0, 0}, {1, 0, 0}};
        case Axis::Y: return {{0, p.value, 0}, {0, 1, 0}};
        case Axis::Z: break;
    }
    return {{0, 0, p.value}, {0, 0, 1}};
}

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
    for (const auto& b : solid.boxes()) {
        (first ? args : tools).Append(BRepPrimAPI_MakeBox(pnt(b.min), pnt(b.max)).Shape());
        first = false;
    }
    if (tools.IsEmpty()) return Shape(std::make_shared<const Impl>(Impl{args.First()}));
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
    const gp_Pln pln(pnt(plane.origin), gp_Dir(plane.normal.x, plane.normal.y, plane.normal.z));
    const TopoDS_Face f = BRepBuilderAPI_MakeFace(pln).Face();
    const gp_Pnt below = pnt(plane.origin - plane.normal * (1.0 / length(plane.normal)));
    const TopoDS_Shape half = BRepPrimAPI_MakeHalfSpace(f, below).Solid();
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

std::optional<Solid> Shape::asBoxes() const {
    if (empty()) return Solid{};
    // Every face must be a plane normal to X, Y or Z.
    for (TopExp_Explorer e(impl_->shape, TopAbs_FACE); e.More(); e.Next()) {
        const BRepAdaptor_Surface surf(TopoDS::Face(e.Current()));
        if (surf.GetType() != GeomAbs_Plane) return std::nullopt;
        const gp_Dir n = surf.Plane().Axis().Direction();
        const double big = std::max({std::abs(n.X()), std::abs(n.Y()), std::abs(n.Z())});
        if (big < 1 - 1e-9) return std::nullopt;
    }
    // The grid of vertex coordinates; each cell is wholly inside or outside.
    std::set<double> xs, ys, zs;
    auto key = [](double v) { return std::round(v * 1e6) / 1e6; };
    for (TopExp_Explorer e(impl_->shape, TopAbs_VERTEX); e.More(); e.Next()) {
        const gp_Pnt p = BRep_Tool::Pnt(TopoDS::Vertex(e.Current()));
        xs.insert(key(p.X()));
        ys.insert(key(p.Y()));
        zs.insert(key(p.Z()));
    }
    const std::vector<double> X(xs.begin(), xs.end()), Y(ys.begin(), ys.end()), Z(zs.begin(), zs.end());

    // Runs along X per (y, z) cell row, then identical runs merged along Y, then along Z.
    struct Run {
        std::size_t x0, x1, y0, y1, z0, z1;
    };
    std::vector<Run> open;   // runs that may still grow in Z
    std::vector<Box3> boxes;
    auto emit = [&](const Run& r) { boxes.push_back({{X[r.x0], Y[r.y0], Z[r.z0]}, {X[r.x1], Y[r.y1], Z[r.z1]}}); };
    for (std::size_t k = 0; k + 1 < Z.size(); ++k) {
        std::vector<Run> layer;  // this z layer, merged along Y
        for (std::size_t j = 0; j + 1 < Y.size(); ++j) {
            std::vector<Run> row;
            for (std::size_t i = 0; i + 1 < X.size(); ++i) {
                const gp_Pnt c((X[i] + X[i + 1]) / 2, (Y[j] + Y[j + 1]) / 2, (Z[k] + Z[k + 1]) / 2);
                if (!strictlyInside(impl_->shape, c, kLinear)) continue;
                if (!row.empty() && row.back().x1 == i) row.back().x1 = i + 1;
                else row.push_back({i, i + 1, j, j + 1, k, k + 1});
            }
            for (auto& r : row) {
                const auto same = std::find_if(layer.begin(), layer.end(), [&](const Run& l) {
                    return l.x0 == r.x0 && l.x1 == r.x1 && l.y1 == j;
                });
                if (same != layer.end()) same->y1 = j + 1;
                else layer.push_back(r);
            }
        }
        std::vector<Run> next;
        for (auto& r : layer) {
            const auto below = std::find_if(open.begin(), open.end(), [&](const Run& o) {
                return o.x0 == r.x0 && o.x1 == r.x1 && o.y0 == r.y0 && o.y1 == r.y1 && o.z1 == k;
            });
            if (below != open.end()) {
                Run grown = *below;
                grown.z1 = k + 1;
                open.erase(below);
                next.push_back(grown);
            } else {
                next.push_back(r);
            }
        }
        for (const auto& o : open) emit(o);  // did not continue into this layer
        open = std::move(next);
    }
    for (const auto& o : open) emit(o);

    Solid result(std::move(boxes));
    // Guard: the boxes must hold the same concrete.
    double v = 0;
    for (const auto& b : result.boxes()) v += (b.max.x - b.min.x) * (b.max.y - b.min.y) * (b.max.z - b.min.z);
    if (std::abs(v - volume()) > 1e-6 * std::max(1.0, volume())) return std::nullopt;
    return result;
}

}  // namespace rcd::occt
