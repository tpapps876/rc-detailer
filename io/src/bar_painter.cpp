#include "bar_painter.hpp"

#include <algorithm>
#include <map>
#include <ostream>
#include <tuple>

namespace rcd::io::detail {

const char* pourColour(int sequence) {
    static const char* palette[] = {"#4C78A8", "#F58518", "#54A24B", "#E45756",
                                    "#72B7B2", "#B279A2", "#EECA3B", "#9D755D"};
    return palette[(std::max(sequence, 1) - 1) % 8];
}
namespace {

void polyline(std::ostream& os, const PaintedBar& pb, const Projector& project, double width) {
    os << "<polyline fill='none' stroke='" << pb.colour << "' stroke-opacity='" << pb.opacity << "' stroke-width='"
       << width << "' points='";
    for (auto p : pb.bar->path) {
        p.x += pb.dx;
        const auto [x, y] = project(p);
        os << x << ',' << y << ' ';
    }
    os << "'><title>" << pb.bar->mark << " (" << pb.bar->id << ") host " << pb.bar->hostPourId
       << "</title></polyline>\n";
}

Vec3 midpoint(const Bar& b) {
    Vec3 lo = b.path.front(), hi = b.path.front();
    for (const auto& p : b.path) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
    return (lo + hi) * 0.5;
}

}  // namespace

void paintBars(std::ostream& os, const std::vector<PaintedBar>& bars, const Projector& project, double scale,
               const StyleOf& styleOf) {
    using SetKey = std::tuple<std::string, std::string, std::string>;  // member, mark, pour
    std::map<SetKey, std::vector<const PaintedBar*>> typicalSets;

    for (const auto& pb : bars) {
        switch (styleOf(*pb.bar)) {
            case PresentationStyle::AllBars:
                polyline(os, pb, project, std::max(1.2, pb.bar->dia * scale));
                break;
            case PresentationStyle::SingleLine:
                polyline(os, pb, project, 0.8);
                break;
            case PresentationStyle::Typical:
                typicalSets[{pb.bar->memberId, pb.bar->mark, pb.bar->hostPourId}].push_back(&pb);
                break;
        }
    }

    for (auto& [key, set] : typicalSets) {
        // Order the set along the screen so the representative bar is at one end.
        std::sort(set.begin(), set.end(), [&](const PaintedBar* a, const PaintedBar* b) {
            const auto pa = project(midpoint(*a->bar)), pb = project(midpoint(*b->bar));
            return std::tie(pa.first, pa.second) < std::tie(pb.first, pb.second);
        });
        const PaintedBar& rep = *set.front();
        polyline(os, rep, project, std::max(1.2, rep.bar->dia * scale));
        int n = 0;
        for (const auto* pb : set) n += pb->bar->count;
        if (set.size() < 2) continue;
        const auto [x0, y0] = project(midpoint(*set.front()->bar));
        const auto [x1, y1] = project(midpoint(*set.back()->bar));
        os << "<g stroke='" << rep.colour << "' stroke-opacity='" << rep.opacity << "' stroke-width='0.8'>"
           << "<line x1='" << x0 << "' y1='" << y0 << "' x2='" << x1 << "' y2='" << y1 << "'/>"
           << "<circle cx='" << x0 << "' cy='" << y0 << "' r='2' fill='" << rep.colour << "'/>"
           << "<circle cx='" << x1 << "' cy='" << y1 << "' r='2' fill='" << rep.colour << "'/></g>\n"
           << "<text x='" << (x0 + x1) / 2 + 4 << "' y='" << (y0 + y1) / 2 - 4 << "' font-size='10' fill='"
           << rep.colour << "' fill-opacity='" << rep.opacity << "'>" << n << " x " << rep.bar->mark << "</text>\n";
    }
}

}  // namespace rcd::io::detail
