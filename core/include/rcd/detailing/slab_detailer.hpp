#pragma once
// Slab detailing: B1/B2 bottom and T1/T2 top mats, lapped at bay joints by pour sequence.
#include <vector>

#include "rcd/detailing/beam_detailer.hpp"
#include "rcd/model.hpp"

namespace rcd::detailing {

struct SlabDetail {
    std::vector<Bar> bars;
    std::vector<Issue> issues;
};

// Centreline levels of the four mats (B1, B2 bottom; T1, T2 top; B1/T1 outermost).
struct SlabLevels {
    double zB1 = 0, zB2 = 0, zT1 = 0, zT2 = 0;
};
SlabLevels slabLevels(const SlabDesign& d, const Box3& box);

// What other members do to this slab. Slab bars parallel to a beam's bars inside the slab
// move off the beam's bar lines so they clear its end bobs.
struct SlabContext {
    std::vector<BarLine> avoid;
    std::vector<Opening> openings;  // in this slab: bars stop, trimmers added
};
SlabContext slabContext(const SlabInput& slab, const std::vector<BeamInput>& beams,
                        const std::vector<Opening>& openings, const std::vector<ConcreteElement>& elements);

SlabDetail detailSlab(const SlabInput& slab, const std::vector<ConcreteElement>& elements,
                      const std::vector<Pour>& pours, const DetailingStandard& st, const SlabContext& ctx = {});

// Evenly spaced positions from a to b, no further apart than `spacing`.
std::vector<double> positionsAtSpacing(double a, double b, double spacing);

}  // namespace rcd::detailing
