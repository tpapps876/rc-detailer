// rcd: command-line front end. Runs the example model and writes outputs.
// Usage: rcd [output-dir]
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

#include "rcd/engine.hpp"
#include "rcd/examples/two_storey_column.hpp"
#include "rcd/io/schedule.hpp"
#include "rcd/io/svg_elevation.hpp"

namespace fs = std::filesystem;

int main(int argc, char** argv) {
    try {
        const fs::path outDir = argc > 1 ? fs::path(argv[1]) : fs::path("out");
        fs::create_directories(outDir);

        const rcd::Model model = rcd::examples::twoStoreyColumn();
        const rcd::DetailingRun run = rcd::runDetailing(model);
        const auto rows = rcd::io::buildSchedule(run, model.standard.lengthRounding);

        std::ofstream(outDir / "schedule.csv") << [&] {
            std::ostringstream s;
            rcd::io::writeScheduleCsv(s, rows);
            return s.str();
        }();
        {
            std::ofstream f(outDir / "pour_cards.txt");
            rcd::io::writePourCards(f, run, rows);
        }
        for (const auto& c : model.columns) {
            std::ofstream f(outDir / (c.column.id + "_elevation.svg"));
            rcd::io::writeColumnElevationSvg(f, run, c.column);
        }

        rcd::io::writePourCards(std::cout, run, rows);
        rcd::io::writeIssues(std::cout, run.issues);
        std::cout << "\nWrote schedule.csv, pour_cards.txt and elevation SVGs to " << outDir << "\n";

        const bool errors = std::any_of(run.issues.begin(), run.issues.end(),
                                        [](const rcd::Issue& i) { return i.severity == rcd::Severity::Error; });
        return errors ? 2 : 0;
    } catch (const std::exception& e) {
        std::cerr << "rcd: " << e.what() << "\n";
        return 1;
    }
}
