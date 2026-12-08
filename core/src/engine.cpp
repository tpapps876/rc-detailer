#include "rcd/engine.hpp"

#include <algorithm>

#include "rcd/detailing/column_detailer.hpp"
#include "rcd/detailing/marking.hpp"
#include "rcd/hosting/pour_hosting.hpp"

namespace rcd {

DetailingRun runDetailing(const Model& model) {
    DetailingRun run;
    run.pours = model.pours;
    std::stable_sort(run.pours.begin(), run.pours.end(),
                     [](const Pour& a, const Pour& b) { return a.sequence < b.sequence; });

    // 1. Generate bars per member (rules only; no hosting yet).
    for (const auto& [col, design] : model.columns) {
        auto detail = detailing::detailColumn(col, design, run.pours, model.standard);
        run.members[col.id] = {detail.lapLength, detail.spliceLevels};
        std::move(detail.bars.begin(), detail.bars.end(), std::back_inserter(run.bars));
        run.issues.insert(run.issues.end(), detail.issues.begin(), detail.issues.end());
    }

    // 2. Host every bar in the pour it is cast in, then check the sequence.
    hosting::assignHosts(run.bars, run.pours);
    auto seq = hosting::checkSequencing(run.bars, run.pours);
    run.issues.insert(run.issues.end(), seq.begin(), seq.end());

    // 3. Marks.
    detailing::assignMarks(run.bars);
    return run;
}

}  // namespace rcd
