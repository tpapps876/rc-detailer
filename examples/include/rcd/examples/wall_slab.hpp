#pragma once
// Example model: a 200 thick wall on a strip footing, supporting a 250 slab cast in two
// bays (break line at x = 2500). The wall head is cast with the slab.
#include "rcd/model.hpp"

namespace rcd::examples {

Model wallSlab();

}  // namespace rcd::examples
