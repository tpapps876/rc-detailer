#pragma once
// Example model: a two-storey column on a pad base, with user-defined pours.
#include "rcd/model.hpp"

namespace rcd::examples {

// Pours are built the way a user would:
//   * split the column with break planes at slab soffit / slab top levels;
//   * combine each slab with the column head cast in it;
//   * split the level 1 slab with a plan break line into two bays;
//   * a ground slab cast late, round the column (no splice there);
//   * cast-in sleeve, anchor plate and duct, placed in their pours automatically.
Model twoStoreyColumn();

}  // namespace rcd::examples
