#include "rcd/io/schedule.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <map>
#include <ostream>
#include <sstream>
#include <tuple>

#include "rcd/codes/bs8666.hpp"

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

    std::map<std::pair<std::string, std::string>, ScheduleRow> rows;  // (pour, mark)
    for (const auto& bar : run.bars) {
        auto& row = rows[{bar.hostPourId, bar.mark}];
        if (row.mark.empty()) {
            row.pourId = bar.hostPourId;
            row.pourSequence = seqOf.count(bar.hostPourId) ? seqOf[bar.hostPourId] : 0;
            row.memberId = bar.memberId;
            row.mark = bar.mark;
            row.typeAndSize = "H" + std::to_string(bar.dia);
            row.length = bs8666::roundUp(bs8666::totalLength(bar.shape, bar.dia), lengthRounding);
            row.shapeCode = bar.shape.code;
            row.dims = bar.shape.dims;
        }
        row.numberInEach += bar.count;
        row.totalNumber = row.numberOfMembers * row.numberInEach;
        row.massKg = row.totalNumber * row.length / 1000.0 * kgPerMetre(bar.dia);
    }

    std::vector<ScheduleRow> out;
    for (auto& [k, r] : rows) out.push_back(std::move(r));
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
