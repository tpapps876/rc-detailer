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

// What other members do to this column at its junctions.
struct ColumnContext {
    // A slab flush with the column top. The top lift stops under its top mat and bobs
    // (outwards where the slab extends far enough, else inwards) to anchor (headBobLeg).
    std::optional<SlabTopMat> head;
    // z bands taken by other members' bars through the column (beam layers, slab mats).
    // Links falling in a band move down just below it.
    std::vector<Span> keepOut;
};

ColumnContext columnContext(const ColumnInput& column, const std::vector<ColumnInput>& columns,
                            const std::vector<BeamInput>& beams, const std::vector<SlabInput>& slabs,
                            const std::vector<ConcreteElement>& elements);

ColumnDetail detailColumn(const Column& col, const ColumnDesign& design,
                          const std::vector<Pour>& pours, const DetailingStandard& std,
                          const ColumnContext& ctx = {});


// Checks every lap in the column's vertical bars is at least lapLength long.
std::vector<Issue> checkLaps(const std::vector<Bar>& bars, double lapLength);

}  // namespace rcd::detailing
