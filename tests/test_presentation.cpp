#include <sstream>

#include "rcd/engine.hpp"
#include "rcd/examples/wall_slab.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd/io/pour_view_svg.hpp"
#include "rcd/io/presentation.hpp"
#include "test_framework.hpp"

using namespace rcd;
using io::PresentationStyle;

namespace {

size_t occurrences(const std::string& s, const std::string& what) {
    size_t n = 0;
    for (auto p = s.find(what); p != std::string::npos; p = s.find(what, p + 1)) ++n;
    return n;
}

std::string pourView(const DetailingRun& run, const io::PresentationSettings& p, io::ViewContext v = {}) {
    std::ostringstream os;
    io::writePourViewSvg(os, run, "L1-bayA", {}, p, v);
    return os.str();
}

}  // namespace

TEST_CASE("Presentation: member > view > sheet > project") {
    io::PresentationSettings s;
    s.project = PresentationStyle::AllBars;
    s.sheets["GA-01"] = PresentationStyle::Typical;
    s.views["pour:F1"] = PresentationStyle::SingleLine;
    s.members["C1"] = PresentationStyle::AllBars;
    CHECK(io::resolveStyle(s, {"pour:L1", ""}, "B1") == PresentationStyle::AllBars);
    CHECK(io::resolveStyle(s, {"pour:L1", "GA-01"}, "B1") == PresentationStyle::Typical);
    CHECK(io::resolveStyle(s, {"pour:F1", "GA-01"}, "B1") == PresentationStyle::SingleLine);
    CHECK(io::resolveStyle(s, {"pour:F1", "GA-01"}, "C1") == PresentationStyle::AllBars);
}

TEST_CASE("Presentation: Typical draws one bar per set with an 'n x mark' range") {
    const auto run = runDetailing(examples::wallSlab());
    io::PresentationSettings all, typical;
    typical.project = PresentationStyle::Typical;
    const auto a = pourView(run, all), t = pourView(run, typical);
    CHECK(occurrences(t, "<polyline") < occurrences(a, "<polyline") / 5);
    CHECK(t.find("22 x S1/01") != std::string::npos);  // B1 set in bay A
}

TEST_CASE("Presentation: SingleLine draws every bar as a hairline") {
    const auto run = runDetailing(examples::wallSlab());
    io::PresentationSettings single;
    single.project = PresentationStyle::SingleLine;
    const auto a = pourView(run, {}), s = pourView(run, single);
    CHECK(occurrences(s, "<polyline") == occurrences(a, "<polyline"));
    CHECK(occurrences(s, "stroke-width='0.8' points") == occurrences(s, "<polyline"));
}

TEST_CASE("Presentation: per-member override inside a Typical view") {
    const auto run = runDetailing(examples::wallSlab());
    io::PresentationSettings p;
    p.project = PresentationStyle::Typical;
    p.members["W1"] = PresentationStyle::AllBars;
    const auto svg = pourView(run, p);
    CHECK(svg.find("x S1/") != std::string::npos);   // slab typical
    CHECK(svg.find("x W1/") == std::string::npos);   // wall drawn in full
}

TEST_CASE("Presentation: round-trips through the model JSON") {
    io::PresentationSettings p;
    p.project = PresentationStyle::SingleLine;
    p.sheets["GA-01"] = PresentationStyle::Typical;
    p.members["W1"] = PresentationStyle::AllBars;
    const auto text = exchange::withPresentation(exchange::modelToJson(examples::wallSlab()), p);
    const auto back = exchange::presentationFromJson(text);
    CHECK(back.project == PresentationStyle::SingleLine);
    CHECK(back.sheets.at("GA-01") == PresentationStyle::Typical);
    CHECK(back.members.at("W1") == PresentationStyle::AllBars);
    CHECK(exchange::modelFromJson(text).walls.size() == 1);  // model unaffected
    CHECK_THROWS(exchange::presentationFromJson(R"({"presentation":{"project":"Fancy"}})"));
}
