////////////////////////////////////////////////////////////////////////////////
//
// test_triangle_corners.cpp: the corners of triangles, where rounding is most
//     likely to go wrong, must be given a triangle that touches them
//
////////////////////////////////////////////////////////////////////////////////

#include "grid_testing.h"

// The corners of cells are the points that rounding is most likely to misplace
void checkCorners (const Grid& grid, const std::string& name, CellID nCells)
{
   const double width = std::sqrt(4 * PI / nCells);
   size_t nBad = 0;
   for (CellID id = 1; id <= nCells; id++) {
      for (const Vec& corner : grid.vertices(id)) {
         const auto point = grid.location(std::atan2(corner.y, corner.x) * 180.0 / PI,
                  std::atan2(corner.z, std::hypot(corner.x, corner.y)) * 180.0 / PI);
         double nearest = PI;
         for (const Vec& v : grid.vertices(grid.id(*point)))
            nearest = std::min(nearest, angle(corner, v));
         if (nearest > 1e-6 * width) nBad++;
      }
   }
   check(nBad == 0, name, str(nBad) + " corners are given cells that do not touch them");
}

////////////////////////////////////////////////////////////////////////////////
int main (void)
{
   for (const std::string proj : { "ISEA", "FULLER" })
      for (const GridType& type : gridTypes())
         if (type.topology == dgg::topo::Triangle)
         for (int res = 1; res <= 4; res++) {
            const Grid grid(type, proj, res);
            checkCorners(grid, proj + type.name + " res " + str(res), grid.dgg().bndRF().size());
         }

   return reportResults();
}
