#pragma once
// Column detailing rules. Generates bars from the column geometry, its design
// and the POURS around it. It never assigns hosts; hosting is a separate step.
#include <vector>

#include "rcd/detailing/junctions.hpp"
#include "rcd/model.hpp"

namespace rcd::detailing {

struct ColumnDetail {
    std::vector<Bar> bars;
    std::vector<Issue> issues;
    double lapLength = 0;               // l0 used (mm)
    std::vector<double> spliceLevels;   // z where a new lift of bars starts (mm)
};

// Levels where vertical bars are spliced: the column base, plus the top of every
// foundation/horizontal pour the column passes through. This comes from the pours,
// not from the column element, so editing pours moves the laps.
std::vector<double> spliceLevels(const Column& col, const std::vector<Pour>& pours);

// `head`: a slab flush with the column top. The top lift then stops under the slab's
// top mat and is bobbed inwards to give the anchorage (see headBobLeg).
ColumnDetail detailColumn(const Column& col, const ColumnDesign& design,
                          const std::vector<Pour>& pours, const DetailingStandard& std,
                          const std::optional<SlabTopMat>& head = std::nullopt);

// Horizontal leg (BS 8666 dim B, before rounding) of a bar bobbed at the top of a column into a slab.
// EC2 8.4.4(2) / Table 8.2: a bend gives lb,eq = alpha1 * lb,rqd with alpha1 = 0.7 (cd > 3 dia),
// lb,rqd at fyd (EC2 8.4.3). The leg makes up what the vertical embedment `embed` (from the
// slab soffit) does not provide, and is at least bend radius + dia + 5 dia (EC2 8.4.1, Fig. 8.1).
double headBobLeg(int dia, int fck, int fyk, double embed, bool goodBond);

// Checks every lap in the column's vertical bars is at least lapLength long.
std::vector<Issue> checkLaps(const std::vector<Bar>& bars, double lapLength);

}  // namespace rcd::detailing
