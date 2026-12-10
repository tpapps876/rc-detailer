#pragma once
// Vertical bars (columns, walls): where they splice and what they start from.
// Splice levels come from the POURS, not the elements.
#include <vector>

#include "rcd/model.hpp"

namespace rcd::detailing {

// Foundation and horizontal pours support vertical lifts; vertical pours do not.
bool isSupportPour(const Pour& p);

// The support pour under a vertical member at (x, y), e.g. the base under a column: starters go in
// it. One whose top is at zBase; else one that casts the concrete just below zBase and rises above
// it (the member's foot cast with it: a kicker, or a base the member is modelled into).
const Pour* supportPourBelow(double x, double y, double zBase, const std::vector<Pour>& pours);

// Where the member's own bars start: zBase, raised to the top of any support pour that casts the
// member's foot (a kicker cast with the base or floor, a ground slab cast round it first), while
// below zTop.
double startLevel(double x, double y, double zBase, double zTop, const std::vector<Pour>& pours);

// startLevel, plus the top of every support pour at (x, y) strictly between it and zTop where that
// pour really casts the concrete there (a slab poured AFTER the lift round it is not a splice).
std::vector<double> spliceLevelsAt(double x, double y, double zBase, double zTop, const std::vector<Pour>& pours);

}  // namespace rcd::detailing
