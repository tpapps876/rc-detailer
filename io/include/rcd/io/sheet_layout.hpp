#pragma once
// Paper sheets: ISO A sizes (landscape), the drawing frame and title block strip, and the
// placing of a sheet's views at one standard scale. Pure layout in paper mm (origin top left,
// y down), shared by the SVG / PDF sheets and the Revit sheets (result `drawings`).
#include <optional>
#include <string>
#include <vector>

namespace rcd::io {

struct PaperSize {
    std::string name;
    double width = 0, height = 0;  // mm, landscape
};
// A0..A4 (ISO 216), landscape; nullopt for anything else.
std::optional<PaperSize> paperSize(const std::string& name);

// Frame: 20 mm binding margin on the left, 10 mm elsewhere; the title block is a strip
// kTitleBlockHeight high along the bottom of the frame. Views go in the area above it.
constexpr double kBindingMargin = 20, kMargin = 10, kTitleBlockHeight = 40, kViewGap = 10;

// Standard drawing scales (1:N) tried in order, largest drawing first.
constexpr int kStandardScales[] = {1, 2, 5, 10, 20, 25, 50, 100, 200, 250, 500, 1000, 1250, 2500};

struct ViewExtent {
    std::string id;
    double width = 0, height = 0;  // model mm the view covers (its drawing, margins included)
};

struct PlacedView {
    std::string id;
    double x = 0, y = 0, width = 0, height = 0;  // paper mm, top left
};

struct SheetLayout {
    PaperSize paper;
    int scale = 1;  // 1:scale for every view
    std::vector<PlacedView> views;
};

// The largest standard scale at which the views fit the area above the title block, laid left
// to right in rows (kViewGap apart), a new row when the next would not fit. nullopt if they do
// not fit even at the smallest scale.
std::optional<SheetLayout> layoutSheet(const std::vector<ViewExtent>& views, const PaperSize& paper);

}  // namespace rcd::io
