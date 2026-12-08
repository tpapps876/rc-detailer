#include "rcd/detailing/beam_detailer.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <sstream>

#include "rcd/codes/bs8666.hpp"
#include "rcd/codes/ec2.hpp"
#include "rcd/detailing/bar_runs.hpp"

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
              double endCover, std::vector<Bar>& out) {
    const int d = L.layer.dia;
    const double uStart = f.u0 + endCover, uEnd = f.u1 - endCover;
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

bool insideColumn(const Frame& f, double u, const std::vector<ConcreteElement>& elements) {
    const Vec3 mid = f.at(u, (f.v0 + f.v1) / 2, (f.z0 + f.z1) / 2);
    return std::any_of(elements.begin(), elements.end(), [&](const ConcreteElement& e) {
        return e.kind == ElementKind::Column && mid.x > e.box.min.x && mid.x < e.box.max.x && mid.y > e.box.min.y &&
               mid.y < e.box.max.y && e.box.max.z > f.z0 && e.box.min.z < f.z1;
    });
}

}  // namespace

BeamDetail detailBeam(const BeamInput& beam, const std::vector<ConcreteElement>& elements,
                      const std::vector<Pour>& pours, const DetailingStandard& st,
                      const std::optional<SlabTopMat>& slabOver) {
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
    const double zBot = f.z0 + d.cover + d.linkDia + d.bottom.dia / 2.0;
    // Cover from the beam top to its links: the slab top mat, if one passes over, sits above them.
    const double topCover = slabOver ? std::max(d.cover, slabOver->depth) : d.cover;
    out.topCover = topCover;
    const double zTop = f.z1 - topCover - d.linkDia - d.top.dia / 2.0;
    const double gap = (d.top.dia + d.bottom.dia) / 2.0;  // bobs stop at the other layer

    auto lapFor = [&](int dia, double z) {
        const bool good = ec2::goodBond(z - f.z0, h);
        return bs8666::roundUp(ec2::lapLength({dia, d.fck, d.fyk, good, 100.0}), st.lapRounding);
    };
    out.lapBottom = lapFor(d.bottom.dia, zBot);
    out.lapTop = lapFor(d.top.dia, zTop);

    addLayer(f, beam, {d.bottom, zBot, zTop - gap, out.lapBottom, "B"}, pours, d.cover, out.bars);
    addLayer(f, beam, {d.top, zTop, zBot + gap, out.lapTop, "T"}, pours, d.cover, out.bars);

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

    const double li = d.cover + d.linkDia / 2.0;
    const double liTop = topCover + d.linkDia / 2.0;
    int k = 0;
    for (double u = f.u0 + st.firstLinkOffset; u <= f.u1 - st.firstLinkOffset; u += out.linkSpacing) {
        if (insideColumn(f, u, elements)) continue;
        Bar link;
        link.id = beam.id + "-K-" + std::to_string(++k);
        link.memberId = beam.id;
        link.role = BarRole::Link;
        link.dia = d.linkDia;
        link.path = {f.at(u, f.v0 + li, f.z0 + li), f.at(u, f.v1 - li, f.z0 + li), f.at(u, f.v1 - li, f.z1 - liTop),
                     f.at(u, f.v0 + li, f.z1 - liTop), f.at(u, f.v0 + li, f.z0 + li)};
        link.shape = bs8666::closedLink(f.width() - 2 * d.cover, h - d.cover - topCover, d.linkDia);
        out.bars.push_back(std::move(link));
    }

    if (slabOver && topCover > d.cover)
        out.issues.push_back({Severity::Info, beam.id,
                              "Top bars and links dropped below the " + slabOver->slabId + " top mat (top cover " +
                                  std::to_string(static_cast<int>(topCover)) + ")"});

    std::ostringstream info;
    info << "Laps: bottom " << out.lapBottom << " mm, top " << out.lapTop << " mm ("
         << (ec2::goodBond(zTop - f.z0, h) ? "good" : "poor") << " bond at top); links " << out.linkSpacing << " c/c";
    out.issues.push_back({Severity::Info, beam.id, info.str()});
    return out;
}

}  // namespace rcd::detailing
