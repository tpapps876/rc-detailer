#pragma once
// Beam detailing: bottom and top bars with end bobs, lapped at construction joints
// by pour sequence, closed links stopping at column faces (column > beam hierarchy).
#include <vector>

#include "rcd/model.hpp"

namespace rcd::detailing {

struct BeamDetail {
    std::vector<Bar> bars;
    std::vector<Issue> issues;
    double lapBottom = 0, lapTop = 0;  // l0 used (mm)
    double linkSpacing = 0;            // spacing used (mm)
};

// `elements` supplies the beam's own box and the columns its links must stop at.
BeamDetail detailBeam(const BeamInput& beam, const std::vector<ConcreteElement>& elements,
                      const std::vector<Pour>& pours, const DetailingStandard& st);

}  // namespace rcd::detailing
