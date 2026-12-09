#include "rcd/io/pour_view_svg.hpp"

#include <algorithm>
#include <cctype>
#include <ostream>
#include <set>
#include <stdexcept>

#include "bar_painter.hpp"
#include "rcd/hosting/pour_relations.hpp"

namespace rcd::io {
namespace {

const char* kFocus = "#4C78A8";
const char* kContext = "#8C8C8C";
const char* kCastIn = "#B22222";

struct View {
    double x0, x1, z0, z1, scale, margin;
    double px(double x) const { return margin + (x - x0) * scale; }
    double pz(double z) const { return margin + 30 + (z1 - z) * scale; }
};

// Outline of a piece seen along Y: convex hull of its vertices in XZ (monotone chain).
std::vector<Vec3> outlineXZ(const Piece& piece) {
    auto pts = piece.vertices();
    std::sort(pts.begin(), pts.end(), [](Vec3 a, Vec3 b) { return a.x != b.x ? a.x < b.x : a.z < b.z; });
    auto turn = [](Vec3 o, Vec3 a, Vec3 b) { return (a.x - o.x) * (b.z - o.z) - (a.z - o.z) * (b.x - o.x); };
    std::vector<Vec3> hull;
    for (int pass = 0; pass < 2; ++pass) {
        const std::size_t start = hull.size();
        for (const auto& p : pts) {
            while (hull.size() >= start + 2 && turn(hull[hull.size() - 2], hull.back(), p) <= 1e-9) hull.pop_back();
            hull.push_back(p);
        }
        hull.pop_back();
        std::reverse(pts.begin(), pts.end());
    }
    return hull;
}

}  // namespace

void writePourViewSvg(std::ostream& os, const DetailingRun& run, const std::string& focusPourId,
                      const PourViewOptions& opt, const PresentationSettings& presentation, ViewContext view) {
    if (view.viewId.empty()) view.viewId = "pour:" + focusPourId;
    const auto focus = std::find_if(run.pours.begin(), run.pours.end(),
                                    [&](const Pour& p) { return p.id == focusPourId; });
    if (focus == run.pours.end()) throw std::invalid_argument("Unknown pour: " + focusPourId);

    const auto inter = hosting::interactions(focusPourId, run.pours, run.bars);
    std::set<std::string> context;
    for (const auto& pi : inter) context.insert(pi.pourId);

    const Box3 fb = focus->solid.bounds();
    double x0 = fb.min.x - opt.marginX, x1 = fb.max.x + opt.marginX;
    if (x1 - x0 > 12000) {  // keep long slabs readable: centre on the pour
        const double c = (x0 + x1) / 2;
        x0 = c - 6000;
        x1 = c + 6000;
    }
    const double z0 = fb.min.z - opt.marginBelow, z1 = fb.max.z + opt.marginAbove;
    const double scale = 640.0 / std::max(x1 - x0, z1 - z0);
    const View v{x0, x1, z0, z1, scale, 30};
    const double w = v.px(x1) + 280, h = v.pz(z0) + v.margin;

    // Clip id unique per view, so several views can sit on one sheet.
    std::string clipId = "clip-" + view.viewId;
    std::replace_if(clipId.begin(), clipId.end(), [](char c) { return !std::isalnum(static_cast<unsigned char>(c)) && c != '-'; }, '-');
    os << "<svg xmlns='http://www.w3.org/2000/svg' width='" << w << "' height='" << h
       << "' data-scale='" << scale << "' font-family='Segoe UI, Arial, sans-serif' font-size='12'>\n"
       << "<rect width='100%' height='100%' fill='white'/>\n"
       << "<defs><clipPath id='" << clipId << "'><rect x='" << v.px(x0) << "' y='" << v.pz(z1) << "' width='"
       << (x1 - x0) * scale << "' height='" << (z1 - z0) * scale << "'/></clipPath></defs>\n"
       << "<text x='" << v.margin << "' y='24' font-size='15' font-weight='600'>Pour " << focus->sequence << ": "
       << focus->name << "</text>\n<g clip-path='url(#" << clipId << ")'>\n";

    auto drawPour = [&](const Pour& p, bool isFocus) {
        for (const auto& piece : p.solid.pieces()) {
            const Box3& b = piece.bounds();
            if (!piece.isBox()) {
                // Elevation looking along +Y: the piece's outline is its vertices' hull in XZ.
                os << "<polygon points='";
                for (const auto& q : outlineXZ(piece)) os << v.px(q.x) << "," << v.pz(q.z) << " ";
                os << "' fill='" << (isFocus ? kFocus : kContext) << "' fill-opacity='" << (isFocus ? 0.18 : 0.07)
                   << "' stroke='" << (isFocus ? kFocus : kContext) << "' stroke-width='" << (isFocus ? 1.5 : 1)
                   << "' stroke-opacity='" << (isFocus ? 1.0 : opt.contextOpacity) << "'"
                   << (isFocus ? "" : " stroke-dasharray='6,4'") << "/>\n";
                continue;
            }
            os << "<rect x='" << v.px(b.min.x) << "' y='" << v.pz(b.max.z) << "' width='"
               << (b.max.x - b.min.x) * scale << "' height='" << (b.max.z - b.min.z) * scale << "' fill='"
               << (isFocus ? kFocus : kContext) << "' fill-opacity='" << (isFocus ? 0.18 : 0.07) << "' stroke='"
               << (isFocus ? kFocus : kContext) << "' stroke-width='" << (isFocus ? 1.5 : 1)
               << "' stroke-opacity='" << (isFocus ? 1.0 : opt.contextOpacity) << "'"
               << (isFocus ? "" : " stroke-dasharray='6,4'") << "/>\n";
        }
    };
    for (const auto& p : run.pours)
        if (context.count(p.id)) drawPour(p, false);
    drawPour(*focus, true);

    std::vector<detail::PaintedBar> painted;
    for (const auto& b : run.bars) {
        const bool isFocus = b.hostPourId == focusPourId;
        if (!isFocus && !context.count(b.hostPourId)) continue;
        painted.push_back({&b, isFocus ? kFocus : kContext, isFocus ? 1.0 : opt.contextOpacity, 0});
    }
    const detail::Projector project = [&](Vec3 p) { return std::pair{v.px(p.x), v.pz(p.z)}; };
    detail::paintBars(os, painted, project, scale,
                      [&](const Bar& b) { return resolveStyle(presentation, view, b.memberId); });
    detail::paintIssueMarkers(os, run.issues, painted, project);

    for (const auto& c : run.castIns) {
        const bool isFocus = c.pourId == focusPourId;
        if (!isFocus && !context.count(c.pourId)) continue;
        const auto& e = c.envelope;
        os << "<rect x='" << v.px(e.min.x) << "' y='" << v.pz(e.max.z) << "' width='"
           << std::max(2.0, (e.max.x - e.min.x) * scale) << "' height='" << std::max(2.0, (e.max.z - e.min.z) * scale)
           << "' fill='" << kCastIn << "' fill-opacity='" << (isFocus ? 0.6 : 0.15) << "'><title>"
           << toString(c.type) << " " << c.id << "</title></rect>\n";
    }
    os << "</g>\n";

    // Legend.
    const double lx = v.px(x1) + 20;
    double ly = 60;
    auto swatch = [&](const char* colour, double opacity, const std::string& text, bool bold) {
        os << "<rect x='" << lx << "' y='" << ly << "' width='14' height='14' fill='" << colour << "' fill-opacity='"
           << opacity << "'/>\n<text x='" << lx + 20 << "' y='" << ly + 11 << "'"
           << (bold ? " font-weight='600'" : "") << ">" << text << "</text>\n";
        ly += 22;
    };
    swatch(kFocus, 1.0, focus->name + " (this pour)", true);
    for (const auto& pi : inter) {
        const auto p = std::find_if(run.pours.begin(), run.pours.end(), [&](const Pour& q) { return q.id == pi.pourId; });
        std::string text = std::to_string(p->sequence) + ". " + p->name;
        if (pi.barsOut) text += ", " + std::to_string(pi.barsOut) + " bars out";
        if (pi.barsIn) text += ", " + std::to_string(pi.barsIn) + " bars in";
        swatch(kContext, opt.contextOpacity, text, false);
    }
    if (std::any_of(run.castIns.begin(), run.castIns.end(), [&](const CastInItem& c) {
            return c.pourId == focusPourId || context.count(c.pourId);
        }))
        swatch(kCastIn, 0.6, "Cast-in items", false);
    os << "</svg>\n";
}

}  // namespace rcd::io
