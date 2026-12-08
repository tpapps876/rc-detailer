#pragma once
// Wall detailing: vertical bars per face with starters and lifts spliced at slab pours
// (like columns), horizontal bars outside them lapped at vertical joints by pour sequence.
#include <vector>

#include "rcd/model.hpp"

namespace rcd::detailing {

struct WallDetail {
    std::vector<Bar> bars;
    std::vector<Issue> issues;
    double lapVertical = 0;
    std::vector<double> spliceLevels;
};

WallDetail detailWall(const WallInput& wall, const std::vector<ConcreteElement>& elements,
                      const std::vector<Pour>& pours, const DetailingStandard& st);

}  // namespace rcd::detailing
