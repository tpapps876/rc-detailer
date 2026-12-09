#include "rcd/io/presentation.hpp"

#include <algorithm>
#include <map>
#include <tuple>

namespace rcd::io {

const char* toString(PresentationStyle s) {
    switch (s) {
        case PresentationStyle::AllBars: return "AllBars";
        case PresentationStyle::SingleLine: return "SingleLine";
        case PresentationStyle::Typical: return "Typical";
        case PresentationStyle::BarRange: return "BarRange";
        case PresentationStyle::SectionOnly: return "SectionOnly";
    }
    return "?";
}

std::optional<PresentationStyle> parsePresentationStyle(const std::string& s) {
    if (s == "AllBars") return PresentationStyle::AllBars;
    if (s == "SingleLine") return PresentationStyle::SingleLine;
    if (s == "Typical") return PresentationStyle::Typical;
    if (s == "BarRange") return PresentationStyle::BarRange;
    if (s == "SectionOnly") return PresentationStyle::SectionOnly;
    return std::nullopt;
}

PresentationStyle resolveStyle(const PresentationSettings& s, const ViewContext& view, const std::string& memberId) {
    if (auto it = s.members.find(memberId); it != s.members.end()) return it->second;
    if (auto it = s.views.find(view.viewId); it != s.views.end()) return it->second;
    if (auto it = s.sheets.find(view.sheetId); !view.sheetId.empty() && it != s.sheets.end()) return it->second;
    return s.project;
}

Vec3 barMidpoint(const Bar& b) {
    Vec3 lo = b.path.front(), hi = b.path.front();
    for (const auto& p : b.path) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
    return (lo + hi) * 0.5;
}

std::vector<std::vector<const Bar*>> typicalSets(const std::vector<const Bar*>& bars) {
    std::map<std::tuple<std::string, std::string, std::string>, std::vector<const Bar*>> sets;
    for (const auto* b : bars)
        if (!b->path.empty()) sets[{b->memberId, b->mark, b->hostPourId}].push_back(b);
    std::vector<std::vector<const Bar*>> out;
    for (auto& [key, set] : sets) {
        std::sort(set.begin(), set.end(), [](const Bar* a, const Bar* b) {
            const Vec3 pa = barMidpoint(*a), pb = barMidpoint(*b);
            return std::tie(pa.x, pa.y, pa.z, a->id) < std::tie(pb.x, pb.y, pb.z, b->id);
        });
        out.push_back(std::move(set));
    }
    return out;
}

}  // namespace rcd::io
