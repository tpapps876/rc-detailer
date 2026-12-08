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

}  // namespace rcd::io
