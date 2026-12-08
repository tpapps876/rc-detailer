#include "rcd/detailing/marking.hpp"

#include <cstdio>
#include <map>
#include <tuple>

namespace rcd::detailing {

void assignMarks(std::vector<Bar>& bars) {
    using Key = std::tuple<std::string, int, std::string, std::array<double, 5>>;
    std::map<std::string, std::map<Key, std::string>> perMember;
    for (auto& bar : bars) {
        auto& marks = perMember[bar.memberId];
        const Key key{toString(bar.role), bar.dia, bar.shape.code, bar.shape.dims};
        auto it = marks.find(key);
        if (it == marks.end()) {
            char buf[8];
            std::snprintf(buf, sizeof buf, "%02zu", marks.size() + 1);
            it = marks.emplace(key, bar.memberId + "/" + buf).first;
        }
        bar.mark = it->second;
    }
}

}  // namespace rcd::detailing
