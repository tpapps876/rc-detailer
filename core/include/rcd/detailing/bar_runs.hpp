#pragma once
// Splitting a straight run of bars at construction joints, by pour sequence.
// Shared by beams, slabs and walls (any bars running across vertical joints).
//
// Walking along the run, each stretch of concrete is owned by one pour. At a joint
// between pours A and B, the bars of whichever is cast FIRST project into the other
// by the lap length; the later pour's bars start at the joint.
#include <string>
#include <vector>

#include "rcd/model.hpp"

namespace rcd::detailing {

struct RunSegment {
    double from = 0, to = 0;  // distance along the run (mm)
    bool atRunStart = false;  // segment begins at the start of the run (end anchorage there)
    bool atRunEnd = false;
};

// Pours owning the line start + t*dir for t in [0, length], earliest pour wins overlaps.
struct OwnedStretch {
    double from, to;
    const Pour* pour;
};
std::vector<OwnedStretch> ownership(Vec3 start, Vec3 dir, double length, const std::vector<Pour>& pours);

// Bar segments along the run, lapped at joints. A run with no joints is one segment.
std::vector<RunSegment> splitAtJoints(Vec3 start, Vec3 dir, double length, const std::vector<Pour>& pours,
                                      double lap);

}  // namespace rcd::detailing
