#pragma once
// rcd_project: the project file (SQLite). Keeps the model document (pour recipe, overrides,
// standard, drawings: everything the user decided) and the history of detailing runs, so a
// later run can be compared with an earlier one (findings new / active / resolved, bars
// added / changed / removed for BBS revisions).
//
// The engine stays stateless: this module feeds history back in as model input
// (ClashRules::previousKeys) and records what each run produced. Depends on exchange (bar
// signatures) and core; nothing depends on it except front ends.
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "rcd/engine.hpp"

struct sqlite3;

namespace rcd::project {

// What a run produced for one bar: enough to say whether it changed.
struct BarRecord {
    std::string id;
    std::string mark;
    std::string pour;
    std::string signature;  // exchange::barSignature
};

// One detailing run as stored.
struct RunRecord {
    int id = 0;                          // assigned by the project file
    std::string at;                      // ISO 8601 UTC, supplied by the caller
    std::string note;
    int errors = 0;
    int warnings = 0;
    std::vector<std::string> openKeys;   // checks::openFindingKeys
    std::vector<BarRecord> bars;
};

// The record of a run (id 0, not yet stored).
RunRecord recordOf(const DetailingRun& run, std::string at, std::string note = {});

// Bars added, changed (same id, new signature or mark) and removed between two runs, by bar id;
// `marks` lists every mark affected, sorted (the BBS lines to revise).
struct BarChanges {
    std::vector<std::string> added, changed, removed;
    std::vector<std::string> marks;
    bool empty() const { return added.empty() && changed.empty() && removed.empty(); }
};
BarChanges compareRuns(const RunRecord& before, const RunRecord& after);

// An open project file. Move-only; closes on destruction. Throws std::runtime_error on SQLite
// errors and on a file that is not an rcd project.
class ProjectFile {
public:
    // Opens an existing project, or creates one when `create` is true (":memory:" for tests).
    static ProjectFile open(const std::string& path, bool create = false);

    ProjectFile(ProjectFile&&) noexcept;
    ProjectFile& operator=(ProjectFile&&) noexcept;
    ~ProjectFile();

    // The model document (rcd.model/1 JSON) the project runs; replaced as a whole.
    std::optional<std::string> model() const;
    void setModel(const std::string& modelJson);

    // Stores a run (its id is ignored); returns the new id.
    int addRun(const RunRecord& run);
    std::vector<RunRecord> runs() const;  // oldest first, with bars and keys
    std::optional<RunRecord> run(int id) const;
    std::optional<RunRecord> lastRun() const;

private:
    struct Closer {
        void operator()(sqlite3* db) const noexcept;
    };
    explicit ProjectFile(std::unique_ptr<sqlite3, Closer> db);
    std::unique_ptr<sqlite3, Closer> db_;
};

}  // namespace rcd::project
