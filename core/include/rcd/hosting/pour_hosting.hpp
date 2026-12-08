#pragma once
// Pour hosting: decides which pour each bar is cast in.
//
// Rule: a bar is hosted by the EARLIEST-sequenced pour it passes through,
// because that is the pour in which it is first fixed and cast. Any length
// in later pours is a projection (starter / lap length), not a separate host.
#include <vector>

#include "rcd/model.hpp"

namespace rcd::hosting {

// Bars shorter than this inside a pour are treated as touching its face only.
constexpr double kContainmentTolerance = 1.0;  // mm

// Pours the bar passes through, sorted by sequence.
std::vector<const Pour*> poursTraversed(const Bar& bar, const std::vector<Pour>& pours);

// Assigns host, traversed pours and projection to every bar.
// Bars with hostOverridden keep their host but still get traversal info.
void assignHosts(std::vector<Bar>& bars, const std::vector<Pour>& pours);

// Sequencing checks:
//  - a bar must not pass through a pour cast EARLIER than its host
//    (it would have to be pushed into hardened concrete);
//  - every bar must sit in at least one pour.
std::vector<Issue> checkSequencing(const std::vector<Bar>& bars, const std::vector<Pour>& pours);

}  // namespace rcd::hosting
