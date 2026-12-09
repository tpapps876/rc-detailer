#include "project_command.hpp"

#include <ctime>
#include <filesystem>
#include <iostream>
#include <map>
#include <stdexcept>

#include "cli_common.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd/project/project_file.hpp"

namespace rcd::cli {

namespace {

int usage() {
    std::cerr << "usage: rcd project new <file.rcdp> (--model model.json | --example column|beam|wall)\n"
                 "       rcd project model <file.rcdp> model.json      replace the stored model\n"
                 "       rcd project export <file.rcdp> model.json     write the stored model out for editing\n"
                 "       rcd project run <file.rcdp> [--out dir] [--note text] [--style AllBars|SingleLine|Typical|BarRange|SectionOnly]\n"
                 "       rcd project history <file.rcdp>\n"
                 "       rcd project changes <file.rcdp> [--from run] [--to run]   default: the last two runs\n";
    return 1;
}

std::string nowUtc() {
    const std::time_t t = std::time(nullptr);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &t);
#else
    gmtime_r(&t, &utc);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &utc);
    return buf;
}

// --name value pairs after the file argument.
std::map<std::string, std::string> options(const std::vector<std::string>& args, std::size_t from) {
    std::map<std::string, std::string> o;
    for (std::size_t i = from; i < args.size(); i += 2) {
        if (args[i].rfind("--", 0) != 0 || i + 1 >= args.size())
            throw std::runtime_error("Expected --option value, got " + args[i]);
        o[args[i].substr(2)] = args[i + 1];
    }
    return o;
}

std::string option(const std::map<std::string, std::string>& o, const std::string& key, std::string fallback = {}) {
    const auto it = o.find(key);
    return it == o.end() ? fallback : it->second;
}

void printList(const char* label, const std::vector<std::string>& ids) {
    if (ids.empty()) return;
    std::cout << label << " (" << ids.size() << "):";
    for (const auto& id : ids) std::cout << " " << id;
    std::cout << "\n";
}

}  // namespace

int projectCommand(const std::vector<std::string>& args) {
    if (args.size() < 2) return usage();
    const std::string& verb = args[0];
    const std::string& file = args[1];

    if (verb == "new") {
        const auto o = options(args, 2);
        const std::string modelPath = option(o, "model");
        const std::string json = modelPath.empty() ? exchange::modelToJson(example(option(o, "example", "column")))
                                                   : readFile(modelPath);
        if (std::filesystem::exists(file)) throw std::runtime_error(file + " already exists");
        auto p = project::ProjectFile::open(file, true);
        p.setModel(json);
        std::cout << "Created " << file << "\n";
        return 0;
    }

    auto p = project::ProjectFile::open(file);
    if (verb == "model" && args.size() == 3) {
        p.setModel(readFile(args[2]));
        std::cout << "Stored " << args[2] << " in " << file << "\n";
        return 0;
    }
    if (verb == "export" && args.size() == 3) {
        writeFile(args[2], p.model().value_or(""));
        std::cout << "Wrote " << args[2] << "\n";
        return 0;
    }
    if (verb == "run") {
        const auto o = options(args, 2);
        const std::string text = p.model().value_or("");
        if (text.empty()) throw std::runtime_error(file + " has no model");
        Model model = readModel(text);
        if (const auto last = p.lastRun()) model.clashRules.previousKeys = last->openKeys;
        const DetailingRun run = runAndWrite(model, text, option(o, "out", "out"), option(o, "style"));
        const auto record = project::recordOf(run, nowUtc(), option(o, "note"));
        const auto previous = p.lastRun();
        const int id = p.addRun(record);
        std::cout << "Recorded run " << id << " in " << file << "\n";
        if (previous) {
            const auto c = project::compareRuns(*previous, record);
            std::cout << "Since run " << previous->id << ": " << c.added.size() << " bar(s) added, " << c.changed.size()
                      << " changed, " << c.removed.size() << " removed\n";
        }
        return exitCodeOf(run);
    }
    if (verb == "history") {
        for (const auto& r : p.runs())
            std::cout << r.id << "  " << r.at << "  " << r.bars.size() << " bars, " << r.errors << " errors, "
                      << r.warnings << " warnings, " << r.openKeys.size() << " open findings"
                      << (r.note.empty() ? "" : "  " + r.note) << "\n";
        return 0;
    }
    if (verb == "changes") {
        const auto o = options(args, 2);
        const auto all = p.runs();
        if (all.size() < 2 && (o.count("from") == 0 || o.count("to") == 0))
            throw std::runtime_error("Need two runs to compare");
        const auto pick = [&](const char* key, std::size_t fallback) {
            const std::string v = option(o, key);
            if (v.empty()) return all[fallback];
            auto r = p.run(std::stoi(v));
            if (!r) throw std::runtime_error(std::string("No run ") + v);
            return *r;
        };
        const auto from = pick("from", all.size() - 2);
        const auto to = pick("to", all.size() - 1);
        const auto c = project::compareRuns(from, to);
        std::cout << "Run " << from.id << " -> run " << to.id << (c.empty() ? ": no bar changes" : "") << "\n";
        printList("Added", c.added);
        printList("Changed", c.changed);
        printList("Removed", c.removed);
        printList("Marks to revise", c.marks);
        return 0;
    }
    return usage();
}

}  // namespace rcd::cli
