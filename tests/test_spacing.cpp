////////////////////////////////////////////////////////////////////////////////
//
// test_spacing.cpp: the reported intercell distance must be close to the real
//     one for every kind of grid
//
////////////////////////////////////////////////////////////////////////////////

#include "grid_testing.h"

// The reported intercell distance is an approximation which uses the edge of
// the icosahedron on the sphere, but it must be equally good for every grid
void checkSpacing (const Grid& grid, const std::string& name, CellID nCells,
                   dgg::topo::DgGridTopology topology)
{
   double sum = 0.0;
   int n = 0;
   for (CellID id = 1; id <= nCells; id++) {
      const Vec center = grid.position(*grid.cell(id));
      const std::vector<Vec> v = grid.vertices(id);
      for (size_t i = 0; i < v.size(); i++) {
         // the center of the neighbor across an edge is about twice as far
         // away as the edge, except for diamonds, whose centers are an edge apart
         const Vec& a = v[i];
         const Vec& b = v[(i + 1) % v.size()];
         const Vec middle = { a.x + b.x, a.y + b.y, a.z + b.z };
         sum += (topology == dgg::topo::Diamond) ? angle(a, b) : 2.0 * angle(center, middle);
         n++;
      }
   }
   const double ratio = (double) (grid.dgg().gridStats().cellDistKM() /
                                  grid.dggs().geoRF().earthRadiusKM()) / (sum / n);
   check(ratio > 0.85 && ratio < 1.1, name, "the intercell distance is " + str(ratio) +
         " times the actual one");
}

////////////////////////////////////////////////////////////////////////////////
int main (void)
{
   for (const std::string proj : { "ISEA", "FULLER" })
      for (const GridType& type : gridTypes())
         for (int res = 1; res <= 4; res++) {
            const Grid grid(type, proj, res);
            checkSpacing(grid, proj + type.name + " res " + str(res), grid.dgg().bndRF().size(), type.topology);
         }

   return reportResults();
}
