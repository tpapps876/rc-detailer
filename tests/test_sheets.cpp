// Paper sheets: sizes, layout at a standard scale, title block, PDF output.
#include <regex>
#include <sstream>

#include "rcd/engine.hpp"
#include "rcd/examples/wall_slab.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd/io/drawing_set.hpp"
#include "rcd/io/pdf_writer.hpp"
#include "rcd/io/sheet_layout.hpp"
#include "test_framework.hpp"

using namespace rcd;

TEST_CASE("Sheets: ISO A sizes, landscape") {
    CHECK(io::paperSize("A1")->width == 841 && io::paperSize("A1")->height == 594);
    CHECK(io::paperSize("A3")->width == 420 && io::paperSize("A4")->height == 210);
    CHECK(!io::paperSize("A5") && !io::paperSize(""));
}

TEST_CASE("Sheets: views placed in rows at the largest standard scale that fits") {
    // A3: views go in x 20..410, y 10..247 (title block 40 above the 10 margin).
    const auto a3 = *io::paperSize("A3");
    // Two 10 x 6 m views: 1:50 is 200 x 120 each, 410 wide in a row (> 390), 250 high in two
    // rows (> 237); 1:100 is 100 x 60, side by side.
    auto lay = io::layoutSheet({{"a", 10000, 6000}, {"b", 10000, 6000}}, a3);
    CHECK(lay && lay->scale == 100);
    CHECK(lay->views[0].x == 20 && lay->views[0].y == 10 && lay->views[0].width == 100);
    CHECK(lay->views[1].x == 130 && lay->views[1].y == 10);
    // Three 20 x 6 m views: 1:50 is 400 wide (> 390); 1:100 is 200 x 60, one per row (two would
    // be 410 wide): rows at y 10, 80, 150, the last ending at 210 (<= 247).
    lay = io::layoutSheet({{"a", 20000, 6000}, {"b", 20000, 6000}, {"c", 20000, 6000}}, a3);
    CHECK(lay && lay->scale == 100 && lay->views[2].x == 20 && lay->views[2].y == 150);
    // Four rows would end at 280 (> 247): 1:200 (100 x 30): three in a row (x 20, 130, 240),
    // the fourth (350 + 100 > 410) on a second row at y 10 + 30 + 10 = 50.
    lay = io::layoutSheet({{"a", 20000, 6000}, {"b", 20000, 6000}, {"c", 20000, 6000}, {"d", 20000, 6000}}, a3);
    CHECK(lay && lay->scale == 200 && lay->views[2].x == 240 && lay->views[3].x == 20 && lay->views[3].y == 50);
    // A 1 km view does not fit an A4 even at 1:2500 (400 mm wide).
    CHECK(!io::layoutSheet({{"big", 1000000, 1000}}, *io::paperSize("A4")));
}

TEST_CASE("Sheets: PDF from the writers' SVG") {
    const std::string svg =
        "<svg xmlns='http://www.w3.org/2000/svg' width='420mm' height='297mm' viewBox='0 0 420 297'>"
        "<rect width='100%' height='100%' fill='white'/>"
        "<g stroke='#4C78A8' stroke-width='0.5'><line x1='0' y1='0' x2='10' y2='10'/></g>"
        "<text x='10' y='20' font-size='5' font-weight='600'>RC-101 (A)</text>"
        "<ellipse cx='1' cy='1' rx='1' ry='1'/></svg>";
    const auto doc = io::pdfFromSvg({svg, svg});
    const auto& pdf = doc.bytes;
    CHECK(pdf.rfind("%PDF-1.4", 0) == 0 && pdf.find("%%EOF") != std::string::npos);
    // 420 mm = 1190.551 pt; 297 mm = 841.89 pt.
    CHECK(pdf.find("/MediaBox [0 0 1190.551 841.89]") != std::string::npos);
    CHECK(pdf.find("/Count 2") != std::string::npos);
    // The full page white rect, the line (0,0)-(10,10) mm = (0, 841.89)-(28.346, 813.543) pt, bold text, ( escaped.
    CHECK(pdf.find("0 841.89 m 28.346 813.543 l S") != std::string::npos);
    CHECK(pdf.find("/F2 14.173 Tf 28.346 785.197 Td (RC-101 \\(A\\)) Tj") != std::string::npos);
    CHECK(doc.unsupported == std::vector<std::string>{"ellipse"});
    // Every xref offset points at its object.
    const auto xref = pdf.find("xref\n");
    std::istringstream rows(pdf.substr(xref));
    std::string line;
    std::getline(rows, line);
    std::getline(rows, line);
    std::getline(rows, line);  // object 0
    for (int obj = 1; std::getline(rows, line) && line.size() >= 18 && line[17] == 'n'; ++obj)
        CHECK(pdf.compare(std::stoul(line.substr(0, 10)), std::to_string(obj).size() + 6,
                          std::to_string(obj) + " 0 obj") == 0);
}

TEST_CASE("Sheets: an A1 sheet with title block, through the engine and JSON") {
    const Model m = examples::wallSlab();
    const auto run = runDetailing(m);
    io::DrawingSet set;
    set.titleBlock = {"Palmer Structures", "Wall and slab", "RCD", "TP", "2026-12-09", "P1", "Preliminary"};
    set.sheets = {{"RC-101",
                   "Wall W1",
                   {{"el", io::ViewKind::WallElevation, "W1"}, {"pb", io::ViewKind::SlabPlan, "S1"}},
                   "A1",
                   ""}};
    std::ostringstream os;
    io::writeSheetSvg(os, run, m, set.sheets[0], {}, set.titleBlock);
    const auto svg = os.str();
    CHECK(svg.find("width='841mm' height='594mm' viewBox='0 0 841 594'") != std::string::npos);
    for (const char* text : {"Palmer Structures", "RC-101", "P1", "Preliminary", "2026-12-09"})
        CHECK(svg.find(std::string(">") + text + "<") != std::string::npos);
    const auto lay = io::sheetLayout(run, m, set.sheets[0], {});
    CHECK(lay && lay->views.size() == 2);
    CHECK(svg.find("1:" + std::to_string(lay->scale) + " @ A1") != std::string::npos);
    CHECK(io::pdfFromSvg({svg}).unsupported.empty());

    // The set round-trips through the model JSON; the result carries size, scale and places.
    const auto model = exchange::withDrawingSet(exchange::modelToJson(m), set);
    const auto back = exchange::drawingSetFromJson(model);
    CHECK(back && back->sheets[0].size == "A1" && back->titleBlock.checkedBy == "TP");
    const auto result = exchange::resultToJson(run, m, *back, {});
    CHECK(result.find("\"scale\": " + std::to_string(lay->scale)) != std::string::npos);
    CHECK(result.find("\"place\"") != std::string::npos && result.find("\"Preliminary\"") != std::string::npos);
}
