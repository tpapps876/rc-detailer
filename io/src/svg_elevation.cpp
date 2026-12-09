#include "rcd/io/svg_elevation.hpp"

#include "bar_painter.hpp"

#include <algorithm>
#include <iterator>
#include <cmath>
#include <map>
#include <ostream>
#include <set>
#include <stdexcept>

namespace rcd::io {
namespace {

const char* colourFor(int sequence) { return detail::pourColour(sequence); }

struct View {
    double x0, x1, z0, z1, scale, margin;
    double px(double x) const { return margin + (x - x0) * scale; }
    double pz(double z) const { return margin + (z1 - z) * scale; }
};

}  // namespace

void writeColumnElevationSvg(std::ostream& os, const DetailingRun& run, const Column& col,
                             const PresentationSettings& presentation, ViewContext view) {
    if (view.viewId.empty()) view.viewId = "elevation:" + col.id;
    std::vector<const Bar*> bars;
    for (const auto& b : run.bars)
        if (b.memberId == col.id) bars.push_back(&b);

    double zMin = col.zBase;
    for (const auto* b : bars)
        for (const auto& p : b->path) zMin = std::min(zMin, p.z);

    View v{col.x - 1500, col.x + 1500, zMin - 300, col.zTop + 300, 0.11, 40};
    const double w = v.px(v.x1) + 300, h = v.pz(v.z0) + v.margin;

    std::map<std::string, int> seqOf;
    for (const auto& p : run.pours) seqOf[p.id] = p.sequence;

    os << "<svg xmlns='http://www.w3.org/2000/svg' width='" << w << "' height='" << h
       << "' data-scale='" << v.scale << "' font-family='Segoe UI, Arial, sans-serif' font-size='12'>\n"
       << "<rect width='100%' height='100%' fill='white'/>\n"
       << "<text x='" << v.margin << "' y='24' font-size='15' font-weight='600'>Column " << col.id
       << " elevation: bars coloured by host pour</text>\n";

    // Pours (section at the column's y).
    for (const auto& p : run.pours)
        for (const auto& piece : p.solid.pieces()) {
            const Box3& b = piece.bounds();
            if (col.y < b.min.y || col.y > b.max.y) continue;
            if (!piece.isBox()) {
                os << "<polygon points='";
                for (const auto& q : piece.section({{0, 1, 0}, col.y})) os << v.px(q.x) << "," << v.pz(q.z) << " ";
                os << "' fill='" << colourFor(p.sequence) << "' fill-opacity='0.18' stroke='" << colourFor(p.sequence)
                   << "' stroke-dasharray='5,3'/>\n";
                continue;
            }
            const double x0 = std::max(b.min.x, v.x0), x1 = std::min(b.max.x, v.x1);
            if (x1 <= x0) continue;
            os << "<rect x='" << v.px(x0) << "' y='" << v.pz(b.max.z) << "' width='" << (x1 - x0) * v.scale
               << "' height='" << (b.max.z - b.min.z) * v.scale << "' fill='" << colourFor(p.sequence)
               << "' fill-opacity='0.18' stroke='" << colourFor(p.sequence)
               << "' stroke-dasharray='5,3'/>\n";
        }

    // Front row of vertical bars (lowest y), lifts offset alternately so laps show.
    double frontY = 1e18;
    for (const auto* b : bars)
        if (b->role != BarRole::Link) frontY = std::min(frontY, b->path.back().y);
    std::set<long> liftStarts;
    for (const auto* b : bars)
        if (b->role != BarRole::Link) liftStarts.insert(std::lround(b->path.front().z));
    auto liftIndex = [&](const Bar* b) {
        return std::distance(liftStarts.begin(), liftStarts.find(std::lround(b->path.front().z)));
    };

    std::vector<detail::PaintedBar> painted;
    for (const auto* b : bars) {
        const char* c = colourFor(seqOf[b->hostPourId]);
        if (b->role == BarRole::Link) {
            painted.push_back({b, c, 1.0, 0});
            continue;
        }
        if (std::abs(b->path.back().y - frontY) > 1) continue;  // front row only
        const double inward = b->path[longestVerticalSegment(b->path)].x < col.x ? 1.0 : -1.0;
        painted.push_back({b, c, 1.0, (liftIndex(b) % 2 == 1 ? 1.3 * b->dia : 0.0) * inward});
    }
    const detail::Projector project = [&](Vec3 p) { return std::pair{v.px(p.x), v.pz(p.z)}; };
    detail::paintBars(os, painted, project, v.scale,
                      [&](const Bar& b) { return resolveStyle(presentation, view, b.memberId); });
    detail::paintIssueMarkers(os, run.issues, painted, project);

    detail::writePourLegend(os, run.pours, bars, v.px(v.x1) + 20);
    os << "</svg>\n";
}

void writeMemberElevationSvg(std::ostream& os, const DetailingRun& run, const Model& model,
                             const std::string& memberId, const PresentationSettings& presentation,
                             ViewContext view, bool farFace) {
    if (view.viewId.empty()) view.viewId = "elevation:" + memberId + (farFace ? ":far" : "");
    std::string elementId, kind;
    for (const auto& b : model.beams)
        if (b.id == memberId) {
            elementId = b.elementId;
            kind = "Beam";
        }
    for (const auto& w : model.walls)
        if (w.id == memberId) {
            elementId = w.elementId;
            kind = "Wall";
        }
    const auto el = std::find_if(run.elements.begin(), run.elements.end(),
                                 [&](const ConcreteElement& e) { return e.id == elementId; });
    if (kind.empty() || el == run.elements.end())
        throw std::invalid_argument("Not a beam or wall member: " + memberId);

    // Frame: u along the member's length (to the viewer's right), v across (the viewing
    // direction), z up. Near face: viewer on the low-v side looking +v, so right is +x when
    // looking +y and -y when looking +x. Far face: viewer on the high side, mirrored.
    const Box3& box = el->box;
    const bool alongX = (box.max.x - box.min.x) >= (box.max.y - box.min.y);
    const double sense = (alongX ? 1.0 : -1.0) * (farFace ? -1.0 : 1.0);
    auto along = [&](Vec3 p) { return alongX ? p.x : p.y; };
    auto u = [&](Vec3 p) { return sense * along(p); };
    auto vOf = [&](Vec3 p) { return alongX ? p.y : p.x; };
    // u range of a box (sense may flip it).
    auto uRange = [&](const Box3& b) {
        const double a = sense * along(b.min), c = sense * along(b.max);
        return std::pair{std::min(a, c), std::max(a, c)};
    };
    const auto [u0, u1] = uRange(box);
    const double vMid = alongX ? (box.min.y + box.max.y) / 2 : (box.min.x + box.max.x) / 2;

    std::vector<const Bar*> bars;
    for (const auto& b : run.bars) {
        if (b.memberId != memberId || b.path.size() < 2) continue;
        // Walls: the face looked at only (near: lower-v side of the centreline; far: higher).
        if (kind == "Wall" && (vOf(b.path[longestVerticalSegment(b.path)]) > vMid) != farFace) continue;
        bars.push_back(&b);
    }
    double zMin = box.min.z, zMax = box.max.z, uMin = u0, uMax = u1;
    for (const auto* b : bars)
        for (const auto& p : b->path) {
            zMin = std::min(zMin, p.z);
            zMax = std::max(zMax, p.z);
            uMin = std::min(uMin, u(p));
            uMax = std::max(uMax, u(p));
        }
    const double x0 = uMin - 500, x1 = uMax + 500, z0 = zMin - 300, z1 = zMax + 300;
    const double scale = std::min(900.0 / (x1 - x0), 600.0 / (z1 - z0));
    const View v{x0, x1, z0, z1, scale, 40};
    const double w = v.px(x1) + 300, h = std::max(v.pz(z0) + v.margin, 60.0 + 22.0 * static_cast<double>(run.pours.size()));

    os << "<svg xmlns='http://www.w3.org/2000/svg' width='" << w << "' height='" << h
       << "' data-scale='" << v.scale << "' font-family='Segoe UI, Arial, sans-serif' font-size='12'>\n"
       << "<rect width='100%' height='100%' fill='white'/>\n"
       << "<text x='" << v.margin << "' y='24' font-size='15' font-weight='600'>" << kind << " " << memberId
       << (kind == "Wall" ? (farFace ? " far face" : " near face") : "")
       << " elevation: bars coloured by host pour</text>\n";

    // Pours cut at the member's centreline.
    for (const auto& p : run.pours)
        for (const auto& piece : p.solid.pieces()) {
            const Box3& b = piece.bounds();
            const double bv0 = alongX ? b.min.y : b.min.x, bv1 = alongX ? b.max.y : b.max.x;
            if (vMid < bv0 || vMid > bv1) continue;
            if (!piece.isBox()) {
                const Plane at = alongX ? Plane{{0, 1, 0}, vMid} : Plane{{1, 0, 0}, vMid};
                os << "<polygon points='";
                for (const auto& q : piece.section(at)) os << v.px(u(q)) << "," << v.pz(q.z) << " ";
                os << "' fill='" << colourFor(p.sequence) << "' fill-opacity='0.18' stroke='" << colourFor(p.sequence)
                   << "' stroke-dasharray='5,3'/>\n";
                continue;
            }
            const auto [bu0, bu1] = uRange(b);
            const double a = std::max(bu0, x0), c = std::min(bu1, x1);
            const double lo = std::max(b.min.z, z0), hi = std::min(b.max.z, z1);
            if (c <= a || hi <= lo) continue;
            os << "<rect x='" << v.px(a) << "' y='" << v.pz(hi) << "' width='" << (c - a) * scale << "' height='"
               << (hi - lo) * scale << "' fill='" << colourFor(p.sequence) << "' fill-opacity='0.18' stroke='"
               << colourFor(p.sequence) << "' stroke-dasharray='5,3'/>\n";
        }

    std::map<std::string, int> seqOf;
    for (const auto& p : run.pours) seqOf[p.id] = p.sequence;
    std::vector<detail::PaintedBar> painted;
    for (const auto* b : bars) painted.push_back({b, colourFor(seqOf[b->hostPourId]), 1.0, 0});
    const detail::Projector project = [&](Vec3 p) { return std::pair{v.px(u(p)), v.pz(p.z)}; };
    detail::paintBars(os, painted, project, scale,
                      [&](const Bar& b) { return resolveStyle(presentation, view, b.memberId); });
    detail::paintIssueMarkers(os, run.issues, painted, project);

    detail::writePourLegend(os, run.pours, bars, v.px(x1) + 20);
    os << "</svg>\n";
}

}  // namespace rcd::io
