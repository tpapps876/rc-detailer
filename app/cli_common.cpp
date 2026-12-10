#include "cli_common.hpp"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

#include "rcd/examples/beam_frame.hpp"
#include "rcd/examples/two_storey_column.hpp"
#include "rcd/examples/wall_slab.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd/io/drawing_set.hpp"
#include "rcd/io/pdf_writer.hpp"
#include "rcd/io/pour_view_svg.hpp"
#include "rcd/io/schedule.hpp"
#include "rcd/io/svg_elevation.hpp"
#ifdef RCD_WITH_OCCT
#include "rcd/occt/shape.hpp"
#endif

namespace fs = std::filesystem;

namespace rcd::cli {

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

Model readModel(const std::string& modelText) {
    const exchange::BrepReader reader = [](const std::string& id, const std::string& brep,
                                           double scale) -> std::optional<Solid> {
#ifdef RCD_WITH_OCCT
        try {
            auto pieces = occt::Shape::readBrep(brep).scaled(scale).asPieces();
            if (!pieces) std::cerr << "Element " << id << ": curved faces; using its box\n";
            return pieces;
        } catch (const std::exception& e) {
            std::cerr << "Element " << id << ": " << e.what() << "; using its box\n";
            return std::nullopt;
        }
#else
        (void)brep;
        (void)scale;
        std::cerr << "Element " << id << ": real shape needs Open CASCADE (build with RCD_WITH_OCCT); using its box\n";
        return std::nullopt;
#endif
    };
    return exchange::modelFromJson(modelText, reader);
}

Model example(const std::string& name) {
    if (name == "column") return examples::twoStoreyColumn();
    if (name == "beam") return examples::beamFrame();
    if (name == "wall") return examples::wallSlab();
    throw std::runtime_error("Unknown example: " + name + " (column, beam, wall)");
}

namespace {

// Writes each engine log record as a line as it arrives, so a run that throws still leaves
// the stages up to the failure in run.log.
class StreamSink final : public LogSink {
public:
    explicit StreamSink(std::ostream& out) : out_(out) {}
    void write(const LogRecord& r) override {
        out_ << toString(r.level) << ' ' << r.stage << ": " << r.message;
        if (r.durationMs) out_ << " (" << std::fixed << std::setprecision(1) << *r.durationMs << " ms)";
        out_ << '\n' << std::flush;
    }

private:
    std::ostream& out_;
};

}  // namespace

DetailingRun runAndWrite(const Model& input, const std::string& modelText, const fs::path& outDir,
                         const std::string& styleOverride) {
    const Model model = normalised(input);  // what the run details (wall legs, round columns)
    io::PresentationSettings presentation =
        modelText.empty() ? io::PresentationSettings{} : exchange::presentationFromJson(modelText);
    if (!styleOverride.empty()) {
        const auto s = io::parsePresentationStyle(styleOverride);
        if (!s) throw std::runtime_error("Unknown style: " + styleOverride + " (AllBars, SingleLine, Typical)");
        presentation.project = *s;
    }
    fs::create_directories(outDir);
    std::ofstream logFile(outDir / "run.log");
    StreamSink logSink(logFile);
    DetailingRun run = runDetailing(model, Logger(logSink));
    const auto rows = io::buildSchedule(run, model.standard.lengthRounding);

    {
        std::ostringstream s;
        io::writeScheduleCsv(s, rows);
        writeFile(outDir / "schedule.csv", s.str());
    }
    {
        std::ostringstream s;
        io::writePourCards(s, run, rows);
        writeFile(outDir / "pour_cards.txt", s.str());
    }
    for (const auto& c : model.columns) {
        std::ostringstream s;
        io::writeColumnElevationSvg(s, run, c.column, presentation);
        writeFile(outDir / (c.column.id + "_elevation.svg"), s.str());
    }

    fs::create_directories(outDir / "pour_views");
    for (const auto& p : run.pours) {
        std::ostringstream s;
        io::writePourViewSvg(s, run, p.id, {}, presentation);
        writeFile(outDir / "pour_views" / (std::to_string(p.sequence) + "_" + p.id + ".svg"), s.str());
    }

    // Sheets: the model's drawing set, or one sheet per pour plus a column sheet.
    const auto saved = modelText.empty() ? std::nullopt : exchange::drawingSetFromJson(modelText);
    const io::DrawingSet drawings = saved ? *saved : io::defaultDrawingSet(run, model);
    for (const auto& problem : io::validateDrawingSet(drawings, run, model))
        std::cerr << "Drawings: " << problem << "\n";
    writeFile(outDir / "result.json", exchange::resultToJson(run, model, drawings, presentation));
    fs::create_directories(outDir / "sheets");
    std::vector<std::string> sheetSvgs;
    for (const auto& sheet : drawings.sheets) {
        std::ostringstream s;
        io::writeSheetSvg(s, run, model, sheet, presentation, drawings.titleBlock);
        writeFile(outDir / "sheets" / (sheet.id + ".svg"), s.str());
        sheetSvgs.push_back(s.str());
    }
    // Every sheet as one PDF, a page each.
    const auto pdf = io::pdfFromSvg(sheetSvgs);
    for (const auto& name : pdf.unsupported) std::cerr << "PDF: <" << name << "> not drawn\n";
    writeFile(outDir / "sheets.pdf", pdf.bytes);

    io::writePourCards(std::cout, run, rows);
    io::writeIssues(std::cout, run.issues);
    std::cout << "\nWrote result.json, run.log, schedule.csv, pour_cards.txt, elevation, pour view and sheet SVGs, sheets.pdf to "
              << outDir << "\n";
    return run;
}

int exitCodeOf(const DetailingRun& run) {
    const bool errors = std::any_of(run.issues.begin(), run.issues.end(),
                                    [](const Issue& i) { return i.severity == Severity::Error; });
    return errors ? 2 : 0;
}

}  // namespace rcd::cli
