#pragma once
// Export hosting: Revit (and some IFC consumers) need ONE source element per bar.
// Our model is pour-hosted, so this is a mapping chosen at export time only.
//
// Rule ("the host follows the pour"):
//  1. candidates = the source elements of the bar's host pour (fallback: all elements);
//  2. pick the candidate holding most of the bar's length;
//  3. ties (e.g. a column link in slab concrete that overlaps the column) go to the
//     bar's own member element, so bars do not "fall into" the slab.
#include <string>
#include <vector>

#include "rcd/model.hpp"

namespace rcd::hosting {

constexpr double kExportTieTolerance = 1.0;  // mm

// Returns the element id, or "" if the bar is in no element.
std::string sourceElementHost(const Bar& bar, const std::vector<ConcreteElement>& elements,
                              const std::vector<std::string>& candidateIds,
                              const std::string& preferredElementId);

// Where the pours cut an element: faces of (element box ∩ pour box) pieces inside the element
// with a different pour each side, merged per plane. `extent` is the cut's rectangle (flat on
// the plane): a stepped joint cuts only part of the element. Sorted by axis, then position.
// Hosts that split elements into per-pour pieces (Revit Parts) divide along these.
struct ElementCut {
    BreakPlane plane;
    Box3 extent;
};
std::vector<ElementCut> elementCuts(const ConcreteElement& element, const std::vector<Pour>& pours);

}  // namespace rcd::hosting
