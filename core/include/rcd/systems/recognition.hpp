#pragma once
// Standard construction systems (Phase 0 spec, "Standard construction systems library"): which
// system each element belongs to, and how that was decided. Pure: model in, matches out.
//
// Phase 0 systems and their roles:
//   PiledFoundation: PileCap, Pile, GroundBeam
//   LiftPit:         LiftPitWall, LiftPitBase
//
// Recognised in priority order; the first source that names a role wins:
//   1. Tag:      the user's tag on the element (ConcreteElement::systemTag; "None" opts out).
//   2. Mapping:  the company's type-name table (Model::systemMappings), then the shipped one.
//   3. HostData: IFC PredefinedType (PILE_CAP, FOOTING_BEAM, PILE).
//   4. Geometry: slender foundations under a foundation are piles and it is their cap (also
//                piles nested in a cap's own shape); beams meeting a pile cap are ground beams;
//                walls closing a box (at most standard.liftPitMaxPlan square, walls at most
//                standard.liftPitMaxDepth above the base) on a base slab or
//                foundation are a lift pit.
// A role must suit the element's kind (a wall cannot be a pile cap); a tag or mapping that does
// not is reported and ignored.
#include <string>
#include <vector>

#include "rcd/model.hpp"

namespace rcd::systems {

enum class RecognisedBy { Tag, Mapping, HostData, Geometry };
const char* toString(RecognisedBy b);

// "PiledFoundation" or "LiftPit" ("" for None).
const char* systemOf(SystemRole role);

struct SystemMatch {
    std::string elementId;
    SystemRole role = SystemRole::None;
    RecognisedBy by = RecognisedBy::Geometry;
    std::string why;       // e.g. the mapping pattern, the predefined type, the geometry rule
    std::string instance;  // one lift pit's elements share it ("LP1"); empty otherwise
};

struct Recognition {
    std::vector<SystemMatch> matches;  // one per recognised element, in element order
    std::vector<Issue> issues;         // tags / mappings that could not be used
    const SystemMatch* find(const std::string& elementId) const;
};

// Type-name rows shipped with the engine (after the company's own): pile caps, piles, ground and
// foundation beams, lift pits, in common Revit family and IFC type names.
const std::vector<TypeMapping>& shippedMappings();

// Case-insensitive match with `*` for any text (anywhere, including none).
bool matchesPattern(const std::string& pattern, const std::string& text);

// Whether an element of this kind can play the role.
bool suits(SystemRole role, ElementKind kind);

Recognition recognise(const Model& model);

}  // namespace rcd::systems
