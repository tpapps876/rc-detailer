#pragma once
// Internal to rcd_io: draws bars into an SVG in the resolved presentation style.
#include <functional>
#include <iosfwd>
#include <string>
#include <utility>
#include <vector>

#include "rcd/io/presentation.hpp"
#include "rcd/model.hpp"

namespace rcd::io::detail {

struct PaintedBar {
    const Bar* bar;
    std::string colour;
    double opacity = 1.0;
    double dx = 0;  // drawing offset along x (mm), e.g. to separate lapped bars
};

// Colour of a pour by casting sequence (shared by the elevations so colours match).
const char* pourColour(int sequence);

// Legend at x = lx: every pour in casting order with the number of the given bars it hosts.
void writePourLegend(std::ostream& os, const std::vector<Pour>& pours, const std::vector<const Bar*>& bars,
                     double lx);

using Projector = std::function<std::pair<double, double>(Vec3)>;  // model mm -> SVG px
using StyleOf = std::function<PresentationStyle(const Bar&)>;

// AllBars: true thickness. SingleLine: hairline. Typical: one bar per set (member, mark, pour)
// plus a range line through the set labelled "n x mark".
void paintBars(std::ostream& os, const std::vector<PaintedBar>& bars, const Projector& project, double scale,
               const StyleOf& styleOf);

// Red rings marking located issues (clashes, cover; warnings and errors) that involve a bar
// drawn in this view, with the message as a tooltip. `visible` can drop locations the view does
// not show (e.g. away from a section's cut). Returns the number of markers drawn.
using VisibleAt = std::function<bool(Vec3)>;
int paintIssueMarkers(std::ostream& os, const std::vector<Issue>& issues, const std::vector<PaintedBar>& drawn,
                      const Projector& project, const VisibleAt& visible = {});

}  // namespace rcd::io::detail
