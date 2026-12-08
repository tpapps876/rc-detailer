#include "rcd/io/presentation.hpp"

namespace rcd::io {

const char* toString(PresentationStyle s) {
    switch (s) {
        case PresentationStyle::AllBars: return "AllBars";
        case PresentationStyle::SingleLine: return "SingleLine";
        case PresentationStyle::Typical: return "Typical";
    }
    return "?";
}

std::optional<PresentationStyle> parsePresentationStyle(const std::string& s) {
    if (s == "AllBars") return PresentationStyle::AllBars;
    if (s == "SingleLine") return PresentationStyle::SingleLine;
    if (s == "Typical") return PresentationStyle::Typical;
    return std::nullopt;
}

PresentationStyle resolveStyle(const PresentationSettings& s, const ViewContext& view, const std::string& memberId) {
    if (auto it = s.members.find(memberId); it != s.members.end()) return it->second;
    if (auto it = s.views.find(view.viewId); it != s.views.end()) return it->second;
    if (auto it = s.sheets.find(view.sheetId); !view.sheetId.empty() && it != s.sheets.end()) return it->second;
    return s.project;
}

}  // namespace rcd::io
