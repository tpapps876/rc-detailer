#include "rcd/engine.hpp"

#include <algorithm>
#include <iterator>

#include "rcd/detailing/column_detailer.hpp"
#include "rcd/detailing/marking.hpp"
#include "rcd/hosting/export_host.hpp"
#include "rcd/hosting/pour_builder.hpp"
#include "rcd/hosting/pour_hosting.hpp"

namespace rcd {

DetailingRun runDetailing(const Model& model) {
    DetailingRun run;
    run.elements = model.elements;
    {
        hosting::PourBuilder pb(model.elements);
        for (const auto& op : model.pourRecipe) pb.apply(op);
        run.pours = pb.build();
        run.issues = pb.overlaps();
    }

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

    // 3. Export host (one source element per bar, for Revit/IFC).
    for (auto& bar : run.bars) {
        std::string preferred;
        for (const auto& c : model.columns)
            if (c.column.id == bar.memberId) preferred = c.column.elementId;
        std::vector<std::string> candidates;
        for (const auto& p : run.pours)
            if (p.id == bar.hostPourId) candidates = p.sourceElements;
        bar.sourceElementId = hosting::sourceElementHost(bar, model.elements, candidates, preferred);
    }

    // 4. Marks.
    auto markIssues = detailing::assignMarks(run.bars, model.detailGroups);
    run.issues.insert(run.issues.end(), markIssues.begin(), markIssues.end());
    return run;
}

}  // namespace rcd
