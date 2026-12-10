#include "rcd/engine.hpp"

#include <algorithm>
#include <iterator>
#include <map>
#include <string>

#include "rcd/checks/bar_checks.hpp"
#include "rcd/checks/clash.hpp"
#include "rcd/checks/cover.hpp"
#include "rcd/checks/lap_checks.hpp"
#include "rcd/detailing/beam_detailer.hpp"
#include "rcd/detailing/clash_resolver.hpp"
#include "rcd/detailing/column_detailer.hpp"
#include "rcd/detailing/junctions.hpp"
#include "rcd/detailing/slab_detailer.hpp"
#include "rcd/detailing/wall_detailer.hpp"
#include "rcd/detailing/marking.hpp"
#include "rcd/detailing/pile_cap_detailer.hpp"
#include "rcd/detailing/overrides.hpp"
#include "rcd/hosting/export_host.hpp"
#include "rcd/hosting/pour_builder.hpp"
#include "rcd/hosting/pour_hosting.hpp"
#include "rcd/hosting/pour_proposal.hpp"
#include "rcd/hosting/pour_relations.hpp"
#include "rcd/systems/library.hpp"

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
    for (const auto& c : model.pileCaps) covers[c.id] = c.design.cover;
    for (const auto& p : model.piles) covers[p.id] = p.design.cover;
    return covers;
}

template <class T>
std::string count(const std::vector<T>& v, const char* what) {
    return std::to_string(v.size()) + " " + what;
}

void appendIssues(std::vector<Issue>& to, std::vector<Issue> from) {
    to.insert(to.end(), std::make_move_iterator(from.begin()), std::make_move_iterator(from.end()));
}


const ConcreteElement* elementById(const std::vector<ConcreteElement>& elements, const std::string& id) {
    const auto it = std::find_if(elements.begin(), elements.end(), [&](const ConcreteElement& e) { return e.id == id; });
    return it == elements.end() ? nullptr : &*it;
}

// The cap over a pile: a pile cap whose body the pile head reaches into or touches from below.
std::optional<detailing::CapOver> capOver(const Box3& pile, const Model& model) {
    for (const auto& cap : model.pileCaps) {
        const ConcreteElement* e = elementById(model.elements, cap.elementId);
        if (!e) continue;
        const Box3 body = systems::capBody(*e);
        const bool plan = pile.min.x < body.max.x && body.min.x < pile.max.x && pile.min.y < body.max.y &&
                          body.min.y < pile.max.y;
        if (plan && pile.max.z >= body.min.z - 1.0 && pile.max.z < body.max.z) return detailing::CapOver{cap.design, body};
    }
    return std::nullopt;
}

}  // namespace

