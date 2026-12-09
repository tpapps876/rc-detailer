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

// The slab's design with each layer's bar size raised to its largest zone bar (Model::zones):
// the layer thicknesses the mats are laid out with, for levels and clearances of other members.
SlabDesign zonedDesign(const SlabInput& slab, const Box3& box, const std::vector<DetailingZone>& zones);

// What other members do to this slab. Slab bars parallel to a beam's bars inside the slab
// move off the beam's bar lines so they clear its end bobs.
struct SlabContext {
    std::vector<BarLine> avoid;
    std::vector<Opening> openings;  // in this slab: bars stop, trimmers added
    std::vector<DetailingZone> zones;  // named for this slab or for none (matched by overlap)
};
SlabContext slabContext(const SlabInput& slab, const Model& model);

SlabDetail detailSlab(const SlabInput& slab, const std::vector<ConcreteElement>& elements,
                      const std::vector<Pour>& pours, const DetailingStandard& st, const SlabContext& ctx = {});

// Evenly spaced positions from a to b, no further apart than `spacing`.
std::vector<double> positionsAtSpacing(double a, double b, double spacing);

}  // namespace rcd::detailing
