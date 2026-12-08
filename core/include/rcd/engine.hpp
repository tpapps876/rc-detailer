#pragma once
// Engine facade: model in, detailed + hosted + marked bars out.
// This is the only entry point the UI, CLI and (later) the Revit add-in call.
#include <map>
#include <string>
#include <vector>

#include "rcd/model.hpp"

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
};

// Throws std::invalid_argument if the pour recipe is invalid.
DetailingRun runDetailing(const Model& model);

}  // namespace rcd
