#pragma once
// Slab detailing: B1/B2 bottom and T1/T2 top mats, lapped at bay joints by pour sequence.
#include <vector>

#include "rcd/model.hpp"

namespace rcd::detailing {

struct SlabDetail {
    std::vector<Bar> bars;
    std::vector<Issue> issues;
};

SlabDetail detailSlab(const SlabInput& slab, const std::vector<ConcreteElement>& elements,
                      const std::vector<Pour>& pours, const DetailingStandard& st);

// Evenly spaced positions from a to b, no further apart than `spacing`.
std::vector<double> positionsAtSpacing(double a, double b, double spacing);

}  // namespace rcd::detailing
