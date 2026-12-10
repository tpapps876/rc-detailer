#pragma once
// Shared by the rcd CLI commands: files, examples, and writing a run's outputs to a folder.
#include <filesystem>
#include <string>

#include "rcd/engine.hpp"

namespace rcd::cli {

std::string readFile(const std::filesystem::path& p);
void writeFile(const std::filesystem::path& p, const std::string& text);

// Reads model JSON, turning element breps into pieces when built with Open CASCADE
// (RCD_WITH_OCCT); otherwise, or when a solid has curved faces, the element stays its box and a
// warning is printed.
Model readModel(const std::string& modelText);

// Built-in example model by name (column, beam, wall); throws for anything else.
Model example(const std::string& name);

// Runs `model` and writes result.json, run.log (the engine log), schedule, pour cards, elevations, pour views and sheets
// to `outDir`. `modelText` is the model document (empty for an example): its presentation and
// drawing set are used. Prints pour cards and issues; returns the run.
DetailingRun runAndWrite(const Model& model, const std::string& modelText, const std::filesystem::path& outDir,
                         const std::string& styleOverride);

// 2 if the run has errors, else 0: the CLI exit code.
int exitCodeOf(const DetailingRun& run);

}  // namespace rcd::cli
