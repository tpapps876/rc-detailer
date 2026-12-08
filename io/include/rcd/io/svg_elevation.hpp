#pragma once
// SVG elevation of one column: pours as coloured bands, bars coloured by the
// pour that hosts them. A quick visual check of hosting, starters and laps.
#include <iosfwd>
#include <string>

#include "rcd/engine.hpp"

namespace rcd::io {

void writeColumnElevationSvg(std::ostream& os, const DetailingRun& run, const Column& column);

}  // namespace rcd::io
