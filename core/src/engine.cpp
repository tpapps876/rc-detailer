#include "rcd/engine.hpp"

#include <algorithm>
#include <iterator>
#include <map>

#include "rcd/checks/bar_checks.hpp"
#include "rcd/checks/clash.hpp"
#include "rcd/detailing/beam_detailer.hpp"
#include "rcd/detailing/column_detailer.hpp"
#include "rcd/detailing/junctions.hpp"
#include "rcd/detailing/slab_detailer.hpp"
#include "rcd/detailing/wall_detailer.hpp"
#include "rcd/detailing/marking.hpp"
#include "rcd/hosting/export_host.hpp"
#include "rcd/hosting/pour_builder.hpp"
#include "rcd/hosting/pour_hosting.hpp"
#include "rcd/hosting/pour_relations.hpp"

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
        const auto head = detailing::slabTopMatAt(col.x, col.y, col.zTop, model.slabs, model.elements);
        auto detail = detailing::detailColumn(col, design, run.pours, model.standard, head);
        run.members[col.id] = {detail.lapLength, detail.spliceLevels};
        std::move(detail.bars.begin(), detail.bars.end(), std::back_inserter(run.bars));
        run.issues.insert(run.issues.end(), detail.issues.begin(), detail.issues.end());
    }
    for (const auto& slab : model.slabs) {
        auto detail = detailing::detailSlab(slab, model.elements, run.pours, model.standard);
        std::move(detail.bars.begin(), detail.bars.end(), std::back_inserter(run.bars));
        run.issues.insert(run.issues.end(), detail.issues.begin(), detail.issues.end());
    }
    for (const auto& wall : model.walls) {
        auto detail = detailing::detailWall(wall, model.elements, run.pours, model.standard);
        run.members[wall.id] = {detail.lapVertical, detail.spliceLevels};
        std::move(detail.bars.begin(), detail.bars.end(), std::back_inserter(run.bars));
        run.issues.insert(run.issues.end(), detail.issues.begin(), detail.issues.end());
    }
    for (const auto& beam : model.beams) {
        std::optional<detailing::SlabTopMat> slabOver;
        for (const auto& e : model.elements)
            if (e.id == beam.elementId)
                slabOver = detailing::slabTopMatAt((e.box.min.x + e.box.max.x) / 2, (e.box.min.y + e.box.max.y) / 2,
                                                   e.box.max.z, model.slabs, model.elements);
        auto detail = detailing::detailBeam(beam, model.elements, run.pours, model.standard, slabOver);
        run.members[beam.id] = {detail.lapBottom, {}};
        std::move(detail.bars.begin(), detail.bars.end(), std::back_inserter(run.bars));
        run.issues.insert(run.issues.end(), detail.issues.begin(), detail.issues.end());
    }

    // 2. Host every bar in the pour it is cast in, then check the sequence.
    hosting::assignHosts(run.bars, run.pours);
    auto seq = hosting::checkSequencing(run.bars, run.pours);
    run.issues.insert(run.issues.end(), seq.begin(), seq.end());

    // 3. Cast-in items: place in pours, check against bars.
    run.castIns = model.castIns;
    auto castIssues = hosting::assignCastInPours(run.castIns, run.pours);
    run.issues.insert(run.issues.end(), castIssues.begin(), castIssues.end());

    // 4. Export host (one source element per bar, for Revit/IFC).
    std::map<std::string, std::string> elementOf;  // member -> its element
    for (const auto& c : model.columns) elementOf[c.column.id] = c.column.elementId;
    for (const auto& b : model.beams) elementOf[b.id] = b.elementId;
    for (const auto& s : model.slabs) elementOf[s.id] = s.elementId;
    for (const auto& w : model.walls) elementOf[w.id] = w.elementId;
    for (auto& bar : run.bars) {
        const std::string preferred = elementOf.count(bar.memberId) ? elementOf[bar.memberId] : "";
        std::vector<std::string> candidates;
        for (const auto& p : run.pours)
            if (p.id == bar.hostPourId) candidates = p.sourceElements;
        bar.sourceElementId = hosting::sourceElementHost(bar, model.elements, candidates, preferred);
    }

    // 5. Marks, then clash checks (messages quote marks).
    auto markIssues = detailing::assignMarks(run.bars, model.detailGroups);
    run.issues.insert(run.issues.end(), markIssues.begin(), markIssues.end());
    auto clashes = checks::castInClashes(run.bars, run.castIns);
    run.issues.insert(run.issues.end(), clashes.begin(), clashes.end());
    auto stock = checks::stockLength(run.bars, model.standard.stockLength);
    run.issues.insert(run.issues.end(), stock.begin(), stock.end());
    return run;
}

}  // namespace rcd
