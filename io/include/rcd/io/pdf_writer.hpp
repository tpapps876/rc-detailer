#pragma once
// PDF from the SVG the drawing writers emit (sheets, views), one page per SVG.
//
// Not a general SVG renderer: it reads the subset the writers use, so the PDF and the SVG show
// the same drawing without a third-party library.
//   * <svg> (nested: x, y, width, height, viewBox), <g>, <rect>, <line>, <polyline>,
//     <polygon>, <circle>, <text>; <defs>/<clipPath> (a rect) for clip-path='url(#id)';
//     <title> (tooltips) is skipped.
//   * Presentation attributes: fill, stroke ('#rgb', '#rrggbb', none, white, black),
//     stroke-width, stroke-dasharray, fill-opacity, stroke-opacity, font-size, font-weight.
//     Inherited as in SVG; SVG defaults (fill black, stroke none).
//   * Lengths in mm ("420mm") or px (96 per inch); '%' for width / height of a rect.
//   * Opacity is blended over white (drawings are on white paper).
//   * Text in Helvetica (Helvetica-Bold from font-weight 600), ASCII.
// Elements outside the subset are skipped and listed in `unsupported`.
#include <string>
#include <vector>

namespace rcd::io {

struct PdfDocument {
    std::string bytes;                     // the PDF file
    std::vector<std::string> unsupported;  // element names skipped (each once)
};

PdfDocument pdfFromSvg(const std::vector<std::string>& pages);

}  // namespace rcd::io
