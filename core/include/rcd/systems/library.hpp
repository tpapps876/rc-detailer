#pragma once
// What each construction system brings: a member template (members for its elements, with the
// system's default design) and its default rules. The user's own designs and standard win:
// a member the host designed is kept as it is; one it sent with defaults (designDefault) gets
// the system's design; a system rule reads its own company-standard setting.
#include <string>

#include "rcd/model.hpp"
#include "rcd/systems/recognition.hpp"

namespace rcd::systems {

// Default designs (starting values for substructure; companies edit them in their standard).
PileCapDesign pileCapDesign();
PileDesign pileDesign();
BeamDesign groundBeamDesign();
WallDesign liftPitWallDesign();
SlabDesign liftPitBaseDesign();

// The company standard as it applies to a member playing `role` (lift pit walls: corner U-bars
// from standard.liftPitCornerUBars).
DetailingStandard standardFor(SystemRole role, const DetailingStandard& standard);

// The cap's own body: the bounds of the element's pieces that reach its top (nested piles hang
// below it). The element's box when it has no shape.
Box3 capBody(const ConcreteElement& cap);
// Slender pieces of the element below its body: piles nested in a cap family.
std::vector<Box3> nestedPiles(const ConcreteElement& cap);

// The model with members for every recognised element: pile caps, piles (also one per pile
// nested in a cap), ground beams, lift pit walls and bases. Members named by the element id when
// short, else PC1, P1, GB1, LPW1, LPB1 .... Idempotent.
Model withTemplates(const Model& model, const Recognition& recognition);

}  // namespace rcd::systems
