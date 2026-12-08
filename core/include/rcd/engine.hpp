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
    std::vector<Pour> pours;  // in casting order
    std::vector<Bar> bars;
    std::vector<Issue> issues;
    std::map<std::string, MemberSummary> members;
};

DetailingRun runDetailing(const Model& model);

}  // namespace rcd
