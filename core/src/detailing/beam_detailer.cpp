#include "rcd/detailing/beam_detailer.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <numbers>
#include <sstream>

#include "rcd/codes/bs8666.hpp"
#include "rcd/codes/ec2.hpp"
#include "rcd/detailing/bar_runs.hpp"
#include "rcd/systems/library.hpp"

namespace rcd::detailing {
namespace {

// Beam frame: u along the span, v across, z up. Axis-aligned for the prototype.
struct Frame {
    bool alongX;
    double u0, u1, v0, v1, z0, z1;

    static Frame of(const Box3& b) {
        const bool x = (b.max.x - b.min.x) >= (b.max.y - b.min.y);
        return x ? Frame{true, b.min.x, b.max.x, b.min.y, b.max.y, b.min.z, b.max.z}
                 : Frame{false, b.min.y, b.max.y, b.min.x, b.max.x, b.min.z, b.max.z};
    }
    Vec3 at(double u, double v, double z) const { return alongX ? Vec3{u, v, z} : Vec3{v, u, z}; }
    Vec3 dir() const { return alongX ? Vec3{1, 0, 0} : Vec3{0, 1, 0}; }
    double width() const { return v1 - v0; }
    double depth() const { return z1 - z0; }
};

std::vector<double> spread(double a, double b, int n) {
    if (n <= 1) return {(a + b) / 2};
    std::vector<double> out;
    for (int i = 0; i < n; ++i) out.push_back(a + (b - a) * i / (n - 1));
    return out;
}

double areaOf(int dia) { return std::numbers::pi * dia * dia / 4.0; }

struct LayerSpec {
    BarLayer layer;
    double z;          // bar centreline level
    double bobToZ;     // level the end bobs reach (centreline)
    double lap;
    const char* name;
};

void addLayer(const Frame& f, const BeamInput& beam, const LayerSpec& L, const std::vector<Pour>& pours,
              double uStart, double uEnd, std::vector<Bar>& out) {
    const int d = L.layer.dia;
    const double inset = beam.design.cover + beam.design.linkDia + d / 2.0;
    const auto segs = splitAtJoints(f.at(uStart, f.v0 + inset, L.z), f.dir(), uEnd - uStart, pours, L.lap);
    // External bob leg: from the far face of the bar to the far face at the bob end.
    const double leg = std::abs(L.bobToZ - L.z) + d;

    int k = 0;
    for (double v : spread(f.v0 + inset, f.v1 - inset, L.layer.count)) {
        for (size_t s = 0; s < segs.size(); ++s) {
            const auto& seg = segs[s];
            const double a = uStart + seg.from, b = uStart + seg.to;
            Bar bar;
            bar.id = beam.id + "-" + L.name + std::to_string(s + 1) + "-" + std::to_string(++k);
            bar.memberId = beam.id;
            bar.role = BarRole::Main;
            bar.dia = d;
            const double ua = seg.atRunStart ? a + d / 2.0 : a;
            const double ub = seg.atRunEnd ? b - d / 2.0 : b;
            if (seg.atRunStart) bar.path.push_back(f.at(ua, v, L.bobToZ));
            bar.path.push_back(f.at(ua, v, L.z));
            bar.path.push_back(f.at(ub, v, L.z));
            if (seg.atRunEnd) bar.path.push_back(f.at(ub, v, L.bobToZ));

            const double straight = b - a;
            if (seg.atRunStart && seg.atRunEnd) bar.shape = bs8666::uBar(leg, straight, leg);
            else if (seg.atRunStart || seg.atRunEnd) bar.shape = bs8666::lBar(straight, leg);
            else bar.shape = bs8666::straight(straight);
            out.push_back(std::move(bar));
        }
    }
}

// Links stop where the beam passes through a column or a primary beam.
bool insideSupport(const Frame& f, double u, const std::vector<ConcreteElement>& elements,
                   const std::vector<Box3>& primaries) {
    const Vec3 mid = f.at(u, (f.v0 + f.v1) / 2, (f.z0 + f.z1) / 2);
    auto inside = [&](const Box3& b) {
        return mid.x > b.min.x && mid.x < b.max.x && mid.y > b.min.y && mid.y < b.max.y && b.max.z > f.z0 &&
               b.min.z < f.z1;
    };
    return std::any_of(elements.begin(), elements.end(),
                       [&](const ConcreteElement& e) { return e.kind == ElementKind::Column && inside(e.box); }) ||
           std::any_of(primaries.begin(), primaries.end(), inside);
}

const ConcreteElement* elementOf(const std::string& id, const std::vector<ConcreteElement>& elements) {
    const auto it =
        std::find_if(elements.begin(), elements.end(), [&](const ConcreteElement& e) { return e.id == id; });
    return it == elements.end() ? nullptr : &*it;
}

}  // namespace

BeamLevels beamLevels(const BeamDesign& d, const Box3& box, const std::optional<SlabTopMat>& slabOver) {
    BeamLevels l;
    l.topCover = slabOver ? std::max(d.cover, slabOver->depth) : d.cover;
    l.zBot = box.min.z + d.cover + d.linkDia + d.bottom.dia / 2.0;
    l.zTop = box.max.z - l.topCover - d.linkDia - d.top.dia / 2.0;
    return l;
}

std::vector<BarLine> beamBarLines(const BeamInput& beam, const Box3& box) {
    const Frame f = Frame::of(box);
    std::vector<BarLine> out;
    for (const BarLayer& layer : {beam.design.bottom, beam.design.top}) {
        const double inset = beam.design.cover + beam.design.linkDia + layer.dia / 2.0;
        for (double v : spread(f.v0 + inset, f.v1 - inset, layer.count)) out.push_back({f.alongX, v, layer.dia});
    }
    return out;
}

BeamLevels resolvedLevels(const BeamInput& beam, const Box3& box, const BeamContext& ctx) {
    BeamLevels l = beamLevels(beam.design, box, ctx.slabOver);
    l.zBot = std::max(l.zBot, ctx.minZBot.value_or(l.zBot));
    l.zTop = std::min(l.zTop, ctx.maxZTop.value_or(l.zTop));
    return l;
}

BeamContext beamContext(const BeamInput& beam, const Model& model) {
    const auto& [elements, beams, columns, slabs] = std::tie(model.elements, model.beams, model.columns, model.slabs);
    BeamContext ctx;
    const ConcreteElement* el = elementOf(beam.elementId, elements);
    if (!el) return ctx;
    ctx.slabOver = slabTopMatOver(el->box, slabs, elements, model.zones);
    const Frame f = Frame::of(el->box);
    constexpr double kTol = 1.0;
    // Ends in a column: bars stop inside the column's links (column > beam at the node).
    for (const auto& c : columns) {
        const Column& col = c.column;
        const double cu = f.alongX ? col.x : col.y, cv = f.alongX ? col.y : col.x;
        const double half = (f.alongX ? col.b : col.h) / 2.0;
        if (cv < f.v0 - kTol || cv > f.v1 + kTol || col.zTop < f.z0 || col.zBase > f.z1) continue;
        const double inset = c.design.cover + c.design.linkDia;
        if (std::abs(cu - half - f.u0) < half + kTol && cu < (f.u0 + f.u1) / 2) ctx.startU = cu - half + inset;
        if (std::abs(cu + half - f.u1) < half + kTol && cu > (f.u0 + f.u1) / 2) ctx.endU = cu + half - inset;
    }
    for (const auto& other : beams) {
        const ConcreteElement* oe = elementOf(other.elementId, elements);
        if (!oe || other.id == beam.id) continue;
        const Frame g = Frame::of(oe->box);
        if (g.alongX == f.alongX) continue;  // only perpendicular beams form a node
        const Box3& a = el->box;
        const Box3& b = oe->box;
        const bool meet = a.min.x <= b.max.x + kTol && b.min.x <= a.max.x + kTol && a.min.y <= b.max.y + kTol &&
                          b.min.y <= a.max.y + kTol && a.min.z < b.max.z && b.min.z < a.max.z;
        if (!meet) continue;
        const double spanF = f.u1 - f.u0, spanG = g.u1 - g.u0;
        const auto chosen = primaryOverride(model.junctions, beam.id, other.id);
        const bool otherIsPrimary = chosen                  ? !*chosen
                                    : g.depth() != f.depth() ? g.depth() > f.depth()
                                    : spanG != spanF        ? spanG > spanF
                                                            : other.id < beam.id;
        if (!otherIsPrimary) continue;

        const BeamLevels pl = beamLevels(other.design, b, slabTopMatOver(b, slabs, elements, model.zones));
        const auto& pd = other.design;
        const auto& d = beam.design;
        const double minBot = pl.zBot + (pd.bottom.dia + d.bottom.dia) / 2.0;
        const double maxTop = pl.zTop - (pd.top.dia + d.top.dia) / 2.0;
        ctx.minZBot = std::max(ctx.minZBot.value_or(minBot), minBot);
        ctx.maxZTop = std::min(ctx.maxZTop.value_or(maxTop), maxTop);
        ctx.primaries.push_back(other.id);
        ctx.primaryBoxes.push_back(b);

        // The primary's extent along this beam's span; an end that frames into it anchors
        // inside the primary's bars (cover + link + bar from its far face).
        const double p0 = f.alongX ? b.min.x : b.min.y, p1 = f.alongX ? b.max.x : b.max.y;
        const double inset = pd.cover + pd.linkDia + std::max(pd.bottom.dia, pd.top.dia);
        if (p0 <= f.u0 + kTol && p1 < (f.u0 + f.u1) / 2) ctx.startU = p0 + inset;
        if (p1 >= f.u1 - kTol && p0 > (f.u0 + f.u1) / 2) ctx.endU = p1 - inset;
    }
    // Pile caps (piled foundations): an end that reaches into a cap anchors to the cap's far
    // face, inside its side U-bars and bottom mat; a beam running through a cap laps through
    // it. Links stop at the cap faces.
    for (const auto& cap : model.pileCaps) {
        const ConcreteElement* ce = elementOf(cap.elementId, elements);
        if (!ce) continue;
        const Box3 b = systems::capBody(*ce);
        const Box3& a = el->box;
        const bool meet = a.min.x <= b.max.x + kTol && b.min.x <= a.max.x + kTol && a.min.y <= b.max.y + kTol &&
                          b.min.y <= a.max.y + kTol && a.min.z < b.max.z && b.min.z < a.max.z;
        if (!meet) continue;
        const auto& cd = cap.design;
        const double p0 = f.alongX ? b.min.x : b.min.y, p1 = f.alongX ? b.max.x : b.max.y;
        const double inset = cd.cover + cd.sides.dia + cd.bottom.dia;
        bool anchored = false;
        if (p0 <= f.u0 + kTol && p1 < (f.u0 + f.u1) / 2) {
            ctx.startU = p0 + inset;
            anchored = true;
        }
        if (p1 >= f.u1 - kTol && p0 > (f.u0 + f.u1) / 2) {
            ctx.endU = p1 - inset;
            anchored = true;
        }
        ctx.caps.push_back({cap.id, anchored});
        ctx.primaryBoxes.push_back(b);
    }
    return ctx;
}

BeamDetail detailBeam(const BeamInput& beam, const std::vector<ConcreteElement>& elements,
                      const std::vector<Pour>& pours, const DetailingStandard& st, const BeamContext& ctx) {
    BeamDetail out;
    const auto el = std::find_if(elements.begin(), elements.end(),
                                 [&](const ConcreteElement& e) { return e.id == beam.elementId; });
    if (el == elements.end()) {
        out.issues.push_back({Severity::Error, beam.id, "Beam element " + beam.elementId + " not found"});
        return out;
    }
    const Frame f = Frame::of(el->box);
    const auto& d = beam.design;
    const double h = f.depth();
    const BeamLevels own = beamLevels(d, el->box, ctx.slabOver);
    out.topCover = own.topCover;
    // At a primary beam, the secondary's bars pass inside the primary's bars.
    const BeamLevels lv = resolvedLevels(beam, el->box, ctx);
    const double zBot = lv.zBot, zTop = lv.zTop;
    const double gap = (d.top.dia + d.bottom.dia) / 2.0;  // bobs stop at the other layer

    auto lapFor = [&](int dia, double z) {
        const bool good = ec2::goodBond(z - f.z0, h);
        return bs8666::roundUp(ec2::lapLength({dia, d.fck, d.fyk, good, 100.0}), st.lapRounding);
    };
    out.lapBottom = lapFor(d.bottom.dia, zBot);
    out.lapTop = lapFor(d.top.dia, zTop);

    const double uStart = ctx.startU.value_or(f.u0 + d.cover), uEnd = ctx.endU.value_or(f.u1 - d.cover);
    addLayer(f, beam, {d.bottom, zBot, zTop - gap, out.lapBottom, "B"}, pours, uStart, uEnd, out.bars);
    // Top bar bobs sit inside the bottom bar bobs.
    addLayer(f, beam, {d.top, zTop, zBot + gap, out.lapTop, "T"}, pours, uStart + d.bottom.dia, uEnd - d.bottom.dia,
             out.bars);

    // Links: EC2 9.2.2(6) spacing cap; stop at column faces (columns run through the node).
    const double dEff = h - d.cover - d.linkDia - d.bottom.dia / 2.0;
    const double sMax = std::floor(ec2::beamLinkMaxSpacing(dEff) / 25.0) * 25.0;
    out.linkSpacing = std::min(d.linkSpacing, sMax);
    if (d.linkSpacing > sMax)
        out.issues.push_back({Severity::Warning, beam.id,
                              "Link spacing " + std::to_string(static_cast<int>(d.linkSpacing)) +
                                  " exceeds 0.75d; reduced to " + std::to_string(static_cast<int>(sMax)) +
                                  " (EC2 9.2.2(6))"});
    const double rhoW = 2 * areaOf(d.linkDia) / (out.linkSpacing * f.width());
    if (rhoW < ec2::rhoWMin(d.fck, d.fyk))
        out.issues.push_back({Severity::Warning, beam.id, "Links below minimum shear reinforcement (EC2 9.2.2(5))"});
    if (d.bottom.count * areaOf(d.bottom.dia) < ec2::beamAsMin(d.fck, d.fyk, f.width(), dEff))
        out.issues.push_back({Severity::Warning, beam.id, "Bottom bars below As,min (EC2 9.2.1.1)"});

    // Links wrap the bars: their bottom and top legs sit on the outer bars.
    const double li = d.cover + d.linkDia / 2.0;
    const double zLinkBot = zBot - d.bottom.dia / 2.0 - d.linkDia / 2.0;
    const double zLinkTop = zTop + d.top.dia / 2.0 + d.linkDia / 2.0;
    int k = 0;
    for (double u = f.u0 + st.firstLinkOffset; u <= f.u1 - st.firstLinkOffset; u += out.linkSpacing) {
        if (insideSupport(f, u, elements, ctx.primaryBoxes)) continue;
        Bar link;
        link.id = beam.id + "-K-" + std::to_string(++k);
        link.memberId = beam.id;
        link.role = BarRole::Link;
        link.dia = d.linkDia;
        link.path = {f.at(u, f.v0 + li, zLinkBot), f.at(u, f.v1 - li, zLinkBot), f.at(u, f.v1 - li, zLinkTop),
                     f.at(u, f.v0 + li, zLinkTop), f.at(u, f.v0 + li, zLinkBot)};
        link.shape = bs8666::closedLink(f.width() - 2 * d.cover, zLinkTop - zLinkBot + d.linkDia, d.linkDia);
        out.bars.push_back(std::move(link));
    }

    if (ctx.slabOver && own.topCover > d.cover)
        out.issues.push_back({Severity::Info, beam.id,
                              "Top bars and links dropped below the " + ctx.slabOver->slabId + " top mat (top cover " +
                                  std::to_string(static_cast<int>(own.topCover)) + ")"});
    for (const auto& p : ctx.primaries)
        out.issues.push_back({Severity::Info, beam.id,
                              "Secondary to " + p + ": bars pass inside " + p + "'s bars" +
                                  (ctx.startU || ctx.endU ? ", anchored into " + p : std::string())});

    for (const auto& c : ctx.caps)
        out.issues.push_back({Severity::Info, beam.id,
                              (c.anchored ? "Anchored into pile cap " : "Bars lap through pile cap ") + c.capId +
                                  "; links stop at the cap faces"});

    std::ostringstream info;
    info << "Laps: bottom " << out.lapBottom << " mm, top " << out.lapTop << " mm ("
         << (ec2::goodBond(zTop - f.z0, h) ? "good" : "poor") << " bond at top); links " << out.linkSpacing << " c/c";
    out.issues.push_back({Severity::Info, beam.id, info.str()});
    return out;
}

}  // namespace rcd::detailing
