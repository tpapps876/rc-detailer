#pragma once
// Vertical bars (columns, walls): where they splice and what they start from.
// Splice levels come from the POURS, not the elements.
#include <vector>

#include "rcd/model.hpp"

namespace rcd::detailing {

// Foundation and horizontal pours support vertical lifts; vertical pours do not.
bool isSupportPour(const Pour& p);

// The support pour whose top is at zBase under (x, y), e.g. the base under a column: starters go in it.
const Pour* supportPourBelow(double x, double y, double zBase, const std::vector<Pour>& pours);

// zBase, plus the top of every support pour at (x, y) strictly between zBase and zTop where that
// pour really casts the concrete there (a slab poured AFTER the lift round it is not a splice).
std::vector<double> spliceLevelsAt(double x, double y, double zBase, double zTop, const std::vector<Pour>& pours);

}  // namespace rcd::detailing
