#pragma once
// JSON exchange: the contract between the engine and any host application
// (Revit add-in, IFC importer, UI). Versioned schemas, millimetres throughout.
//
//   rcd.model/1  : elements (with Revit UniqueId), pour recipe, members, standard
//   rcd.result/1 : pours, bars (path, shape, host pour, export host), issues, BBS
//   rcd.log/1    : the engine's log of one run (stages, counts, timings, failures)
//   rcd.recipe/1 : a proposed pour recipe (pour operations, as in rcd.model/1 pourRecipe)
//
// See docs/exchange-format.md for the field-by-field description.
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>

#include "rcd/engine.hpp"
#include "rcd/hosting/export_host.hpp"
#include "rcd/io/drawing_set.hpp"
#include "rcd/io/presentation.hpp"

namespace rcd::exchange {

inline constexpr const char* kModelSchema = "rcd.model/1";
inline constexpr const char* kResultSchema = "rcd.result/1";
inline constexpr const char* kLogSchema = "rcd.log/1";
inline constexpr const char* kRecipeSchema = "rcd.recipe/1";

struct FormatError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Turns an element's `brep` (a real solid as Open CASCADE .brep text, from an importer) into
// engine pieces, or nullopt (left as its box). Supplied by front ends built with rcd_occt, so
// this layer stays free of geometry kernels.
// `scale` converts the brep's units to mm (element `brepScale`, default 1).
using BrepReader =
    std::function<std::optional<Solid>(const std::string& elementId, const std::string& brep, double scale)>;

// Throws FormatError on malformed input or a wrong schema. Elements with `brep` and no
// `pieces` are converted with `readBrep` when one is given; otherwise they stay boxes.
Model modelFromJson(const std::string& json, const BrepReader& readBrep = {});

// Stable signature of what a host builds a bar from (dia, role, host pour, export host, path to
// 0.1 mm): unchanged signature = the host may keep its rebar (update in place).
std::string barSignature(const Bar& bar);

// Signature of an element's pour cuts (result partCuts): a host re-divides the element's parts
// when it changes.
std::string cutsSignature(const std::vector<hosting::ElementCut>& cuts);

// `openFindingKeys` of an rcd.result/1 document: the previous run's open clash / cover findings,
// for ClashRules::previousKeys (new / active / resolved tracking).
std::vector<std::string> openFindingKeysFromResult(const std::string& resultJson);
std::string modelToJson(const Model& model);

// Optional "presentation" section of an rcd.model/1 document (drawing styles).
io::PresentationSettings presentationFromJson(const std::string& modelJson);
std::string withPresentation(const std::string& modelJson, const io::PresentationSettings& p);

// Optional "drawings" section (sheets of views). nullopt when absent: use io::defaultDrawingSet.
std::optional<io::DrawingSet> drawingSetFromJson(const std::string& modelJson);
std::string withDrawingSet(const std::string& modelJson, const io::DrawingSet& set);

std::string resultToJson(const DetailingRun& run, const Model& model);
// As above, plus the resolved drawing set for host apps: `drawings` (sheets, views with their
// resolved style, region and view direction), `memberStyles`, and per bar `typical` (true for
// the representative bar of its Typical set).
std::string resultToJson(const DetailingRun& run, const Model& model, const io::DrawingSet& drawings,
                         const io::PresentationSettings& presentation);

// Convenience: model JSON in, result JSON out. Throws FormatError / std::invalid_argument.
// `log` gets the parse, the engine's stages (see runDetailing) and the result writing.
std::string runFromJson(const std::string& modelJson, const Logger& log = {});

// Model JSON in, an rcd.recipe/1 document out: the engine's proposed pour recipe for the model's
// elements (rcd::proposePours). The model's own recipe is ignored. Throws FormatError.
std::string proposePoursFromJson(const std::string& modelJson, const Logger& log = {});

// An rcd.log/1 document of the records, in order.
std::string logToJson(const std::vector<LogRecord>& records);

}  // namespace rcd::exchange
