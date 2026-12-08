#include "rcd/io/svg_elevation.hpp"

#include <algorithm>
#include <iterator>
#include <cmath>
#include <map>
#include <ostream>
#include <set>

namespace rcd::io {
namespace {

const char* kPalette[] = {"#4C78A8", "#F58518", "#54A24B", "#E45756",
                          "#72B7B2", "#B279A2", "#EECA3B", "#9D755D"};

const char* colourFor(int sequence) { return kPalette[(std::max(sequence, 1) - 1) % 8]; }

struct View {
    double x0, x1, z0, z1, scale, margin;
    double px(double x) const { return margin + (x - x0) * scale; }
    double pz(double z) const { return margin + (z1 - z) * scale; }
};

}  // namespace

void writeColumnElevationSvg(std::ostream& os, const DetailingRun& run, const Column& col) {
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
       << "' font-family='Segoe UI, Arial, sans-serif' font-size='12'>\n"
       << "<rect width='100%' height='100%' fill='white'/>\n"
       << "<text x='" << v.margin << "' y='24' font-size='15' font-weight='600'>Column " << col.id
       << " elevation: bars coloured by host pour</text>\n";

    // Pours (section at the column's y).
    for (const auto& p : run.pours)
        for (const auto& b : p.solid.boxes()) {
            if (col.y < b.min.y || col.y > b.max.y) continue;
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

    for (const auto* b : bars) {
        const char* c = colourFor(seqOf[b->hostPourId]);
        if (b->role == BarRole::Link) {
            os << "<line x1='" << v.px(b->path[0].x) << "' y1='" << v.pz(b->path[0].z) << "' x2='"
               << v.px(b->path[1].x) << "' y2='" << v.pz(b->path[1].z) << "' stroke='" << c
               << "' stroke-width='1.2'/>\n";
            continue;
        }
        if (std::abs(b->path.back().y - frontY) > 1) continue;
        const double inward = b->path.back().x < col.x ? 1.0 : -1.0;
        const double off = (liftIndex(b) % 2 == 1 ? 1.3 * b->dia : 0.0) * inward;
        os << "<polyline fill='none' stroke='" << c << "' stroke-width='"
           << std::max(1.5, b->dia * v.scale) << "' points='";
        for (const auto& p : b->path) os << v.px(p.x + off) << ',' << v.pz(p.z) << ' ';
        os << "'><title>" << b->mark << " (" << b->id << ") host " << b->hostPourId << "</title></polyline>\n";
    }

    // Legend.
    double ly = 60;
    const double lx = v.px(v.x1) + 20;
    os << "<text x='" << lx << "' y='" << ly - 14 << "' font-weight='600'>Pours (casting order)</text>\n";
    for (const auto& p : run.pours) {
        const auto n = std::count_if(bars.begin(), bars.end(),
                                     [&](const Bar* b) { return b->hostPourId == p.id; });
        os << "<rect x='" << lx << "' y='" << ly << "' width='14' height='14' fill='" << colourFor(p.sequence)
           << "'/>\n<text x='" << lx + 20 << "' y='" << ly + 11 << "'>" << p.sequence << ". " << p.name << " ("
           << n << (n == 1 ? " bar" : " bars") << ")</text>\n";
        ly += 22;
    }
    os << "</svg>\n";
}

}  // namespace rcd::io
