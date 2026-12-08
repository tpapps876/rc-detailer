#pragma once
// Pour view: elevation of one pour (the focus) with the pours it interacts with
// shown faded for context, e.g. a pad with the column lift / ground slab above
// and their bars faded, so starters, laps and cast-ins at the interface read clearly.
#include <iosfwd>
#include <string>

#include "rcd/engine.hpp"
#include "rcd/io/presentation.hpp"

namespace rcd::io {

struct PourViewOptions {
    double contextOpacity = 0.35;  // faded pours and their bars
    double marginX = 1000;         // mm around the focus pour
    double marginBelow = 500;
    double marginAbove = 2000;
};

// View id defaults to "pour:<focusPourId>" for presentation lookup.
void writePourViewSvg(std::ostream& os, const DetailingRun& run, const std::string& focusPourId,
                      const PourViewOptions& opt = {}, const PresentationSettings& presentation = {},
                      ViewContext view = {});

}  // namespace rcd::io
