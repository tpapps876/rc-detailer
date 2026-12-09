#pragma once
// Bar marks. Identical bars (role, size, shape, dimensions) share a mark:
//  * within a member, prefixed with the member id (C1/01);
//  * across a detail group, prefixed with the group id (G1/01), provided every
//    member of the group has the same set of bars. A member that differs is
//    flagged and keeps its own marks.
#include <vector>

#include "rcd/model.hpp"

namespace rcd::detailing {

std::vector<Issue> assignMarks(std::vector<Bar>& bars, const std::vector<DetailGroup>& groups = {});

// Members are listed at most once across groups; returns errors otherwise.
std::vector<Issue> validateGroups(const std::vector<DetailGroup>& groups);

}  // namespace rcd::detailing
