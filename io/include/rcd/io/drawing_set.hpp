#pragma once
// Drawing set: sheets of views. Each view draws one thing (a pour view, a column elevation)
// in the style resolved for it (member > view > sheet > project, see presentation.hpp).
// Styles live in PresentationSettings, keyed by the sheet and view ids defined here.
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

#include "rcd/engine.hpp"
#include "rcd/io/presentation.hpp"
#include "rcd/io/section_svg.hpp"

namespace rcd::io {

enum class ViewKind { PourView, ColumnElevation, BeamElevation, WallElevation, Section, SlabPlan };
enum class SlabMat { Bottom, Top };
enum class WallFace { Near, Far };

const char* toString(ViewKind k);
std::optional<ViewKind> parseViewKind(const std::string& s);

struct ViewDef {
    std::string id;      // unique in the set; presentation.views is keyed by it
    ViewKind kind = ViewKind::PourView;
    std::string target;  // pour id; column / beam / wall member id; slab id for SlabPlan
    // Section: cut position. Beam/wall: mm along the member from its start; column: level z.
    // Absent: mid-span / mid-height.
    std::optional<double> at{};
    SlabMat mat = SlabMat::Bottom;  // SlabPlan: which mat
    WallFace face = WallFace::Near;  // WallElevation: near (low x / y) face, or far face seen from its side
};

const char* toString(SlabMat m);
std::optional<SlabMat> parseSlabMat(const std::string& s);
const char* toString(WallFace f);
std::optional<WallFace> parseWallFace(const std::string& s);

struct SheetDef {
    std::string id;  // presentation.sheets is keyed by it
    std::string title;
    std::vector<ViewDef> views;
};

struct DrawingSet {
    std::vector<SheetDef> sheets;
};

// One sheet per pour in casting order ("P<seq>", its pour view), then one sheet each for the
// column, beam and wall elevations ("COLUMNS", "BEAMS", "WALLS" with both faces of each wall;
// omitted when empty).
// Then SECTIONS (mid-span of each beam, mid-height of each column) and SLABS (bottom and top
// mat plans of each slab). View ids match the writers' defaults: "pour:<id>", "elevation:<id>",
// "section:<id>", "plan:<slab>:B" / ":T".
DrawingSet defaultDrawingSet(const DetailingRun& run, const Model& model);

// The cut a Section or SlabPlan view draws (nullopt for other kinds or an unknown target).
//  * Beam / wall section: plane across the member's length, looking towards its end.
//  * Column section: horizontal cut looking down, links within 300 mm below.
//  * Slab plan, bottom mat: cut at mid-depth looking down; top mat: cut 50 mm above the slab
//    down to mid-depth. Only the slab's own bars are projected.
std::optional<SectionCut> sectionCut(const ViewDef& view, const DetailingRun& run, const Model& model);

// The model region a view frames and the axis it looks along (its view direction), so host
// apps (Revit) can make the same view: pour and column views look along Y; beam and wall
// elevations look across their thickness; sections look along their cut normal (Z: looking
// down, a plan) and their box along that axis is the projected slice, the cut plane at its
// near face. nullopt if the target is unknown.
struct ViewRegion {
    Box3 box;
    Axis lookAlong = Axis::Y;
    bool fromHigh = false;  // viewer on the high-coordinate side (far-face wall elevations)
};
std::optional<ViewRegion> viewRegion(const ViewDef& view, const DetailingRun& run, const Model& model);

// Problems that would stop a view being drawn: unknown targets, duplicate ids.
std::vector<std::string> validateDrawingSet(const DrawingSet& set, const DetailingRun& run, const Model& model);

// One SVG per sheet: views side by side under a title block naming the sheet and its style.
// Views with unknown targets are skipped (see validateDrawingSet).
void writeSheetSvg(std::ostream& os, const DetailingRun& run, const Model& model, const SheetDef& sheet,
                   const PresentationSettings& presentation);

}  // namespace rcd::io
