#include "rcd/io/section_svg.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <ostream>

#include "bar_painter.hpp"

namespace rcd::io {
namespace {

double coord(Vec3 p, Axis a) { return a == Axis::X ? p.x : a == Axis::Y ? p.y : p.z; }
double lo(const Box3& b, Axis a) { return coord(b.min, a); }
double hi(const Box3& b, Axis a) { return coord(b.max, a); }

// Horizontal / vertical drawing axes for a cut (see the header for the frame).
struct Frame {
    Axis h, v;
    double hSign;  // -1 when right is the negative model axis
    std::pair<double, double> map(Vec3 p) const { return {hSign * coord(p, h), coord(p, v)}; }
};

Frame frameOf(const SectionCut& c) {
    switch (c.normal) {
        case Axis::X: return {Axis::Y, Axis::Z, -1};
        case Axis::Y: return {Axis::X, Axis::Z, 1};
        case Axis::Z: return {Axis::X, Axis::Y, 1};
    }
    return {Axis::X, Axis::Z, 1};
}

bool inWindow(Vec3 p, const SectionCut& c, const Frame& f) {
    return coord(p, f.h) >= lo(c.window, f.h) && coord(p, f.h) <= hi(c.window, f.h) &&
           coord(p, f.v) >= lo(c.window, f.v) && coord(p, f.v) <= hi(c.window, f.v);
}

// Points where a bar's segments cross the cut plane (strictly).
std::vector<Vec3> crossings(const Bar& b, const SectionCut& c) {
    std::vector<Vec3> out;
    for (size_t i = 0; i + 1 < b.path.size(); ++i) {
        const Vec3 p = b.path[i], q = b.path[i + 1];
        const double a = c.level(p) - c.at, d = c.level(q) - c.at;
        if (a * d >= 0) continue;
        const double t = a / (a - d);
        out.push_back({p.x + t * (q.x - p.x), p.y + t * (q.y - p.y), p.z + t * (q.z - p.z)});
    }
    return out;
}

}  // namespace

double SectionCut::level(Vec3 p) const {
    if (!datum || normal != Axis::Z) return coord(p, normal);
    const Plane& d = *datum;
    return p.z - (d.offset - d.normal.x * p.x - d.normal.y * p.y) / d.normal.z;
}

Plane SectionCut::planeAt(double lv) const {
    if (!datum || normal != Axis::Z) return BreakPlane{normal, lv}.plane();
    // z = datumZ(x, y) + lv: same normal, offset shifted by normal.z x lv.
    return {datum->normal, datum->offset + datum->normal.z * lv};
}

SectionContent sectionContent(const DetailingRun& run, const SectionCut& cut) {
    constexpr double kTol = 1.0;
    const Frame f = frameOf(cut);
    SectionContent out;
    std::map<std::pair<std::string, std::string>, std::pair<double, const Bar*>> nearest;
    for (const auto& b : run.bars) {
        if (b.path.size() < 2) continue;
        const auto xs = crossings(b, cut);
        if (std::any_of(xs.begin(), xs.end(), [&](Vec3 p) { return inWindow(p, cut, f); })) {
            out.crossing.push_back(&b);
            continue;
        }
        if (!cut.onlyMember.empty() && b.memberId != cut.onlyMember) continue;
        const bool inSlice = std::all_of(b.path.begin(), b.path.end(), [&](Vec3 p) {
            const double n = cut.level(p);
            return n >= cut.sliceMin() - kTol && n <= cut.sliceMax() + kTol;
        });
        if (!inSlice || std::none_of(b.path.begin(), b.path.end(), [&](Vec3 p) { return inWindow(p, cut, f); }))
            continue;
        if (!cut.nearestPerMark) {
            out.projected.push_back(&b);
            continue;
        }
        double mean = 0;
        for (const auto& p : b.path) mean += cut.level(p);
        const double dist = std::abs(mean / static_cast<double>(b.path.size()) - cut.at);
        auto& best = nearest[{b.memberId, b.mark}];
        if (!best.second || dist < best.first) best = {dist, &b};
    }
    for (const auto& [key, best] : nearest) out.projected.push_back(best.second);
    return out;
}

void writeSectionSvg(std::ostream& os, const DetailingRun& run, const SectionCut& cut,
                     const PresentationSettings& presentation, const ViewContext& view) {
    const Frame f = frameOf(cut);
    const auto content = sectionContent(run, cut);

    // Window in drawing coordinates (h may be mirrored).
    const double ha = f.hSign * lo(cut.window, f.h), hb = f.hSign * hi(cut.window, f.h);
    const double h0 = std::min(ha, hb), h1 = std::max(ha, hb);
    const double v0 = lo(cut.window, f.v), v1 = hi(cut.window, f.v);
    const double scale = std::min({700.0 / (h1 - h0), 500.0 / (v1 - v0), 0.4});
    constexpr double kMargin = 40;
    auto px = [&](double h) { return kMargin + (h - h0) * scale; };
    auto py = [&](double v) { return kMargin + (v1 - v) * scale; };
    const double width = px(h1) + 300;
    const double height = std::max(py(v0) + kMargin, 60.0 + 22.0 * static_cast<double>(run.pours.size()));

    os << "<svg xmlns='http://www.w3.org/2000/svg' width='" << width << "' height='" << height
       << "' data-scale='" << scale << "' font-family='Segoe UI, Arial, sans-serif' font-size='12'>\n"
       << "<rect width='100%' height='100%' fill='white'/>\n"
       << "<text x='" << kMargin << "' y='24' font-size='15' font-weight='600'>" << cut.title << "</text>\n";

    // Pours cut by the plane. Looking down, pours at the slice's mid level (a top mat plan cuts
    // above the concrete).
    const double outlineAt = cut.lookDown ? (cut.sliceMin() + cut.sliceMax()) / 2 : cut.at;
    for (const auto& p : run.pours)
        for (const auto& piece : p.solid.pieces()) {
            const Box3& b = piece.bounds();
            if (!cut.datum && (outlineAt < lo(b, cut.normal) || outlineAt > hi(b, cut.normal))) continue;
            if (!piece.isBox() || cut.datum) {
                const char* colour = detail::pourColour(p.sequence);
                os << "<polygon points='";
                for (const auto& q : piece.section(cut.planeAt(outlineAt))) {
                    const auto [qh, qv] = f.map(q);
                    os << px(qh) << "," << py(qv) << " ";
                }
                os << "' fill='" << colour << "' fill-opacity='0.18' stroke='" << colour << "' stroke-dasharray='5,3'/>\n";
                continue;
            }
            const double ba = f.hSign * lo(b, f.h), bb = f.hSign * hi(b, f.h);
            const double a = std::max(std::min(ba, bb), h0), c = std::min(std::max(ba, bb), h1);
            const double l = std::max(lo(b, f.v), v0), u = std::min(hi(b, f.v), v1);
            if (c <= a || u <= l) continue;
            const char* colour = detail::pourColour(p.sequence);
            os << "<rect x='" << px(a) << "' y='" << py(u) << "' width='" << (c - a) * scale << "' height='"
               << (u - l) * scale << "' fill='" << colour << "' fill-opacity='0.18' stroke='" << colour
               << "' stroke-dasharray='5,3'/>\n";
        }

    std::map<std::string, int> seqOf;
    for (const auto& p : run.pours) seqOf[p.id] = p.sequence;

    std::vector<detail::PaintedBar> painted;
    for (const auto* b : content.projected) painted.push_back({b, detail::pourColour(seqOf[b->hostPourId]), 1.0, 0});
    const detail::Projector project = [&](Vec3 p) {
        const auto [h, v] = f.map(p);
        return std::pair{px(h), py(v)};
    };
    detail::paintBars(os, painted, project, scale,
                      [&](const Bar& b) { return resolveStyle(presentation, view, b.memberId); });

    for (const auto* b : content.crossing)
        for (const Vec3 p : crossings(*b, cut)) {
            if (!inWindow(p, cut, f)) continue;
            const auto [h, v] = f.map(p);
            os << "<circle class='cut' cx='" << px(h) << "' cy='" << py(v) << "' r='"
               << std::max(1.5, b->dia / 2.0 * scale) << "' fill='" << detail::pourColour(seqOf[b->hostPourId])
               << "'><title>" << b->mark << " (" << b->id << ") host " << b->hostPourId << "</title></circle>\n";
        }

    // Issues on the bars shown, where they lie in the slice (dots count as drawn).
    std::vector<detail::PaintedBar> shown = painted;
    for (const auto* b : content.crossing) shown.push_back({b, "", 1.0, 0});
    detail::paintIssueMarkers(os, run.issues, shown, project, [&](Vec3 p) {
        const double n = cut.level(p);
        return n >= cut.sliceMin() - 50 && n <= cut.sliceMax() + 50 && inWindow(p, cut, f);
    });

    std::vector<const Bar*> legendBars = content.crossing;
    legendBars.insert(legendBars.end(), content.projected.begin(), content.projected.end());
    detail::writePourLegend(os, run.pours, legendBars, px(h1) + 20);
    os << "</svg>\n";
}

}  // namespace rcd::io
