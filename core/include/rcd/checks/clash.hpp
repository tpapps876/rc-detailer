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

}  // namespace rcd::checks
