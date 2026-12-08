#pragma once
// Bar marks: identical bars (member, role, size, shape, dimensions) share a mark.
#include <vector>

#include "rcd/model.hpp"

namespace rcd::detailing {

void assignMarks(std::vector<Bar>& bars);

}  // namespace rcd::detailing
