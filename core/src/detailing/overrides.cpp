#include "rcd/detailing/overrides.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <sstream>
#include <string>

#include "rcd/codes/bs8666.hpp"

namespace rcd::detailing {
namespace {

// Shape for the bar at its new size, or nullopt where the shape cannot be redone from the bar.
std::optional<BarShape> resized(const Bar& bar, int dia) {
    const auto& code = bar.shape.code;
    if ((code == "00" || code == "11" || code == "21") && bar.path.size() >= 2 && bar.path.size() <= 4)
        return bs8666::shapeFromPath(bar.path, dia);
    if (code == "51") {
        // Closed link: the centreline stays, so each external dimension grows by the change in size.
        const double d = dia - bar.dia;
        return bs8666::closedLink(bar.shape.dims[0] + d, bar.shape.dims[1] + d, dia);
    }
    return std::nullopt;
}

std::string mm(Vec3 v) {
    std::ostringstream s;
    s << "(" << std::lround(v.x) << ", " << std::lround(v.y) << ", " << std::lround(v.z) << ")";
    return s.str();
}

}  // namespace

std::vector<Issue> applyOverrides(std::vector<Bar>& bars, const std::vector<BarOverride>& overrides) {
    std::vector<Issue> issues;
    std::vector<std::string> removed;
    for (const auto& o : overrides) {
        const auto it = std::find_if(bars.begin(), bars.end(), [&](const Bar& b) { return b.id == o.barId; });
        if (it == bars.end()) {
            issues.push_back({Severity::Warning, "",
                              "Override (" + std::string(toString(o.edit)) + ") for bar " + o.barId +
                                  " is stale: the bar is no longer generated. Check it and clear it",
                              {o.barId}});
            continue;
        }
        Bar& bar = *it;
        switch (o.edit) {
            case BarEdit::Remove:
                removed.push_back(bar.id);
                issues.push_back({Severity::Info, bar.memberId, "Bar " + bar.id + " removed by the engineer", {bar.id}});
                break;
            case BarEdit::Move:
                for (auto& p : bar.path) p = p + o.offset;
                bar.userEdited = true;
                issues.push_back({Severity::Info, bar.memberId, "Bar " + bar.id + " moved " + mm(o.offset) + " by the engineer",
                                  {bar.id}});
                break;
            case BarEdit::Diameter: {
                if (!bs8666::standardSize(o.dia)) {
                    issues.push_back({Severity::Warning, bar.memberId,
                                      "Override for bar " + bar.id + ": H" + std::to_string(o.dia) +
                                          " is not a standard size (BS 8666); not applied",
                                      {bar.id}});
                    break;
                }
                const auto shape = resized(bar, o.dia);
                std::string msg = "Bar " + bar.id + " changed H" + std::to_string(bar.dia) + " to H" +
                                  std::to_string(o.dia) + " by the engineer";
                if (shape) bar.shape = *shape;
                else msg += "; shape " + bar.shape.code + " dimensions kept, check the schedule";
                bar.dia = o.dia;
                bar.userEdited = true;
                issues.push_back({shape ? Severity::Info : Severity::Warning, bar.memberId, msg, {bar.id}});
                break;
            }
        }
    }
    std::erase_if(bars, [&](const Bar& b) { return std::find(removed.begin(), removed.end(), b.id) != removed.end(); });
    return issues;
}

}  // namespace rcd::detailing
