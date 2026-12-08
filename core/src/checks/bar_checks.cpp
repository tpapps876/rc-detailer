#include "rcd/checks/bar_checks.hpp"

#include "rcd/codes/bs8666.hpp"

namespace rcd::checks {

std::vector<Issue> stockLength(const std::vector<Bar>& bars, double stock) {
    std::vector<Issue> issues;
    for (const auto& b : bars) {
        const double len = bs8666::totalLength(b.shape, b.dia);
        if (len > stock)
            issues.push_back({Severity::Warning, b.memberId,
                              "Bar " + b.id + " is " + std::to_string(static_cast<int>(len)) +
                                  " mm, longer than stock length " + std::to_string(static_cast<int>(stock))});
    }
    return issues;
}

}  // namespace rcd::checks
