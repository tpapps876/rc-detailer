#include "rcd/engine.hpp"

#include <algorithm>
#include <iterator>
#include <map>

#include "rcd/checks/bar_checks.hpp"
#include "rcd/checks/clash.hpp"
#include "rcd/checks/cover.hpp"
#include "rcd/detailing/beam_detailer.hpp"
#include "rcd/detailing/clash_resolver.hpp"
#include "rcd/detailing/column_detailer.hpp"
#include "rcd/detailing/junctions.hpp"
#include "rcd/detailing/slab_detailer.hpp"
#include "rcd/detailing/wall_detailer.hpp"
#include "rcd/detailing/marking.hpp"
#include "rcd/detailing/overrides.hpp"
#include "rcd/hosting/export_host.hpp"
#include "rcd/hosting/pour_builder.hpp"
#include "rcd/hosting/pour_hosting.hpp"
#include "rcd/hosting/pour_relations.hpp"

namespace rcd {
namespace {

// All concrete cast (every pour) less the openings.
checks::Concrete concreteOf(const DetailingRun& run, const Model& model) {
    checks::Concrete c;
    for (const auto& p : run.pours) {
        const auto& pieces = p.solid.pieces();
        c.solid.insert(c.solid.end(), pieces.begin(), pieces.end());
    }
    for (const auto& o : model.openings) c.voids.push_back(o.box);
    return c;
}

// Nominal cover (to the outermost bar) of each designed member. Slabs: the lesser face.
std::map<std::string, double> nominalCovers(const Model& model) {
    std::map<std::string, double> covers;
    for (const auto& c : model.columns) covers[c.column.id] = c.design.cover;
    for (const auto& b : model.beams) covers[b.id] = b.design.cover;
    for (const auto& s : model.slabs) covers[s.id] = std::min(s.design.coverBottom, s.design.coverTop);
    for (const auto& w : model.walls) covers[w.id] = w.design.cover;
    return covers;
}

}  // namespace

Model normalised(const Model& in) {
    Model m = in;
    // Round columns: the element is the cylinder (an inscribed 32-gon) unless the host sent a shape.
    for (const auto& c : m.columns) {
        if (!c.column.round()) continue;
        for (auto& e : m.elements)
            if (e.id == c.column.elementId && e.shape.empty())
                e.shape = Solid({roundPiece(c.column.x, c.column.y, c.column.diameter / 2, e.box.min.z, e.box.max.z)});
    }
    // Walls whose element is several boxes (straight legs): one member per leg.
    std::vector<WallInput> walls;
    for (const auto& w : m.walls) {
        const auto el = std::find_if(m.elements.begin(), m.elements.end(),
                                     [&](const ConcreteElement& e) { return e.id == w.elementId; });
        if (w.leg || el == m.elements.end() || el->shape.pieces().size() < 2 || !el->shape.isBoxes()) {
            walls.push_back(w);
            continue;
        }
        int i = 0;
        for (const auto& piece : el->shape.pieces()) {
            WallInput leg = w;
            leg.id = w.id + "/" + std::to_string(++i);
            leg.leg = piece.bounds();
            walls.push_back(std::move(leg));
        }
    }
    m.walls = std::move(walls);
    return m;
}

DetailingRun runDetailing(const Model& input) {
    const Model model = normalised(input);
    DetailingRun run;
    run.elements = model.elements;
    {
        hosting::PourBuilder pb(model.elements);
        for (const auto& op : model.pourRecipe) pb.apply(op);
        run.pours = pb.build();
        run.issues = pb.overlaps();
    }

    {
        auto overrideIssues = detailing::checkJunctionOverrides(model);
        run.issues.insert(run.issues.end(), overrideIssues.begin(), overrideIssues.end());
    }

    // 1. Generate bars per member (rules only; no hosting yet).
    for (const auto& c : model.columns) {
        const auto& [col, design] = c;
        const auto ctx = detailing::columnContext(c, model);
        auto detail = detailing::detailColumn(col, design, run.pours, model.standard, ctx);
        run.members[col.id] = {detail.lapLength, detail.spliceLevels};
        std::move(detail.bars.begin(), detail.bars.end(), std::back_inserter(run.bars));
        run.issues.insert(run.issues.end(), detail.issues.begin(), detail.issues.end());
    }
    for (const auto& slab : model.slabs) {
        const auto ctx = detailing::slabContext(slab, model);
        auto detail = detailing::detailSlab(slab, model.elements, run.pours, model.standard, ctx);
        std::move(detail.bars.begin(), detail.bars.end(), std::back_inserter(run.bars));
        run.issues.insert(run.issues.end(), detail.issues.begin(), detail.issues.end());
    }
    for (const auto& wall : model.walls) {
        const auto ctx = detailing::wallContext(wall, model);
        auto detail = detailing::detailWall(wall, model.elements, run.pours, model.standard, ctx);
        run.members[wall.id] = {detail.lapVertical, detail.spliceLevels};
        std::move(detail.bars.begin(), detail.bars.end(), std::back_inserter(run.bars));
        run.issues.insert(run.issues.end(), detail.issues.begin(), detail.issues.end());
    }
    for (const auto& beam : model.beams) {
        const auto ctx = detailing::beamContext(beam, model);
        auto detail = detailing::detailBeam(beam, model.elements, run.pours, model.standard, ctx);
        run.members[beam.id] = {detail.lapBottom, {}};
        std::move(detail.bars.begin(), detail.bars.end(), std::back_inserter(run.bars));
        run.issues.insert(run.issues.end(), detail.issues.begin(), detail.issues.end());
    }

    // 1b. The engineer's edits from the host app (moves, sizes, removals).
    {
        auto edits = detailing::applyOverrides(run.bars, model.barOverrides);
        run.issues.insert(run.issues.end(), edits.begin(), edits.end());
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
    const auto concrete = concreteOf(run, model);
    const auto covers = nominalCovers(model);
    const auto keepOuts = checks::keepOuts(run.castIns, model.obstructions, model.clashRules);
    if (model.standard.autoResolveClashes) {
        detailing::ClashResolveOptions opt;
        opt.maxLinkShift = model.standard.maxLinkShift;
        opt.maxCastInShift = model.standard.maxCastInShift;
        opt.crank = model.standard.crankClashes;
        opt.crankSlope = model.standard.crankSlope;
        opt.barTolerance = model.clashRules.barTolerance;
        auto fixes = detailing::resolveClashes(run.bars, keepOuts, concrete, covers, detailing::memberPriority(model), opt);
        run.issues.insert(run.issues.end(), fixes.begin(), fixes.end());
    }
    auto clashes = checks::keepOutClashes(run.bars, keepOuts);
    run.issues.insert(run.issues.end(), clashes.begin(), clashes.end());
    auto barClashes = checks::barClashes(run.bars, model.clashRules.barTolerance);
    run.issues.insert(run.issues.end(), barClashes.begin(), barClashes.end());
    auto cover = checks::concreteCover(run.bars, concrete, covers);
    run.issues.insert(run.issues.end(), cover.begin(), cover.end());
    checks::applyApprovals(run.issues, model.clashRules.approved);
    checks::trackFindings(run.issues, model.clashRules.previousKeys);
    auto stock = checks::stockLength(run.bars, model.standard.stockLength);
    run.issues.insert(run.issues.end(), stock.begin(), stock.end());
    return run;
}

}  // namespace rcd
