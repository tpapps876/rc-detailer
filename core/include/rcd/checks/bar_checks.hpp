#pragma once
// Checks that apply to every bar, whatever member generated it.
#include <vector>

#include "rcd/model.hpp"

namespace rcd::checks {

// Bars longer than the stock length (typically 12 m) need splitting or a special order.
std::vector<Issue> stockLength(const std::vector<Bar>& bars, double stockLength);

}  // namespace rcd::checks
