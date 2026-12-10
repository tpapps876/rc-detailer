// rcd: command-line front end.
//   rcd [--model model.json | --example column|beam|wall] [--out dir]   run detailing
//       [--previous result.json]   mark clash findings new / active / resolved against that run
//   rcd [--example column|beam|wall] --write-example model.json         write an example as rcd.model/1 JSON
//   rcd [--model model.json | --example ...] --propose-pours out.json    the model with the engine's proposed
//                                                                       pour recipe in place of its own
//   rcd project ...                                                     project file (see project_command.cpp)
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#include "cli_common.hpp"
#include "rcd/exchange/json_io.hpp"
#ifdef RCD_WITH_PROJECT
#include "project_command.hpp"
#endif

namespace fs = std::filesystem;

namespace {

int usage() {
    std::cerr << "usage: rcd [--model model.json | --example column|beam|wall] [--out dir]\n"
                 "           [--style AllBars|SingleLine|Typical|BarRange|SectionOnly] [--previous result.json]\n"
                 "       rcd [--example column|beam|wall] --write-example model.json\n"
                 "       rcd [--model model.json | --example column|beam|wall] --propose-pours out.json\n"
#ifdef RCD_WITH_PROJECT
                 "       rcd project help\n"
#endif
        ;
    return 1;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const std::vector<std::string> args(argv + 1, argv + argc);
#ifdef RCD_WITH_PROJECT
        if (!args.empty() && args[0] == "project")
            return rcd::cli::projectCommand({args.begin() + 1, args.end()});
#endif
        fs::path modelPath, outDir = "out", examplePath, previousPath, proposePath;
        std::string exampleName = "column", styleOverride;
        for (std::size_t i = 0; i < args.size(); ++i) {
            const std::string& a = args[i];
            if (i + 1 >= args.size()) return usage();
            if (a == "--model") modelPath = args[++i];
            else if (a == "--out") outDir = args[++i];
            else if (a == "--write-example") examplePath = args[++i];
            else if (a == "--example") exampleName = args[++i];
            else if (a == "--style") styleOverride = args[++i];
            else if (a == "--previous") previousPath = args[++i];
            else if (a == "--propose-pours") proposePath = args[++i];
            else return usage();
        }

        if (!examplePath.empty()) {
            rcd::cli::writeFile(examplePath, rcd::exchange::modelToJson(rcd::cli::example(exampleName)));
            std::cout << "Wrote " << examplePath << "\n";
            return 0;
        }

        const std::string modelText = modelPath.empty() ? "" : rcd::cli::readFile(modelPath);
        rcd::Model model = modelPath.empty() ? rcd::cli::example(exampleName) : rcd::cli::readModel(modelText);
        if (!proposePath.empty()) {
            model.pourRecipe = rcd::proposePours(model);
            std::string out = rcd::exchange::modelToJson(model);
            if (!modelText.empty()) {  // keep the sections modelToJson does not hold
                out = rcd::exchange::withPresentation(out, rcd::exchange::presentationFromJson(modelText));
                if (const auto drawings = rcd::exchange::drawingSetFromJson(modelText))
                    out = rcd::exchange::withDrawingSet(out, *drawings);
            }
            rcd::cli::writeFile(proposePath, out);
            std::cout << "Wrote " << proposePath << " (" << model.pourRecipe.size() << " pour steps)\n";
            return 0;
        }
        if (!previousPath.empty())
            model.clashRules.previousKeys = rcd::exchange::openFindingKeysFromResult(rcd::cli::readFile(previousPath));
        return rcd::cli::exitCodeOf(rcd::cli::runAndWrite(model, modelText, outDir, styleOverride));
    } catch (const std::exception& e) {
        std::cerr << "rcd: " << e.what() << "\n";
        return 1;
    }
}
