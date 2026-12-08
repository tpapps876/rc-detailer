#pragma once
// Clash checks between bars and cast-in items.
#include <vector>

#include "rcd/model.hpp"

namespace rcd::checks {

// Clearance required between a bar surface and a cast-in item (mm).
constexpr double kCastInClearance = 0.0;

// A bar clashes if its centreline, grown by its radius plus clearance, enters the item.
std::vector<Issue> castInClashes(const std::vector<Bar>& bars, const std::vector<CastInItem>& items,
                                 double clearance = kCastInClearance);

// Overlap (mm) below which two bar surfaces count as touching, not clashing.
constexpr double kBarContactTolerance = 0.5;

// Bars whose surfaces overlap: centreline segments closer than the sum of their radii.
// Coaxial parallel segments of the same member are laps (modelled coaxially) and skipped.
// One issue per pair of marks, with the number of clashing bar pairs and the worst case.
std::vector<Issue> barClashes(const std::vector<Bar>& bars, double tolerance = kBarContactTolerance);

}  // namespace rcd::checks
