#pragma once
// The engineer's edits to generated bars (Model::barOverrides), applied straight after
// detailing so hosting, marks, schedules and checks all see the edited bars.
//  * Remove: the bar is dropped.
//  * Move: the whole bar is translated by the offset.
//  * Diameter: the size changes (a BS 8666 preferred size); the centreline stays and the
//    shape's external dimensions are worked out again where the shape allows (00/11/21 from
//    the path, 51 grown by the change in size); other shapes keep theirs, with a note.
// Moved and resized bars are marked userEdited so the clash resolver does not move them.
// An override whose bar no longer exists (the design changed) is reported as stale.
#include <vector>

#include "rcd/model.hpp"

namespace rcd::detailing {

std::vector<Issue> applyOverrides(std::vector<Bar>& bars, const std::vector<BarOverride>& overrides);

}  // namespace rcd::detailing
