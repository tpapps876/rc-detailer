#include "rcd/io/sheet_layout.hpp"

#include <algorithm>

namespace rcd::io {

std::optional<PaperSize> paperSize(const std::string& name) {
    static const PaperSize sizes[] = {
        {"A0", 1189, 841}, {"A1", 841, 594}, {"A2", 594, 420}, {"A3", 420, 297}, {"A4", 297, 210}};
    for (const auto& s : sizes)
        if (s.name == name) return s;
    return std::nullopt;
}

std::optional<SheetLayout> layoutSheet(const std::vector<ViewExtent>& views, const PaperSize& paper) {
    const double x0 = kBindingMargin, x1 = paper.width - kMargin;
    const double y0 = kMargin, y1 = paper.height - kMargin - kTitleBlockHeight;
    for (int n : kStandardScales) {
        SheetLayout out{paper, n, {}};
        double x = x0, y = y0, rowHeight = 0;
        bool fits = true;
        for (const auto& v : views) {
            const double w = v.width / n, h = v.height / n;
            if (x > x0 && x + w > x1) {  // next row
                x = x0;
                y += rowHeight + kViewGap;
                rowHeight = 0;
            }
            if (x + w > x1 + 1e-9 || y + h > y1 + 1e-9) {
                fits = false;
                break;
            }
            out.views.push_back({v.id, x, y, w, h});
            x += w + kViewGap;
            rowHeight = std::max(rowHeight, h);
        }
        if (fits) return out;
    }
    return std::nullopt;
}

}  // namespace rcd::io
