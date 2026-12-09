#include "bar_painter.hpp"

#include <algorithm>
#include <map>
#include <ostream>
#include <set>


namespace rcd::io::detail {

const char* pourColour(int sequence) {
    static const char* palette[] = {"#4C78A8", "#F58518", "#54A24B", "#E45756",
                                    "#72B7B2", "#B279A2", "#EECA3B", "#9D755D"};
    return palette[(std::max(sequence, 1) - 1) % 8];
}

void writePourLegend(std::ostream& os, const std::vector<Pour>& pours, const std::vector<const Bar*>& bars,
                     double lx) {
    double ly = 60;
    os << "<text x='" << lx << "' y='" << ly - 14 << "' font-weight='600'>Pours (casting order)</text>\n";
    for (const auto& p : pours) {
        const auto n = std::count_if(bars.begin(), bars.end(), [&](const Bar* b) { return b->hostPourId == p.id; });
        os << "<rect x='" << lx << "' y='" << ly << "' width='14' height='14' fill='" << pourColour(p.sequence)
           << "'/>\n<text x='" << lx + 20 << "' y='" << ly + 11 << "'>" << p.sequence << ". " << p.name << " ("
           << n << (n == 1 ? " bar" : " bars") << ")</text>\n";
        ly += 22;
    }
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


}  // namespace

void paintBars(std::ostream& os, const std::vector<PaintedBar>& bars, const Projector& project, double scale,
               const StyleOf& styleOf) {
    std::vector<const Bar*> typical, ranges;
    std::map<const Bar*, const PaintedBar*> paintedOf;
    for (const auto& pb : bars) {
        switch (styleOf(*pb.bar)) {
            case PresentationStyle::AllBars:
                polyline(os, pb, project, std::max(1.2, pb.bar->dia * scale));
                break;
            case PresentationStyle::SingleLine:
                polyline(os, pb, project, 0.8);
                break;
            case PresentationStyle::Typical:
                typical.push_back(pb.bar);
                paintedOf[pb.bar] = &pb;
                break;
            case PresentationStyle::BarRange:
                ranges.push_back(pb.bar);
                paintedOf[pb.bar] = &pb;
                break;
            case PresentationStyle::SectionOnly:
                break;  // only the section's cut dots show these bars
        }
    }

    // Typical: the representative in full, then the range. BarRange: the range only (a set of one
    // bar: a short tick at its midpoint), so the label always says what is there.
    auto sets = typicalSets(typical);
    const std::size_t nTypical = sets.size();
    for (auto& s : typicalSets(ranges)) sets.push_back(std::move(s));
    for (std::size_t i = 0; i < sets.size(); ++i) {
        const auto& set = sets[i];
        const PaintedBar& rep = *paintedOf[set.front()];
        const bool schematic = i >= nTypical;
        if (!schematic) polyline(os, rep, project, std::max(1.2, rep.bar->dia * scale));
        int n = 0;
        for (const auto* b : set) n += b->count;
        if (set.size() < 2 && !schematic) continue;
        auto [x0, y0] = project(barMidpoint(*set.front()));
        auto [x1, y1] = project(barMidpoint(*set.back()));
        if (set.size() < 2) {
            x0 -= 4;
            x1 += 4;
        }
        os << "<g stroke='" << rep.colour << "' stroke-opacity='" << rep.opacity << "' stroke-width='0.8'>"
           << "<line x1='" << x0 << "' y1='" << y0 << "' x2='" << x1 << "' y2='" << y1 << "'/>"
           << "<circle cx='" << x0 << "' cy='" << y0 << "' r='2' fill='" << rep.colour << "'/>"
           << "<circle cx='" << x1 << "' cy='" << y1 << "' r='2' fill='" << rep.colour << "'/></g>\n"
           << "<text x='" << (x0 + x1) / 2 + 4 << "' y='" << (y0 + y1) / 2 - 4 << "' font-size='10' fill='"
           << rep.colour << "' fill-opacity='" << rep.opacity << "'>" << n << " x " << rep.bar->mark << "</text>\n";
    }
}

int paintIssueMarkers(std::ostream& os, const std::vector<Issue>& issues, const std::vector<PaintedBar>& drawn,
                      const Projector& project, const VisibleAt& visible) {
    std::set<std::string> ids;
    for (const auto& pb : drawn) ids.insert(pb.bar->id);
    int n = 0;
    for (const auto& issue : issues) {
        if (!issue.at || issue.severity == Severity::Info) continue;
        if (std::none_of(issue.barIds.begin(), issue.barIds.end(), [&](const std::string& id) { return ids.count(id); }))
            continue;
        if (visible && !visible(*issue.at)) continue;
        const auto [x, y] = project(*issue.at);
        std::string tip;
        for (char c : issue.message) tip += c == '<' ? std::string("&lt;") : c == '&' ? std::string("&amp;") : std::string(1, c);
        os << "<circle class='issue' cx='" << x << "' cy='" << y << "' r='9' fill='none' stroke='#D62728' stroke-width='2'>"
           << "<title>" << tip << "</title></circle>\n";
        ++n;
    }
    return n;
}

}  // namespace rcd::io::detail
