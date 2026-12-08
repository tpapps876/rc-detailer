#pragma once
// Sections and plans: a cut through the model on an axis-aligned plane.
//  * Bars crossing the cut plane are drawn as dots (true diameter).
//  * Bars lying wholly in the slice beyond the cut are projected onto it (links, slab mats),
//    in the view's resolved presentation style.
//  * Pours the plane cuts are outlined, coloured by casting sequence.
// Drawing frame: looking along +X, right is -Y; along +Y, right is +X; looking down (-Z), a plan
// with +X right and +Y up. Matches the Revit view the add-in makes from the same cut.
#include <iosfwd>
#include <optional>
#include <string>

#include "rcd/engine.hpp"
#include "rcd/io/presentation.hpp"

namespace rcd::io {

struct SectionCut {
    Axis normal = Axis::X;     // axis the viewer looks along
    double at = 0;             // cut plane coordinate on that axis (mm)
    double depth = 300;        // slice beyond the cut that is projected (mm)
    bool lookDown = false;     // Z only: viewer above, slice below the cut (plans, column sections)
    Box3 window;               // region drawn (its extent along the normal is ignored)
    bool nearestPerMark = true;  // project one bar per member/mark (the nearest), else every bar
    std::string onlyMember;    // project only this member's bars (dots are always drawn); empty = all
    std::string title;
    // Plans of sloped slabs (normal Z): levels (`at`, the slice) are heights above this plane
    // (its z at the point), so the cut follows the slope. Unset = absolute z.
    std::optional<Plane> datum{};

    // The cut's coordinate of a point: along the normal, or above the datum.
    double level(Vec3 p) const;
    // The plane at a level (horizontal, or parallel to the datum).
    Plane planeAt(double level) const;

    // Normal range of the projected slice: [at, at + depth], or [at - depth, at] looking down.
    double sliceMin() const { return lookDown ? at - depth : at; }
    double sliceMax() const { return lookDown ? at : at + depth; }
};

// View id for presentation lookup comes from `view` (callers pass the drawing-set view id).
void writeSectionSvg(std::ostream& os, const DetailingRun& run, const SectionCut& cut,
                     const PresentationSettings& presentation = {}, const ViewContext& view = {});

// Bars the cut plane crosses, and bars projected from the slice (same rules as the SVG), for
// tests and host apps.
struct SectionContent {
    std::vector<const Bar*> crossing;
    std::vector<const Bar*> projected;
};
SectionContent sectionContent(const DetailingRun& run, const SectionCut& cut);

}  // namespace rcd::io