Model normalised(const Model& in) {
    Model m = systems::withTemplates(in, systems::recognise(in));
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

DetailingRun runDetailing(const Model& input, const Logger& log) {
    const LogStage whole(log, "run");
    log.info("run", count(input.elements, "elements") + ", " + count(input.columns, "columns") + ", " +
                        count(input.beams, "beams") + ", " + count(input.slabs, "slabs") + ", " +
                        count(input.walls, "walls") + ", " + count(input.pourRecipe, "pour operations"));
    const Model model = [&] {
        const LogStage stage(log, "normalise", LogLevel::Debug);
        return normalised(input);
    }();
    DetailingRun run;
    run.elements = model.elements;
    const auto recognition = systems::recognise(model);
    run.systems = recognition.matches;
    appendIssues(run.issues, recognition.issues);
    // The company standard as it applies to a member of a construction system.
    const auto standardOf = [&](const std::string& elementId) {
        const auto* match = recognition.find(elementId);
        return systems::standardFor(match ? match->role : SystemRole::None, model.standard);
    };
    {
        const LogStage stage(log, "pours");
        hosting::PourBuilder pb(model.elements);
        for (const auto& op : model.pourRecipe) pb.apply(op);
        run.pours = pb.build();
        appendIssues(run.issues, pb.overlaps());
        log.info("pours", count(run.pours, "pours"));
    }

    appendIssues(run.issues, detailing::checkJunctionOverrides(model));

    // 1. Generate bars per member (rules only; no hosting yet). Each member is its own stage,
    //    so a failure names it.
    const auto detailed = [&](const std::string& kind, const std::string& id, auto&& detailOne) {
        const LogStage stage(log, "detail " + kind + " " + id, LogLevel::Debug);
        const auto before = run.bars.size();
        detailOne();
        log.debug(stage.name(), std::to_string(run.bars.size() - before) + " bars");
    };
    for (const auto& c : model.columns) {
        detailed("column", c.column.id, [&] {
            const auto& [col, design] = c;
            const auto ctx = detailing::columnContext(c, model);
            auto detail = detailing::detailColumn(col, design, run.pours, model.standard, ctx);
            run.members[col.id] = {detail.lapLength, detail.spliceLevels};
            std::move(detail.bars.begin(), detail.bars.end(), std::back_inserter(run.bars));
            appendIssues(run.issues, std::move(detail.issues));
        });
    }
    for (const auto& slab : model.slabs) {
        detailed("slab", slab.id, [&] {
            const auto ctx = detailing::slabContext(slab, model);
            auto detail = detailing::detailSlab(slab, model.elements, run.pours, model.standard, ctx);
            std::move(detail.bars.begin(), detail.bars.end(), std::back_inserter(run.bars));
            appendIssues(run.issues, std::move(detail.issues));
        });
    }
    for (const auto& wall : model.walls) {
        detailed("wall", wall.id, [&] {
            const auto ctx = detailing::wallContext(wall, model);
            auto detail = detailing::detailWall(wall, model.elements, run.pours, standardOf(wall.elementId), ctx);
            run.members[wall.id] = {detail.lapVertical, detail.spliceLevels};
            std::move(detail.bars.begin(), detail.bars.end(), std::back_inserter(run.bars));
            appendIssues(run.issues, std::move(detail.issues));
        });
    }
    for (const auto& beam : model.beams) {
        detailed("beam", beam.id, [&] {
            const auto ctx = detailing::beamContext(beam, model);
            auto detail = detailing::detailBeam(beam, model.elements, run.pours, model.standard, ctx);
            run.members[beam.id] = {detail.lapBottom, {}};
            std::move(detail.bars.begin(), detail.bars.end(), std::back_inserter(run.bars));
            appendIssues(run.issues, std::move(detail.issues));
        });
    }
    for (const auto& cap : model.pileCaps) {
        detailed("pile cap", cap.id, [&] {
            const ConcreteElement* e = elementById(model.elements, cap.elementId);
            if (!e) {
                run.issues.push_back({Severity::Error, cap.id, "Pile cap element " + cap.elementId + " not found"});
                return;
            }
            auto detail = detailing::detailPileCap(cap, systems::capBody(*e), standardOf(cap.elementId));
            std::move(detail.bars.begin(), detail.bars.end(), std::back_inserter(run.bars));
            appendIssues(run.issues, std::move(detail.issues));
        });
    }
    for (const auto& pile : model.piles) {
        detailed("pile", pile.id, [&] {
            const ConcreteElement* e = elementById(model.elements, pile.elementId);
            if (!e) {
                run.issues.push_back({Severity::Error, pile.id, "Pile element " + pile.elementId + " not found"});
                return;
            }
            const Box3 body = pile.body.value_or(e->box);
            auto detail = detailing::detailPile(pile, body, capOver(body, model), standardOf(pile.elementId));
            run.members[pile.id] = {detail.projection, {}};
            std::move(detail.bars.begin(), detail.bars.end(), std::back_inserter(run.bars));
            appendIssues(run.issues, std::move(detail.issues));
        });
    }
    log.info("detail", count(run.bars, "bars"));

    // 1b. The engineer's edits from the host app (moves, sizes, removals).
    if (!model.barOverrides.empty()) {
        const LogStage stage(log, "overrides");
        appendIssues(run.issues, detailing::applyOverrides(run.bars, model.barOverrides));
    }

    // 2. Host every bar in the pour it is cast in, then check the sequence.
    {
        const LogStage stage(log, "hosting");
        hosting::assignHosts(run.bars, run.pours);
        appendIssues(run.issues, hosting::checkSequencing(run.bars, run.pours));

        // 3. Cast-in items: place in pours, check against bars.
        run.castIns = model.castIns;
        appendIssues(run.issues, hosting::assignCastInPours(run.castIns, run.pours));

        // 4. Export host (one source element per bar, for Revit/IFC).
        std::map<std::string, std::string> elementOf;  // member -> its element
        for (const auto& c : model.columns) elementOf[c.column.id] = c.column.elementId;
        for (const auto& b : model.beams) elementOf[b.id] = b.elementId;
        for (const auto& s : model.slabs) elementOf[s.id] = s.elementId;
        for (const auto& w : model.walls) elementOf[w.id] = w.elementId;
        for (const auto& c : model.pileCaps) elementOf[c.id] = c.elementId;
        for (const auto& p : model.piles) elementOf[p.id] = p.elementId;
        for (auto& bar : run.bars) {
            const std::string preferred = elementOf.count(bar.memberId) ? elementOf[bar.memberId] : "";
            std::vector<std::string> candidates;
            for (const auto& p : run.pours)
                if (p.id == bar.hostPourId) candidates = p.sourceElements;
            bar.sourceElementId = hosting::sourceElementHost(bar, model.elements, candidates, preferred);
        }
    }

    // 5. Marks, then clash checks (messages quote marks).
    {
        const LogStage stage(log, "marks");
        appendIssues(run.issues, detailing::assignMarks(run.bars, model.detailGroups));
    }
    {
        const LogStage stage(log, "checks");
        const auto concrete = concreteOf(run, model);
        const auto covers = nominalCovers(model);
        const auto keepOuts = checks::keepOuts(run.castIns, model.obstructions, model.clashRules);
        if (model.standard.autoResolveClashes) {
            const LogStage resolve(log, "resolve clashes", LogLevel::Debug);
            detailing::ClashResolveOptions opt;
            opt.maxLinkShift = model.standard.maxLinkShift;
            opt.maxCastInShift = model.standard.maxCastInShift;
            opt.crank = model.standard.crankClashes;
            opt.crankSlope = model.standard.crankSlope;
            opt.barTolerance = model.clashRules.barTolerance;
            auto fixes =
                detailing::resolveClashes(run.bars, keepOuts, concrete, covers, detailing::memberPriority(model), opt);
            log.debug(resolve.name(), std::to_string(fixes.size()) + " fixes");
            appendIssues(run.issues, std::move(fixes));
        }
        appendIssues(run.issues, checks::keepOutClashes(run.bars, keepOuts));
        appendIssues(run.issues, checks::barClashes(run.bars, model.clashRules.barTolerance));
        appendIssues(run.issues, checks::concreteCover(run.bars, concrete, covers));
        appendIssues(run.issues, checks::lapFit(run.bars));
        checks::applyApprovals(run.issues, model.clashRules.approved);
        checks::trackFindings(run.issues, model.clashRules.previousKeys);
        appendIssues(run.issues, checks::stockLength(run.bars, model.standard.stockLength));
    }

    const auto bySeverity = [&](Severity s) {
        return std::to_string(std::count_if(run.issues.begin(), run.issues.end(),
                                            [s](const Issue& i) { return i.severity == s; }));
    };
    log.info("run", count(run.bars, "bars") + ", issues: " + bySeverity(Severity::Error) + " errors, " +
                        bySeverity(Severity::Warning) + " warnings, " + bySeverity(Severity::Info) + " info");
    return run;
}

std::vector<PourOp> proposePours(const Model& model, const Logger& log) {
    LogStage stage(log, "propose pours");
    auto rules = hosting::PourRules::from(model.standard);
    // Construction systems' pour rules: a lift pit's walls are cast together, lift by lift.
    std::map<std::string, std::vector<std::string>> pits;
    for (const auto& m : systems::recognise(model).matches)
        if (m.role == SystemRole::LiftPitWall && !m.instance.empty()) pits[m.instance].push_back(m.elementId);
    for (auto& [name, walls] : pits) rules.castTogether.push_back({name, std::move(walls)});
    auto recipe = hosting::proposePours(model.elements, rules);
    log.info(stage.name(), std::to_string(model.elements.size()) + " elements, " + std::to_string(recipe.size()) + " steps");
    return recipe;
}

}  // namespace rcd
