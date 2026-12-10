#pragma once
// Beam detailing: bottom and top bars with end bobs, lapped at construction joints
// by pour sequence, closed links stopping at column faces (column > beam hierarchy).
#include <optional>
#include <string>
#include <vector>

#include "rcd/detailing/junctions.hpp"
#include "rcd/model.hpp"

namespace rcd::detailing {

struct BeamDetail {
    std::vector<Bar> bars;
    std::vector<Issue> issues;
    double lapBottom = 0, lapTop = 0;  // l0 used (mm)
    double linkSpacing = 0;            // spacing used (mm)
    double topCover = 0;               // cover from the beam top to the links (mm)
};

// Centreline levels of a beam's bottom and top bars, and the cover from its top to the links.
// A flush slab's top mat passes over the beam, so the top bars and links drop below it.
struct BeamLevels {
    double zBot = 0, zTop = 0, topCover = 0;
};
BeamLevels beamLevels(const BeamDesign& d, const Box3& box, const std::optional<SlabTopMat>& slabOver);

// What other members do to this beam at its junctions (slab > primary beam > secondary beam).
struct BeamContext {
    std::optional<SlabTopMat> slabOver;
    // Primary beams this one frames into or passes through. Its bottom bars sit on the
    // primary's bottom bars and its top bars under the primary's top bars.
    std::vector<std::string> primaries;
    std::optional<double> minZBot, maxZTop;
    // Bar ends (along the span) when an end frames into a support: inside a column's links
    // or inside a primary beam's bars.
    std::optional<double> startU, endU;
    std::vector<Box3> primaryBoxes;  // links stop at these faces
    // Pile caps the beam meets (ground beams): anchored = an end stops inside the cap.
    struct CapEnd {
        std::string capId;
        bool anchored = false;
    };
    std::vector<CapEnd> caps;
};

// Builds the context from the model. Of two perpendicular beams that meet, the deeper is
// primary; equal depths: the longer span, then the lower id. A junction override wins.
BeamContext beamContext(const BeamInput& beam, const Model& model);

// Plan line of a longitudinal bar, so members crossing the beam can keep clear of it.
struct BarLine {
    bool alongX = true;
    double v = 0;  // y for bars along X, x for bars along Y
    int dia = 0;
};
std::vector<BarLine> beamBarLines(const BeamInput& beam, const Box3& box);

// Final bar levels once the context (slab over, primaries) is applied.
BeamLevels resolvedLevels(const BeamInput& beam, const Box3& box, const BeamContext& ctx);

// `elements` supplies the beam's own box and the columns its links must stop at.
BeamDetail detailBeam(const BeamInput& beam, const std::vector<ConcreteElement>& elements,
                      const std::vector<Pour>& pours, const DetailingStandard& st, const BeamContext& ctx = {});

}  // namespace rcd::detailing
