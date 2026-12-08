#pragma once
// Wall detailing: vertical bars per face with starters and lifts spliced at slab pours
// (like columns), horizontal bars outside them lapped at vertical joints by pour sequence.
#include <vector>

#include "rcd/detailing/junctions.hpp"
#include "rcd/model.hpp"

namespace rcd::detailing {

struct WallDetail {
    std::vector<Bar> bars;
    std::vector<Issue> issues;
    double lapVertical = 0;
    std::vector<double> spliceLevels;
};

// `head`: a slab flush with the wall top. Both faces then stop under the slab top mat and
// bob towards the side the slab extends; the face away from the slab bobs over the other.
WallDetail detailWall(const WallInput& wall, const std::vector<ConcreteElement>& elements,
                      const std::vector<Pour>& pours, const DetailingStandard& st,
                      const std::optional<SlabTopMat>& head = std::nullopt);

}  // namespace rcd::detailing
