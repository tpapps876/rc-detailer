#pragma once
// BS 8666 bar bending schedule, grouped by pour (one BBS batch per pour),
// and pour cards for site.
#include <iosfwd>
#include <string>
#include <vector>

#include "rcd/engine.hpp"

namespace rcd::io {

struct ScheduleRow {
    int pourSequence = 0;
    std::string pourId;
    std::string memberId;              // member, or members joined by spaces for a group
    std::string mark;
    std::string typeAndSize;  // e.g. "H20"
    int numberOfMembers = 1;
    int numberInEach = 0;
    int totalNumber = 0;
    double length = 0;        // mm, rounded up
    std::string shapeCode;
    std::array<double, 5> dims{};
    double massKg = 0;
};

std::vector<ScheduleRow> buildSchedule(const DetailingRun& run, double lengthRounding = 5);

// Mass per metre of B500 bar: d^2 / 162 kg/m.
double kgPerMetre(int dia);

void writeScheduleCsv(std::ostream& os, const std::vector<ScheduleRow>& rows);

// Human-readable card per pour: what to fix, what starters to leave, tonnage.
void writePourCards(std::ostream& os, const DetailingRun& run, const std::vector<ScheduleRow>& rows);

void writeIssues(std::ostream& os, const std::vector<Issue>& issues);

}  // namespace rcd::io
