#pragma once
// Engine facade: model in, detailed + hosted + marked bars out.
// This is the only entry point the UI, CLI and (later) the Revit add-in call.
#include <map>
#include <string>
#include <vector>

#include "rcd/log.hpp"
#include "rcd/model.hpp"
#include "rcd/systems/recognition.hpp"

namespace rcd {

struct MemberSummary {
    double lapLength = 0;
    std::vector<double> spliceLevels;
};

struct DetailingRun {
    std::vector<ConcreteElement> elements;
    std::vector<Pour> pours;  // in casting order, built from the model's recipe
    std::vector<Bar> bars;
    std::vector<CastInItem> castIns;  // with their pour assigned
    std::vector<Issue> issues;
    std::map<std::string, MemberSummary> members;
    std::vector<systems::SystemMatch> systems;  // construction systems found, per element
};

// The model as the engine details it: elements recognised as part of a construction system get
// the system's members and default designs (systems::withTemplates), round columns' elements get
// their cylinder (when the host sent no shape), and a wall element made of several straight legs
// (an L or T in one element) becomes one wall member per leg (`<id>/1`, `<id>/2`, ... with `leg`
// set). Idempotent.
// runDetailing applies it; front ends that draw or export a run use it too.
Model normalised(const Model& model);

// Throws std::invalid_argument if the pour recipe is invalid.
// `log` receives each stage (pours, each member, hosting, marks, checks) with counts and timings;
// a stage left by an exception is logged as failed, naming the member being detailed.
DetailingRun runDetailing(const Model& model, const Logger& log = {});

// A first pour recipe for the model's elements (hosting::proposePours, with the kicker height and
// wall lift from the model's standard), for the user to review and edit. The model's own recipe
// is ignored. Replaying it on the same elements never throws.
std::vector<PourOp> proposePours(const Model& model, const Logger& log = {});

}  // namespace rcd
