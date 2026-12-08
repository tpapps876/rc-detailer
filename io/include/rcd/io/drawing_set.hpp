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

namespace rcd::io {

enum class ViewKind { PourView, ColumnElevation, BeamElevation, WallElevation };

const char* toString(ViewKind k);
std::optional<ViewKind> parseViewKind(const std::string& s);

struct ViewDef {
    std::string id;      // unique in the set; presentation.views is keyed by it
    ViewKind kind = ViewKind::PourView;
    std::string target;  // pour id, or the column / beam / wall member id
};

struct SheetDef {
    std::string id;  // presentation.sheets is keyed by it
    std::string title;
    std::vector<ViewDef> views;
};

struct DrawingSet {
    std::vector<SheetDef> sheets;
};

// One sheet per pour in casting order ("P<seq>", its pour view), then one sheet each for the
// column, beam and wall elevations ("COLUMNS", "BEAMS", "WALLS"; omitted when empty).
// View ids match the writers' defaults: "pour:<id>", "elevation:<id>".
DrawingSet defaultDrawingSet(const DetailingRun& run, const Model& model);

// The model region a view frames and the horizontal axis it looks along (its view direction),
// so host apps (Revit) can make the same view: pour and column views look along Y; beam and
// wall elevations look across their thickness. nullopt if the target is unknown.
struct ViewRegion {
    Box3 box;
    Axis lookAlong = Axis::Y;
};
std::optional<ViewRegion> viewRegion(const ViewDef& view, const DetailingRun& run, const Model& model);

// Problems that would stop a view being drawn: unknown targets, duplicate ids.
std::vector<std::string> validateDrawingSet(const DrawingSet& set, const DetailingRun& run, const Model& model);

// One SVG per sheet: views side by side under a title block naming the sheet and its style.
// Views with unknown targets are skipped (see validateDrawingSet).
void writeSheetSvg(std::ostream& os, const DetailingRun& run, const Model& model, const SheetDef& sheet,
                   const PresentationSettings& presentation);

}  // namespace rcd::io
