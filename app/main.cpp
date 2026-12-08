// rcd: command-line front end.
//   rcd [--model model.json | --example column|beam|wall] [--out dir]   run detailing
//       [--previous result.json]   mark clash findings new / active / resolved against that run
//   rcd [--example column|beam|wall] --write-example model.json         write an example as rcd.model/1 JSON
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "rcd/engine.hpp"
#include "rcd/examples/beam_frame.hpp"
#include "rcd/examples/two_storey_column.hpp"
#include "rcd/examples/wall_slab.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd/io/drawing_set.hpp"
#include "rcd/io/pour_view_svg.hpp"
#include "rcd/io/schedule.hpp"
#include "rcd/io/svg_elevation.hpp"

namespace fs = std::filesystem;

namespace {

std::string readFile(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot open " + p.string());
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

void writeFile(const fs::path& p, const std::string& text) {
    std::ofstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot write " + p.string());
    f << text;
}

int usage() {
    std::cerr << "usage: rcd [--model model.json | --example column|beam|wall] [--out dir]\n"
                 "           [--style AllBars|SingleLine|Typical] [--previous result.json]\n"
                 "       rcd [--example column|beam|wall] --write-example model.json\n";
    return 1;
}

rcd::Model example(const std::string& name) {
    if (name == "column") return rcd::examples::twoStoreyColumn();
    if (name == "beam") return rcd::examples::beamFrame();
    if (name == "wall") return rcd::examples::wallSlab();
    throw std::runtime_error("Unknown example: " + name + " (column, beam, wall)");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        fs::path modelPath, outDir = "out", examplePath, previousPath;
        std::string exampleName = "column", styleOverride;
        for (int i = 1; i < argc; ++i) {
            const std::string a = argv[i];
            if (i + 1 >= argc) return usage();
            if (a == "--model") modelPath = argv[++i];
            else if (a == "--out") outDir = argv[++i];
            else if (a == "--write-example") examplePath = argv[++i];
            else if (a == "--example") exampleName = argv[++i];
            else if (a == "--style") styleOverride = argv[++i];
            else if (a == "--previous") previousPath = argv[++i];
            else return usage();
        }

        if (!examplePath.empty()) {
            writeFile(examplePath, rcd::exchange::modelToJson(example(exampleName)));
            std::cout << "Wrote " << examplePath << "\n";
            return 0;
        }

        const std::string modelText = modelPath.empty() ? "" : readFile(modelPath);
        rcd::Model model = modelPath.empty() ? example(exampleName) : rcd::exchange::modelFromJson(modelText);
        if (!previousPath.empty())
            model.clashRules.previousKeys = rcd::exchange::openFindingKeysFromResult(readFile(previousPath));
        rcd::io::PresentationSettings presentation =
            modelPath.empty() ? rcd::io::PresentationSettings{} : rcd::exchange::presentationFromJson(modelText);
        if (!styleOverride.empty()) {
            const auto s = rcd::io::parsePresentationStyle(styleOverride);
            if (!s) throw std::runtime_error("Unknown style: " + styleOverride + " (AllBars, SingleLine, Typical)");
            presentation.project = *s;
        }
        const rcd::DetailingRun run = rcd::runDetailing(model);
        const auto rows = rcd::io::buildSchedule(run, model.standard.lengthRounding);

        fs::create_directories(outDir);
        {
            std::ostringstream s;
            rcd::io::writeScheduleCsv(s, rows);
            writeFile(outDir / "schedule.csv", s.str());
        }
        {
            std::ostringstream s;
            rcd::io::writePourCards(s, run, rows);
            writeFile(outDir / "pour_cards.txt", s.str());
        }
        for (const auto& c : model.columns) {
            std::ostringstream s;
            rcd::io::writeColumnElevationSvg(s, run, c.column, presentation);
            writeFile(outDir / (c.column.id + "_elevation.svg"), s.str());
        }

        fs::create_directories(outDir / "pour_views");
        for (const auto& p : run.pours) {
            std::ostringstream s;
            rcd::io::writePourViewSvg(s, run, p.id, {}, presentation);
            writeFile(outDir / "pour_views" / (std::to_string(p.sequence) + "_" + p.id + ".svg"), s.str());
        }

        // Sheets: the model's drawing set, or one sheet per pour plus a column sheet.
        const auto saved = modelPath.empty() ? std::nullopt : rcd::exchange::drawingSetFromJson(modelText);
        const rcd::io::DrawingSet drawings = saved ? *saved : rcd::io::defaultDrawingSet(run, model);
        for (const auto& problem : rcd::io::validateDrawingSet(drawings, run, model))
            std::cerr << "Drawings: " << problem << "\n";
        writeFile(outDir / "result.json", rcd::exchange::resultToJson(run, model, drawings, presentation));
        fs::create_directories(outDir / "sheets");
        for (const auto& sheet : drawings.sheets) {
            std::ostringstream s;
            rcd::io::writeSheetSvg(s, run, model, sheet, presentation);
            writeFile(outDir / "sheets" / (sheet.id + ".svg"), s.str());
        }

        rcd::io::writePourCards(std::cout, run, rows);
        rcd::io::writeIssues(std::cout, run.issues);
        std::cout << "\nWrote result.json, schedule.csv, pour_cards.txt, elevation, pour view and sheet SVGs to "
                  << outDir << "\n";

        const bool errors = std::any_of(run.issues.begin(), run.issues.end(),
                                        [](const rcd::Issue& i) { return i.severity == rcd::Severity::Error; });
        return errors ? 2 : 0;
    } catch (const std::exception& e) {
        std::cerr << "rcd: " << e.what() << "\n";
        return 1;
    }
}
