#include "rcd/io/schedule.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <map>
#include <ostream>
#include <sstream>
#include <tuple>

#include "rcd/codes/bs8666.hpp"
#include "rcd/hosting/pour_relations.hpp"

namespace rcd::io {
namespace {

std::string mm(double v) { return std::to_string(std::lround(v)); }

std::string kg(double v) {
    std::ostringstream s;
    s << std::fixed << std::setprecision(1) << v;
    return s.str();
}

}  // namespace

double kgPerMetre(int dia) { return dia * dia / 162.0; }

std::vector<ScheduleRow> buildSchedule(const DetailingRun& run, double lengthRounding) {
    std::map<std::string, int> seqOf;
    for (const auto& p : run.pours) seqOf[p.id] = p.sequence;

    using RowKey = std::pair<std::string, std::string>;  // (pour, mark)
    std::map<RowKey, ScheduleRow> rows;
    std::map<RowKey, std::map<std::string, int>> perMember;  // bars per member in the row
    for (const auto& bar : run.bars) {
        const RowKey key{bar.hostPourId, bar.mark};
        auto& row = rows[key];
        perMember[key][bar.memberId] += bar.count;
        if (row.mark.empty()) {
            row.pourId = bar.hostPourId;
            row.pourSequence = seqOf.count(bar.hostPourId) ? seqOf[bar.hostPourId] : 0;
            row.mark = bar.mark;
            row.typeAndSize = "H" + std::to_string(bar.dia);
            row.length = bs8666::roundUp(bs8666::totalLength(bar.shape, bar.dia), lengthRounding);
            row.shapeCode = bar.shape.code;
            row.dims = bar.shape.dims;
        }
        row.totalNumber += bar.count;
        row.massKg = row.totalNumber * row.length / 1000.0 * kgPerMetre(bar.dia);
    }

    std::vector<ScheduleRow> out;
    for (auto& [k, r] : rows) {
        // "No. of mbrs x No. in each" when every member in the row has the same count.
        const auto& members = perMember[k];
        const int each = members.begin()->second;
        const bool uniform = std::all_of(members.begin(), members.end(),
                                         [&](const auto& m) { return m.second == each; });
        r.numberOfMembers = uniform ? static_cast<int>(members.size()) : 1;
        r.numberInEach = uniform ? each : r.totalNumber;
        for (const auto& [id, n] : members) r.memberId += (r.memberId.empty() ? "" : " ") + id;
        out.push_back(std::move(r));
    }
    std::stable_sort(out.begin(), out.end(), [](const ScheduleRow& a, const ScheduleRow& b) {
        return std::tie(a.pourSequence, a.mark) < std::tie(b.pourSequence, b.mark);
    });
    return out;
}

void writeScheduleCsv(std::ostream& os, const std::vector<ScheduleRow>& rows) {
    os << "Pour seq,Pour,Member,Bar mark,Type and size,No. of mbrs,No. of bars in each,Total no.,"
          "Length of each bar (mm),Shape code,A,B,C,D,E/r,Mass (kg)\n";
    for (const auto& r : rows) {
        os << r.pourSequence << ',' << r.pourId << ',' << r.memberId << ',' << r.mark << ','
           << r.typeAndSize << ',' << r.numberOfMembers << ',' << r.numberInEach << ',' << r.totalNumber
           << ',' << mm(r.length) << ',' << '"' << r.shapeCode << '"';
        for (double d : r.dims) {
            os << ',';
            if (d > 0) os << mm(d);
        }
        os << ',' << kg(r.massKg) << '\n';
    }
}

void writePourCards(std::ostream& os, const DetailingRun& run, const std::vector<ScheduleRow>& rows) {
    for (const auto& pour : run.pours) {
        os << "=== Pour " << pour.sequence << ": " << pour.name << " [" << pour.id << ", "
           << toString(pour.kind) << "] ===\n";
        double total = 0;
        bool any = false;
        for (const auto& r : rows) {
            if (r.pourId != pour.id) continue;
            any = true;
            total += r.massKg;
            os << "  fix  " << std::setw(8) << std::left << r.mark << std::right << std::setw(4)
               << r.totalNumber << " x " << r.typeAndSize << "  shape " << r.shapeCode << "  L=" << mm(r.length)
               << "\n";
        }
        if (!any) os << "  (no bars)\n";

        // Starters left projecting out of this pour, grouped by mark.
        std::map<std::string, std::pair<int, const Bar*>> starters;
        for (const auto& b : run.bars)
            if (b.hostPourId == pour.id && b.projection > 0) {
                auto& s = starters[b.mark];
                s.first += b.count;
                s.second = &b;
            }
        for (const auto& [mark, s] : starters) {
            os << "  leave " << s.first << " x " << mark << " projecting " << mm(s.second->projection) << " mm:";
            const char* sep = " ";
            for (const auto& [pid, len] : s.second->projections) {
                os << sep << mm(len) << " in " << pid;
                sep = ", ";
            }
            os << "\n";
        }
        for (const auto& c : run.castIns)
            if (c.pourId == pour.id)
                os << "  cast in " << toString(c.type) << " " << c.id
                   << (c.description.empty() ? "" : " (" + c.description + ")") << "\n";
        for (const auto& pi : hosting::interactions(pour.id, run.pours, run.bars)) {
            std::vector<std::string> parts;
            if (pi.touches) parts.push_back("joint");
            if (pi.barsOut) parts.push_back(std::to_string(pi.barsOut) + " bars out");
            if (pi.barsIn) parts.push_back(std::to_string(pi.barsIn) + " bars in");
            os << "  interface with " << pi.pourId << ":";
            for (size_t i = 0; i < parts.size(); ++i) os << (i ? ", " : " ") << parts[i];
            os << "\n";
        }
        os << "  steel: " << kg(total) << " kg\n\n";
    }
}

void writeIssues(std::ostream& os, const std::vector<Issue>& issues) {
    for (const auto& i : issues) {
        os << "[" << toString(i.severity) << "] ";
        if (!i.memberId.empty()) os << i.memberId << ": ";
        os << i.message << "\n";
    }
}

}  // namespace rcd::io
