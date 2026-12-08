#include "rcd/detailing/slab_detailer.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "rcd/codes/bs8666.hpp"
#include "rcd/codes/ec2.hpp"
#include "rcd/detailing/bar_runs.hpp"
#include "rcd/detailing/junctions.hpp"
#include "rcd/detailing/openings.hpp"

namespace rcd::detailing {

std::vector<double> positionsAtSpacing(double a, double b, double spacing) {
    if (b <= a || spacing <= 0) return {(a + b) / 2};
    const int gaps = static_cast<int>(std::ceil((b - a) / spacing - 1e-9));
    std::vector<double> out;
    for (int i = 0; i <= gaps; ++i) out.push_back(a + (b - a) * i / std::max(gaps, 1));
    return out;
}

namespace {

struct Layer {
    const char* name;
    BarMat mat;
    bool alongX;
    double z;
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

}  // namespace

SlabLevels slabLevels(const SlabDesign& d, const Box3& box) {
    return {box.min.z + d.coverBottom + d.b1.dia / 2.0, box.min.z + d.coverBottom + d.b1.dia + d.b2.dia / 2.0,
            box.max.z - d.coverTop - d.t1.dia / 2.0, box.max.z - d.coverTop - d.t1.dia - d.t2.dia / 2.0};
}

SlabContext slabContext(const SlabInput& slab, const std::vector<BeamInput>& beams,
                        const std::vector<Opening>& openings, const std::vector<ConcreteElement>& elements) {
    SlabContext ctx;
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
    const double h = box.max.z - box.min.z;
    const auto [zB1, zB2, zT1, zT2] = slabLevels(d, box);
    const Layer layers[] = {{"B1", d.b1, true, zB1, true},
                            {"B2", d.b2, false, zB2, false},
                            {"T1", d.t1, true, zT1, true},
                            {"T2", d.t2, false, zT2, false}};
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
        if (L.mat.spacing <= 0) continue;
        const double sMax = ec2::slabMaxSpacing(h, L.principal);
        if (L.mat.spacing > sMax)
            out.issues.push_back({Severity::Warning, slab.id,
                                  std::string(L.name) + " spacing " + std::to_string(static_cast<int>(L.mat.spacing)) +
                                      " exceeds " + std::to_string(static_cast<int>(sMax)) + " (EC2 9.3.1.1(3))"});
        const double lap = bs8666::roundUp(
            ec2::lapLength({L.mat.dia, d.fck, d.fyk, ec2::goodBond(L.z - box.min.z, h), 100.0}), st.lapRounding);

        const double u0 = (L.alongX ? box.min.x : box.min.y) + side, u1 = (L.alongX ? box.max.x : box.max.y) - side;
        const auto [v0, v1] = vRange(L.alongX, L.mat.dia);
        auto at = [&](double u, double v) { return L.alongX ? Vec3{u, v, L.z} : Vec3{v, u, L.z}; };
        const Vec3 dir = L.alongX ? Vec3{1, 0, 0} : Vec3{0, 1, 0};

        // Step off parallel beam bar lines (away from the line, staying inside the slab).
        auto clear = [&](double v) {
            for (const auto& line : ctx.avoid) {
                const double need = (L.mat.dia + line.dia) / 2.0;
                if (line.alongX != L.alongX || std::abs(v - line.v) >= need) continue;
                const double up = line.v + need, down = line.v - need;
                v = (v >= line.v && up <= v1) || down < v0 ? up : down;
            }
            return v;
        };
        int k = 0;
        for (double nominal : positionsAtSpacing(v0, v1, L.mat.spacing)) {
            const double v = clear(nominal);
            const auto segs = splitAtJoints(at(u0, v), dir, u1 - u0, pours, lap);
            for (size_t s = 0; s < segs.size(); ++s) {
                Bar bar;
                bar.id = slab.id + "-" + L.name + "-" + std::to_string(s + 1) + "-" + std::to_string(++k);
                bar.memberId = slab.id;
                bar.role = BarRole::Main;
                bar.dia = L.mat.dia;
                bar.path = {at(u0 + segs[s].from, v), at(u0 + segs[s].to, v)};
                bar.shape = bs8666::straight(segs[s].to - segs[s].from);
                out.bars.push_back(std::move(bar));
            }
        }
    }

    // Free-edge U-bars (EC2 9.3.1.4, Fig. 9.8): legs 2h, one between each pair of
    // perpendicular bars, legs at the levels of the perpendicular mats.
    for (const auto& e : free) {
        const EdgeU u = edgeUFor(d, e.normal);
        if (u.spacing <= 0) continue;
        const bool nx = e.normal == Axis::X;
        // Legs in the perpendicular mats' layer: outermost for X edges (B1/T1), second for Y.
        const double zLo = box.min.z + d.coverBottom + (nx ? 0.0 : d.b1.dia) + u.dia / 2.0;
        const double zHi = box.max.z - d.coverTop - (nx ? 0.0 : d.t1.dia) - u.dia / 2.0;
        const double leg = bs8666::roundUp(2.0 * h, st.lengthRounding);
        const double in = e.atMax ? -1.0 : 1.0;
        const double back = e.at + in * (side + u.dia / 2.0), tip = e.at + in * (side + leg);
        // Perpendicular bars run along the normal, so their positions vary along the edge.
        const auto [t0, t1] = vRange(nx, u.dia);
        const auto ts = positionsAtSpacing(t0, t1, u.spacing);
        auto at = [&](double n, double t, double z) { return nx ? Vec3{n, t, z} : Vec3{t, n, z}; };
        const std::string edgeName = std::string(nx ? "X" : "Y") + (e.atMax ? "max" : "min");
        for (size_t i = 0; i + 1 < ts.size(); ++i) {
            const double t = (ts[i] + ts[i + 1]) / 2.0;
            Bar bar;
            bar.id = slab.id + "-U-" + edgeName + "-" + std::to_string(i + 1);
            bar.memberId = slab.id;
            bar.role = BarRole::Main;
            bar.dia = u.dia;
            bar.path = {at(tip, t, zLo), at(back, t, zLo), at(back, t, zHi), at(tip, t, zHi)};
            bar.shape = bs8666::uBar(leg, zHi - zLo + u.dia, leg);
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
