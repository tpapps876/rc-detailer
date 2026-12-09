#pragma once
// BS 8666 bar shapes and scheduling rules. Units: mm.
#include "rcd/model.hpp"

namespace rcd::bs8666 {

// Minimum scheduling radius r for B500 bars (BS 8666 Table 2).
double minRadius(int dia);

// A preferred B500 bar size (BS 8666 Table 2 / BS 4449: 6, 8, 10, 12, 16, 20, 25, 32, 40, 50 mm).
bool standardSize(int dia);

// Minimum end projection after a bend (5d, or 10d for link hooks < 150 deg).
double minHookLength(int dia);

// Total bar length from shape code and dimensions. Throws on unknown codes.
double totalLength(const BarShape& shape, int dia);

// Round a dimension to the nearest 5 mm (BS 8666 scheduling).
double roundDim(double mm);

// Round a length up to the given increment.
double roundUp(double mm, double increment);

BarShape straight(double a);                       // 00
BarShape lBar(double a, double b);                 // 11
BarShape uBar(double a, double b, double c);       // 21: legs A and C, straight B
BarShape closedLink(double a, double b, int dia);  // 51
// 75: circular link / hoop. A = outside diameter, B = lap. L = pi (A - d) + B.
BarShape circularLink(double outsideDia, double lap);
// 99: any other shape, scheduled with a sketch. A = overall (developed) length; others unused.
BarShape otherShape(double developedLength);       // 99

// Straight cross-tie (single-leg link) with a 135 deg hook round a bar at each end, scheduled as
// shape 99: A = straight + 2 x (bend arc on the centreline, radius minRadius + d/2, over 135 deg
// + end projection minHookLength).
BarShape crossTie(double straight, int dia);

// Shape of an orthogonal bar from its centreline path: 2 points = 00, 3 = 11, 4 = 21.
// Dimensions are external: a leg ending at a bend gains dia/2 per bend.
BarShape shapeFromPath(const std::vector<Vec3>& path, int dia);

}  // namespace rcd::bs8666
