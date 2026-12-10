#pragma once
// Auto-proposed pours: a first pour recipe from the imported elements alone, for the user to
// edit (Phase 0 spec, "Auto-proposing pours"). The proposal is an ordinary recipe of split /
// combine / rename / sequence steps, so it replays through PourBuilder like one made by hand and
// every step can be changed or removed.
//
// Rules (company settings in PourRules):
//   * Floors: slabs and beams whose level bands overlap form one floor, cast as one pour.
//   * Foundations: each base / pile cap is its own pour.
//   * Vertical elements (columns, walls) are split where they meet a floor or foundation that
//     touches them in plan: a horizontal joint at the soffit (the deepest touching member), the
//     node up to the top cast with that floor / base, and a kicker above its top cast with it too.
//   * Wall lifts longer than maxWallLift are split into equal lifts.
//   * Groups cast together (a lift pit's walls): lifts of the group's elements at the same levels
//     are combined into one pour per lift ("LP1 lift 1"), so corner bars are cast in one go.
//   * Casting order by level (each pour's top: a lift's joint, a floor's or base's top), so
//     verticals are cast before the floor above; ties: foundations, then lifts, then floors.
//
// Ids: short element ids (IFC names, examples) are used as they are; long ones (Revit UniqueIds)
// become C1, W1, F1 ... by kind and position. Floors are L1, L2 ... from the bottom up.
#include <string>
#include <vector>

#include "rcd/model.hpp"

namespace rcd::hosting {

struct PourRules {
    double kickerHeight = 75;   // kicker above each floor / base, cast with it (mm; 0 = none)
    double maxWallLift = 3500;  // longest wall lift before it is split into equal lifts (mm)
    double tolerance = 1;       // levels and plan contact closer than this count as touching (mm)
    // Vertical elements cast together, lift by lift: a group's name (pour id prefix) and element ids.
    struct CastTogether {
        std::string name;
        std::vector<std::string> elementIds;
    };
    std::vector<CastTogether> castTogether{};

    static PourRules from(const DetailingStandard& standard);
};

// A recipe for the elements: replay with buildPours(elements, recipe). Never throws for a valid
// set of elements (every split cuts strictly inside its pour).
std::vector<PourOp> proposePours(const std::vector<ConcreteElement>& elements, const PourRules& rules = {});

}  // namespace rcd::hosting
