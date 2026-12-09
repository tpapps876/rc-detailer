#include "rcd/project/project_file.hpp"

#include <sqlite3.h>

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include "rcd/checks/clash.hpp"
#include "rcd/exchange/json_io.hpp"

namespace rcd::project {

namespace {

constexpr const char* kSchema = "rcd.project/1";

// Tables: meta (schema), model (one row: the model document), runs, run_keys, run_bars.
constexpr const char* kCreate = R"sql(
CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS model (id INTEGER PRIMARY KEY CHECK (id = 1), json TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS runs (
  id INTEGER PRIMARY KEY AUTOINCREMENT, at TEXT NOT NULL, note TEXT NOT NULL,
  errors INTEGER NOT NULL, warnings INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS run_keys (
  run INTEGER NOT NULL REFERENCES runs(id) ON DELETE CASCADE, key TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS run_bars (
  run INTEGER NOT NULL REFERENCES runs(id) ON DELETE CASCADE, bar TEXT NOT NULL,
  mark TEXT NOT NULL, pour TEXT NOT NULL, signature TEXT NOT NULL, PRIMARY KEY (run, bar));
)sql";

void check(sqlite3* db, int rc, const char* what) {
    if (rc != SQLITE_OK && rc != SQLITE_ROW && rc != SQLITE_DONE)
        throw std::runtime_error(std::string("project file: ") + what + ": " + sqlite3_errmsg(db));
}

void exec(sqlite3* db, const char* sql) {
    char* err = nullptr;
    const int rc = sqlite3_exec(db, sql, nullptr, nullptr, &err);
    if (rc != SQLITE_OK) {
        const std::string msg = err ? err : "error";
        sqlite3_free(err);
        throw std::runtime_error("project file: " + msg);
    }
}

// A prepared statement (RAII), with positional binds and column reads.
class Statement {
public:
    Statement(sqlite3* db, const char* sql) : db_(db) {
        sqlite3_stmt* s = nullptr;
        check(db, sqlite3_prepare_v2(db, sql, -1, &s, nullptr), sql);
        stmt_.reset(s);
    }
    Statement& bind(int i, const std::string& v) {
        check(db_, sqlite3_bind_text(stmt_.get(), i, v.c_str(), static_cast<int>(v.size()), SQLITE_TRANSIENT), "bind");
        return *this;
    }
    Statement& bind(int i, int v) {
        check(db_, sqlite3_bind_int(stmt_.get(), i, v), "bind");
        return *this;
    }
    bool step() {
        const int rc = sqlite3_step(stmt_.get());
        check(db_, rc, "step");
        return rc == SQLITE_ROW;
    }
    void reset() {
        sqlite3_reset(stmt_.get());
        sqlite3_clear_bindings(stmt_.get());
    }
    std::string text(int col) const {
        const auto* t = sqlite3_column_text(stmt_.get(), col);
        return t ? reinterpret_cast<const char*>(t) : "";
    }
    int integer(int col) const { return sqlite3_column_int(stmt_.get(), col); }

private:
    struct Finalizer {
        void operator()(sqlite3_stmt* s) const noexcept { sqlite3_finalize(s); }
    };
    sqlite3* db_;
    std::unique_ptr<sqlite3_stmt, Finalizer> stmt_;
};

// Commits on success, rolls back if an exception leaves the scope.
class Transaction {
public:
    explicit Transaction(sqlite3* db) : db_(db) { exec(db_, "BEGIN"); }
    void commit() {
        exec(db_, "COMMIT");
        done_ = true;
    }
    ~Transaction() {
        if (!done_) sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
    }
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;

private:
    sqlite3* db_;
    bool done_ = false;
};

void loadDetails(sqlite3* db, RunRecord& r) {
    Statement keys(db, "SELECT key FROM run_keys WHERE run = ?1 ORDER BY rowid");
    keys.bind(1, r.id);
    while (keys.step()) r.openKeys.push_back(keys.text(0));
    Statement bars(db, "SELECT bar, mark, pour, signature FROM run_bars WHERE run = ?1 ORDER BY bar");
    bars.bind(1, r.id);
    while (bars.step()) r.bars.push_back({bars.text(0), bars.text(1), bars.text(2), bars.text(3)});
}

std::vector<RunRecord> selectRuns(sqlite3* db, const char* where, std::optional<int> id) {
    Statement s(db, (std::string("SELECT id, at, note, errors, warnings FROM runs ") + where).c_str());
    if (id) s.bind(1, *id);
    std::vector<RunRecord> out;
    while (s.step()) {
        RunRecord r;
        r.id = s.integer(0);
        r.at = s.text(1);
        r.note = s.text(2);
        r.errors = s.integer(3);
        r.warnings = s.integer(4);
        out.push_back(std::move(r));
    }
    for (auto& r : out) loadDetails(db, r);
    return out;
}

}  // namespace

RunRecord recordOf(const DetailingRun& run, std::string at, std::string note) {
    RunRecord r;
    r.at = std::move(at);
    r.note = std::move(note);
    for (const auto& i : run.issues) {
        if (i.severity == Severity::Error) ++r.errors;
        if (i.severity == Severity::Warning) ++r.warnings;
    }
    r.openKeys = checks::openFindingKeys(run.issues);
    for (const auto& b : run.bars) r.bars.push_back({b.id, b.mark, b.hostPourId, exchange::barSignature(b)});
    return r;
}

BarChanges compareRuns(const RunRecord& before, const RunRecord& after) {
    std::map<std::string, const BarRecord*> old;
    for (const auto& b : before.bars) old[b.id] = &b;
    BarChanges c;
    std::set<std::string> marks;
    for (const auto& b : after.bars) {
        const auto it = old.find(b.id);
        if (it == old.end()) {
            c.added.push_back(b.id);
            marks.insert(b.mark);
            continue;
        }
        const BarRecord& was = *it->second;
        if (was.signature != b.signature || was.mark != b.mark) {
            c.changed.push_back(b.id);
            marks.insert(b.mark);
            marks.insert(was.mark);
        }
        old.erase(it);
    }
    for (const auto& [id, b] : old) {
        c.removed.push_back(id);
        marks.insert(b->mark);
    }
    std::sort(c.added.begin(), c.added.end());
    std::sort(c.changed.begin(), c.changed.end());
    marks.erase("");
    c.marks.assign(marks.begin(), marks.end());
    return c;
}

void ProjectFile::Closer::operator()(sqlite3* db) const noexcept { sqlite3_close(db); }

ProjectFile::ProjectFile(std::unique_ptr<sqlite3, Closer> db) : db_(std::move(db)) {}
ProjectFile::ProjectFile(ProjectFile&&) noexcept = default;
ProjectFile& ProjectFile::operator=(ProjectFile&&) noexcept = default;
ProjectFile::~ProjectFile() = default;

ProjectFile ProjectFile::open(const std::string& path, bool create) {
    sqlite3* raw = nullptr;
    const int flags = SQLITE_OPEN_READWRITE | (create ? SQLITE_OPEN_CREATE : 0);
    const int rc = sqlite3_open_v2(path.c_str(), &raw, flags, nullptr);
    std::unique_ptr<sqlite3, Closer> db(raw);
    if (rc != SQLITE_OK)
        throw std::runtime_error("Cannot open project " + path + ": " + (raw ? sqlite3_errmsg(raw) : "out of memory"));
    exec(db.get(), "PRAGMA foreign_keys = ON");

    if (create) {
        Transaction tx(db.get());
        exec(db.get(), kCreate);
        Statement(db.get(), "INSERT OR IGNORE INTO meta (key, value) VALUES ('schema', ?1)").bind(1, kSchema).step();
        tx.commit();
    }
    std::string schema;
    try {
        Statement s(db.get(), "SELECT value FROM meta WHERE key = 'schema'");
        if (s.step()) schema = s.text(0);
    } catch (const std::runtime_error&) {
        // no meta table: not a project file
    }
    if (schema != kSchema)
        throw std::runtime_error(path + " is not an rcd project (" + (schema.empty() ? "no schema" : schema) + ")");
    return ProjectFile(std::move(db));
}

std::optional<std::string> ProjectFile::model() const {
    Statement s(db_.get(), "SELECT json FROM model WHERE id = 1");
    if (!s.step()) return std::nullopt;
    return s.text(0);
}

void ProjectFile::setModel(const std::string& modelJson) {
    exchange::modelFromJson(modelJson);  // refuse a document the engine cannot read
    Statement(db_.get(), "INSERT OR REPLACE INTO model (id, json) VALUES (1, ?1)").bind(1, modelJson).step();
}

int ProjectFile::addRun(const RunRecord& run) {
    Transaction tx(db_.get());
    Statement(db_.get(), "INSERT INTO runs (at, note, errors, warnings) VALUES (?1, ?2, ?3, ?4)")
        .bind(1, run.at).bind(2, run.note).bind(3, run.errors).bind(4, run.warnings).step();
    const int id = static_cast<int>(sqlite3_last_insert_rowid(db_.get()));
    Statement key(db_.get(), "INSERT INTO run_keys (run, key) VALUES (?1, ?2)");
    for (const auto& k : run.openKeys) {
        key.bind(1, id).bind(2, k).step();
        key.reset();
    }
    Statement bar(db_.get(), "INSERT INTO run_bars (run, bar, mark, pour, signature) VALUES (?1, ?2, ?3, ?4, ?5)");
    for (const auto& b : run.bars) {
        bar.bind(1, id).bind(2, b.id).bind(3, b.mark).bind(4, b.pour).bind(5, b.signature).step();
        bar.reset();
    }
    tx.commit();
    return id;
}

std::vector<RunRecord> ProjectFile::runs() const { return selectRuns(db_.get(), "ORDER BY id", std::nullopt); }

std::optional<RunRecord> ProjectFile::run(int id) const {
    auto r = selectRuns(db_.get(), "WHERE id = ?1", id);
    if (r.empty()) return std::nullopt;
    return std::move(r.front());
}

std::optional<RunRecord> ProjectFile::lastRun() const {
    auto r = selectRuns(db_.get(), "ORDER BY id DESC LIMIT 1", std::nullopt);
    if (r.empty()) return std::nullopt;
    return std::move(r.front());
}

}  // namespace rcd::project
