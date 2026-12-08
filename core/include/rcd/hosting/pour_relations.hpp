#pragma once
// Pour relations: cast-in items placed in pours, and how pours interact
// (touching concrete, shared bars). Used for pour cards and context views,
// e.g. "show the pad, with the ground floor slab and its bars faded".
#include <string>
#include <vector>

#include "rcd/model.hpp"

namespace rcd::hosting {

// Items touching a pour face count as cast in it (e.g. a base plate on a pad).
constexpr double kCastInTouchTolerance = 5.0;  // mm

// Puts each cast-in item in the earliest pour it touches or sits in.
// Items with pourOverridden keep their pour. Returns errors for items in no pour.
std::vector<Issue> assignCastInPours(std::vector<CastInItem>& items, const std::vector<Pour>& pours);

struct PourInteraction {
    std::string pourId;
    bool touches = false;     // concrete faces meet (construction joint) or overlap
    int barsOut = 0;          // bars hosted in the focus pour that run into this pour
    int barsIn = 0;           // bars hosted in this pour that run into the focus pour
};

// Pours that interact with `focusPourId`, in casting order.
std::vector<PourInteraction> interactions(const std::string& focusPourId, const std::vector<Pour>& pours,
                                          const std::vector<Bar>& bars);

}  // namespace rcd::hosting
