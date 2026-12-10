#pragma once
// Joint checks on laps (Phase 0 spec, "Joint checks"): whether each lap fits between the
// construction joints that cause it. Laps are modelled coaxially, so a lap is two straight bars of
// one member on the same line that overlap.
#include <vector>

#include "rcd/model.hpp"

namespace rcd::checks {

// Laps that do not fit between joints, found on the bars alone (any member, any direction):
//   * three bars of a member overlap on one line: the lift or bay between two joints is shorter
//     than the lap, so the bars from below reach past the next joint (key "lapfit:<a>|<b>|<c>");
//   * a bar lies wholly inside a coaxial bar of its member: the stretch it was made for is
//     shorter than the lap, so it adds nothing (key "lapinside:<inner>|<outer>").
// One warning per set of marks, with the number of places, the shortest stretch and the lap;
// bars and the worst place are given so hosts can highlight them. Main bars and starters only.
// Needs marks (run after detailing::assignMarks).
std::vector<Issue> lapFit(const std::vector<Bar>& bars);

}  // namespace rcd::checks
