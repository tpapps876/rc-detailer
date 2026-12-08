#pragma once
// Detailing presentation: how bars are drawn, switchable per project, sheet, view or member.
// A drawing concern only: the engine's bars are the same whatever the style.
//
//   AllBars    every bar at its true diameter
//   SingleLine every bar as a single thin line (centreline)
//   Typical    one representative bar per set (mark + pour), with a range line and "n x mark" label
//
// Resolution, most specific wins: member > view > sheet > project.
#include <map>
#include <optional>
#include <string>

namespace rcd::io {

enum class PresentationStyle { AllBars, SingleLine, Typical };

const char* toString(PresentationStyle s);
std::optional<PresentationStyle> parsePresentationStyle(const std::string& s);

struct PresentationSettings {
    PresentationStyle project = PresentationStyle::AllBars;
    std::map<std::string, PresentationStyle> sheets;   // sheet id -> style
    std::map<std::string, PresentationStyle> views;    // view id -> style
    std::map<std::string, PresentationStyle> members;  // member id -> style (everywhere)
};

// Where something is being drawn.
struct ViewContext {
    std::string viewId;
    std::string sheetId;  // empty if not placed on a sheet
};

PresentationStyle resolveStyle(const PresentationSettings& s, const ViewContext& view, const std::string& memberId);

}  // namespace rcd::io
