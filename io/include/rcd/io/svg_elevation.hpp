#pragma once
// SVG elevation of one column: pours as coloured bands, bars coloured by the
// pour that hosts them. A quick visual check of hosting, starters and laps.
#include <iosfwd>
#include <string>

#include "rcd/engine.hpp"
#include "rcd/io/presentation.hpp"

namespace rcd::io {

// View id defaults to "elevation:<column id>" for presentation lookup.
void writeColumnElevationSvg(std::ostream& os, const DetailingRun& run, const Column& column,
                             const PresentationSettings& presentation = {}, ViewContext view = {});

// Elevation of a beam or wall member along its length (looking across its thickness): pours cut
// at the member's centreline, the member's bars coloured by host pour. Walls show one face:
// the near face (lower x / y side, viewer on that side) or, with farFace, the other face seen
// from its own side (mirrored). View id defaults to "elevation:<member id>" (":far" appended).
// Throws std::invalid_argument if the member is not a beam or wall of the model.
void writeMemberElevationSvg(std::ostream& os, const DetailingRun& run, const Model& model,
                             const std::string& memberId, const PresentationSettings& presentation = {},
                             ViewContext view = {}, bool farFace = false);

}  // namespace rcd::io
