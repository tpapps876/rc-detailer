#include "rcd/detailing/slab_detailer.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <numbers>

#include "rcd/codes/bs8666.hpp"
#include "rcd/codes/ec2.hpp"
#include "rcd/detailing/bar_runs.hpp"
#include "rcd/detailing/junctions.hpp"
#include "rcd/detailing/openings.hpp"
#include "rcd/detailing/zones.hpp"

namespace rcd::detailing {

std::vector<double> positionsAtSpacing(double a, double b, double spacing) {
    if (b <= a || spacing <= 0) return {(a + b) / 2};
    const int gaps = static_cast<int>(std::ceil((b - a) / spacing - 1e-9));
    std::vector<double> out;
    for (int i = 0; i <= gaps; ++i) out.push_back(a + (b - a) * i / std::max(gaps, 1));
    return out;
}

namespace {

constexpr double kUBarGap = 25;  // mm between a U-bar leg tip and an added bar on its line

struct Layer {
    const char* name;
    BarMat mat;
    bool alongX;
    double depth;  // from its face (soffit for B, top for T), square to the face
    bool principal;
};

// U-bar size at a free edge: the smaller of the two mats running perpendicular to it, so the
// U fits at either mat's level.
// Edges with normal X meet the X-direction mats (B1/T1); normal Y meet B2/T2.
struct EdgeU {
    int dia = 0;
    double spacing = 0;  // 0: no perpendicular mat, no U-bars
};

EdgeU edgeUFor(const SlabDesign& d, Axis normal) {
    const BarMat& bot = normal == Axis::X ? d.b1 : d.b2;
    const BarMat& top = normal == Axis::X ? d.t1 : d.t2;
    if (bot.spacing <= 0 && top.spacing <= 0) return {};
    const int dia = bot.spacing <= 0 ? top.dia : top.spacing <= 0 ? bot.dia : std::min(bot.dia, top.dia);
    return {dia, bot.spacing > 0 ? bot.spacing : top.spacing};
}

double areaPerMetre(const BarMat& m) { return std::numbers::pi * m.dia * m.dia / 4.0 * 1000.0 / m.spacing; }

// Soffit and top of a slab as planes z(x, y): flat from the box, or the sloped cuts of the
// element's shape (a ramp or sloped roof). `sec` = 1 / cos(slope): a depth d measured square
// to the face is d * sec measured vertically.
struct Face {
    Plane plane;
    double z(double x, double y) const { return (plane.offset - plane.normal.x * x - plane.normal.y * y) / plane.normal.z; }
    double sec() const { return 1.0 / std::abs(plane.normal.z); }
};
struct SlabSurface {
    Face soffit, top;
    bool sloped = false;
};

SlabSurface slabSurface(const ConcreteElement& el) {
    SlabSurface s{{{{0, 0, -1}, -el.box.min.z}}, {{{0, 0, 1}, el.box.max.z}}, false};
    for (const auto& piece : el.shape.pieces())
        for (const auto& c : piece.cuts()) {
            if (c.normal.z < -1e-9) s.soffit = {c};
            if (c.normal.z > 1e-9) s.top = {c};
        }
    s.sloped = std::abs(std::abs(s.soffit.plane.normal.z) - 1) > 1e-12 || std::abs(std::abs(s.top.plane.normal.z) - 1) > 1e-12;
    return s;
}

}  // namespace

SlabLevels slabLevels(const SlabDesign& d, const Box3& box) {
    return {box.min.z + d.coverBottom + d.b1.dia / 2.0, box.min.z + d.coverBottom + d.b1.dia + d.b2.dia / 2.0,
            box.max.z - d.coverTop - d.t1.dia / 2.0, box.max.z - d.coverTop - d.t1.dia - d.t2.dia / 2.0};
}

SlabDesign zonedDesign(const SlabInput& slab, const Box3& box, const std::vector<DetailingZone>& zones) {
    SlabDesign d = slab.design;
    for (auto [name, mat] : {std::pair{"B1", &d.b1}, {"B2", &d.b2}, {"T1", &d.t1}, {"T2", &d.t2}})
        for (const auto* z : zonesFor(zones, slab.id, box, name)) mat->dia = std::max(mat->dia, z->mat.dia);
    return d;
}

SlabContext slabContext(const SlabInput& slab, const Model& model) {
    const auto& [elements, beams, openings] = std::tie(model.elements, model.beams, model.openings);
    SlabContext ctx;
    for (const auto& z : model.zones)
        if (z.memberId == slab.id || z.memberId.empty()) ctx.zones.push_back(z);
    for (const auto& o : openings)
        if (o.elementId == slab.elementId) ctx.openings.push_back(o);
    auto box = [&](const std::string& id) -> const Box3* {
        for (const auto& e : elements)
            if (e.id == id) return &e.box;
        return nullptr;
    };
    const Box3* s = box(slab.elementId);
    if (!s) return ctx;
    for (const auto& beam : beams) {
        const Box3* b = box(beam.elementId);
        if (!b || b->max.z <= s->min.z || b->min.z >= s->max.z || b->max.x <= s->min.x || b->min.x >= s->max.x ||
            b->max.y <= s->min.y || b->min.y >= s->max.y)
            continue;
        const auto lines = beamBarLines(beam, *b);
        ctx.avoid.insert(ctx.avoid.end(), lines.begin(), lines.end());
    }
    return ctx;
}

SlabDetail detailSlab(const SlabInput& slab, const std::vector<ConcreteElement>& elements,
                      const std::vector<Pour>& pours, const DetailingStandard& st, const SlabContext& ctx) {
    SlabDetail out;
    const auto el = std::find_if(elements.begin(), elements.end(),
                                 [&](const ConcreteElement& e) { return e.id == slab.elementId; });
    if (el == elements.end()) {
        out.issues.push_back({Severity::Error, slab.id, "Slab element " + slab.elementId + " not found"});
        return out;
    }
    const auto& d = slab.design;
    const Box3& box = el->box;
    const SlabSurface surf = slabSurface(*el);
    const double cx = (box.min.x + box.max.x) / 2, cy = (box.min.y + box.max.y) / 2;
    // Thickness square to the soffit (the box height for a flat slab).
    const double h = (surf.top.z(cx, cy) - surf.soffit.z(cx, cy)) / surf.soffit.sec();
    if (surf.sloped)
        out.issues.push_back({Severity::Info, slab.id,
                              "Sloped slab: mats follow the soffit and top, cover square to each face"});
    // Layer depths from their face (square to it): bottom layers from the soffit, top from the top.
    // An outer layer is as thick as its largest bar, zone bars included; each bar sits on its own
    // face side of the layer (depth from the face = layer start + its own radius).
    const SlabDesign thick = zonedDesign(slab, box, ctx.zones);
    const int b1Dia = thick.b1.dia, t1Dia = thick.t1.dia;
    const double dB1 = d.coverBottom + d.b1.dia / 2.0, dB2 = d.coverBottom + b1Dia + d.b2.dia / 2.0;
    const double dT1 = d.coverTop + d.t1.dia / 2.0, dT2 = d.coverTop + t1Dia + d.t2.dia / 2.0;
    // z of a layer at a plan point: depth below the top (top layers) or above the soffit.
    auto levelZ = [&](double x, double y, double depth, bool fromTop) {
        return fromTop ? surf.top.z(x, y) - depth * surf.top.sec() : surf.soffit.z(x, y) + depth * surf.soffit.sec();
    };
    const Layer layers[] = {{"B1", d.b1, true, dB1, true},
                            {"B2", d.b2, false, dB2, false},
                            {"T1", d.t1, true, dT1, true},
                            {"T2", d.t2, false, dT2, false}};
    const double side = d.coverBottom;

    // Free edges get U-bars; bars parallel to such an edge move in by the U-bar size so
    // they sit inside the U (EC2 9.3.1.4, Fig. 9.8).
    const std::vector<FreeEdge> free = d.freeEdgeUBars ? freeEdges(*el, elements) : std::vector<FreeEdge>{};
    auto insetAt = [&](Axis normal, bool atMax) {
        for (const auto& e : free)
            if (e.normal == normal && e.atMax == atMax) return static_cast<double>(edgeUFor(d, normal).dia);
        return 0.0;
    };
    // Range of bar centres across a layer (v = y for X-direction bars, x for Y-direction).
    auto vRange = [&](bool alongX, int dia) {
        const Axis n = alongX ? Axis::Y : Axis::X;
        const double lo = (alongX ? box.min.y : box.min.x) + side + dia / 2.0 + insetAt(n, false);
        const double hi = (alongX ? box.max.y : box.max.x) - side - dia / 2.0 - insetAt(n, true);
        return std::pair{lo, hi};
    };

    for (const auto& L : layers) {
        int k = 0;  // bar number within the layer
        const auto zones = zonesFor(ctx.zones, slab.id, box, L.name);
        const bool fromTop = L.name[0] == 'T';
        const double heightAboveSoffit = fromTop ? h - L.depth : L.depth;
        const double sMax = ec2::slabMaxSpacing(h, L.principal);
        auto checkSpacing = [&](const BarMat& m, const std::string& what) {
            if (m.spacing > sMax)
                out.issues.push_back({Severity::Warning, slab.id,
                                      what + " spacing " + std::to_string(static_cast<int>(m.spacing)) + " exceeds " +
                                          std::to_string(static_cast<int>(sMax)) + " (EC2 9.3.1.1(3))"});
        };

        const double u0 = (L.alongX ? box.min.x : box.min.y) + side, u1 = (L.alongX ? box.max.x : box.max.y) - side;
        const auto [v0, v1] = vRange(L.alongX, L.mat.dia);
        // A bar of the layer: its depth from the face moves with its own radius.
        auto at = [&](double u, double v, int dia) {
            const double x = L.alongX ? u : v, y = L.alongX ? v : u;
            return Vec3{x, y, levelZ(x, y, L.depth + (dia - L.mat.dia) / 2.0, fromTop)};
        };
        // One bar of the layer at v from u = a to b, split at the pour joints with laps.
        auto layBar = [&](double v, int dia, double a3, double b3) {
            const double lap = bs8666::roundUp(
                ec2::lapLength({dia, d.fck, d.fyk, ec2::goodBond(heightAboveSoffit, h), 100.0}), st.lapRounding);
            // Along the bar in 3D (it follows a sloped face); positions below are 3D distances.
            const Vec3 a = at(a3, v, dia), b = at(b3, v, dia);
            const double runLength = length(b - a);
            const Vec3 dir = (b - a) * (1.0 / runLength);
            const auto segs = splitAtJoints(a, dir, runLength, pours, lap);
            for (size_t s = 0; s < segs.size(); ++s) {
                Bar bar;
                bar.id = slab.id + "-" + L.name + "-" + std::to_string(s + 1) + "-" + std::to_string(++k);
                bar.memberId = slab.id;
                bar.role = BarRole::Main;
                bar.dia = dia;
                bar.path = {a + dir * segs[s].from, a + dir * segs[s].to};
                bar.shape = bs8666::straight(segs[s].to - segs[s].from);
                out.bars.push_back(std::move(bar));
            }
        };

        // Step off parallel beam bar lines (away from the line, staying inside the slab).
        auto clear = [&](double v, int dia) {
            for (const auto& line : ctx.avoid) {
                const double need = (dia + line.dia) / 2.0;
                if (line.alongX != L.alongX || std::abs(v - line.v) >= need) continue;
                const double up = line.v + need, down = line.v - need;
                v = (v >= line.v && up <= v1) || down < v0 ? up : down;
            }
            return v;
        };

        // The layer: base design, with Replace zones' strips (detailing/zones.hpp).
        const auto bands = layerBands(v0, v1, L.mat, zones, L.alongX);
        for (const auto& b : bands)
            if (b.mat.spacing > 0)
                checkSpacing(b.mat, b.zone ? std::string(L.name) + " (zone " + b.zone->id + ")" : std::string(L.name));
        std::vector<double> placed;
        for (const auto& p : bandPositions(bands)) {
            const BarMat& m = bands[p.band].mat;
            const double v = clear(p.v, m.dia);
            placed.push_back(v);
            layBar(v, m.dia, u0, u1);
        }

        // Add zones: extra bars between the layer's bars over the zone only.
        std::sort(placed.begin(), placed.end());
        for (const auto* z : resolveAdds(zones, slab.id, out.issues)) {
            const auto [lo, hi] = bandOf(*z, L.alongX);
            double a3 = std::max(u0, L.alongX ? z->region.min.x : z->region.min.y);
            double b3 = std::min(u1, L.alongX ? z->region.max.x : z->region.max.y);
            // Free-edge U-bar legs lie midway between this layer's bars too: stop short of them.
            for (const auto& e : free) {
                if (e.normal != (L.alongX ? Axis::X : Axis::Y) || edgeUFor(d, e.normal).spacing <= 0) continue;
                const double reach = side + bs8666::roundUp(2.0 * h, st.lengthRounding) + kUBarGap;
                if (e.atMax) b3 = std::min(b3, e.at - reach);
                else a3 = std::max(a3, e.at + reach);
            }
            const auto vs = addedPositions(placed, std::max(lo, v0), std::min(hi, v1), z->mat.spacing);
            if (vs.empty() || b3 - a3 < 1.0) {
                out.issues.push_back({Severity::Warning, slab.id,
                                      "Zone " + z->id + " (" + L.name + " add) has no room in the slab: no bars added"});
                continue;
            }
            for (double v : vs) layBar(v, z->mat.dia, a3, b3);
            out.issues.push_back({Severity::Info, slab.id,
                                  "Zone " + z->id + ": " + std::to_string(vs.size()) + " added H" +
                                      std::to_string(z->mat.dia) + " " + L.name + " bars"});
        }
    }

    // Free-edge U-bars (EC2 9.3.1.4, Fig. 9.8): legs 2h, one between each pair of
    // perpendicular bars, legs at the levels of the perpendicular mats.
    for (const auto& e : free) {
        const EdgeU u = edgeUFor(d, e.normal);
        if (u.spacing <= 0) continue;
        const bool nx = e.normal == Axis::X;
        // Legs in the perpendicular mats' layer: outermost for X edges (B1/T1), second for Y.
        const double depthLo = d.coverBottom + (nx ? 0.0 : b1Dia) + u.dia / 2.0;
        const double depthHi = d.coverTop + (nx ? 0.0 : t1Dia) + u.dia / 2.0;
        const double leg = bs8666::roundUp(2.0 * h, st.lengthRounding);
        const double in = e.atMax ? -1.0 : 1.0;
        const double back = e.at + in * (side + u.dia / 2.0), tip = e.at + in * (side + leg);
        // Perpendicular bars run along the normal, so their positions vary along the edge.
        const auto [t0, t1] = vRange(nx, u.dia);
        const auto ts = positionsAtSpacing(t0, t1, u.spacing);
        // Legs follow the faces; the back is vertical at the edge.
        auto at = [&](double n, double t, bool upper) {
            const double x = nx ? n : t, y = nx ? t : n;
            return Vec3{x, y, upper ? levelZ(x, y, depthHi, true) : levelZ(x, y, depthLo, false)};
        };
        const std::string edgeName = std::string(nx ? "X" : "Y") + (e.atMax ? "max" : "min");
        for (size_t i = 0; i + 1 < ts.size(); ++i) {
            const double t = (ts[i] + ts[i + 1]) / 2.0;
            Bar bar;
            bar.id = slab.id + "-U-" + edgeName + "-" + std::to_string(i + 1);
            bar.memberId = slab.id;
            bar.role = BarRole::Main;
            bar.dia = u.dia;
            bar.path = {at(tip, t, false), at(back, t, false), at(back, t, true), at(tip, t, true)};
            const double legLo = length(bar.path[1] - bar.path[0]) + u.dia / 2.0;
            const double legHi = length(bar.path[3] - bar.path[2]) + u.dia / 2.0;
            bar.shape = bs8666::uBar(bs8666::roundDim(legLo), bar.path[2].z - bar.path[1].z + u.dia, bs8666::roundDim(legHi));
            out.bars.push_back(std::move(bar));
        }
        out.issues.push_back({Severity::Info, slab.id,
                              "Free edge " + edgeName + ": H" + std::to_string(u.dia) + " U-bars, legs " +
                                  std::to_string(static_cast<int>(leg)) + " (EC2 9.3.1.4)"});
    }

    applyOpenings(out.bars, ctx.openings, {Axis::Z, d.coverBottom, d.fck, d.fyk, box}, st, out.issues);

    // EC2 9.3.1.1(1): minimum tension steel per metre in the principal bottom layer.
    const double dEff = h - d.coverBottom - d.b1.dia / 2.0;
    if (d.b1.spacing > 0 && areaPerMetre(d.b1) < ec2::beamAsMin(d.fck, d.fyk, 1000, dEff))
        out.issues.push_back({Severity::Warning, slab.id, "B1 below As,min (EC2 9.3.1.1(1))"});
    return out;
}

}  // namespace rcd::detailing
