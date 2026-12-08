#pragma once
#include <string>
#include <vector>

namespace rcd::cli {

// `rcd project <verb> <file> ...`: create a project file, store its model, run it (recording
// the run and feeding the last run's open findings back in), list runs, compare runs.
int projectCommand(const std::vector<std::string>& args);

}  // namespace rcd::cli
