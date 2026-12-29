////////////////////////////////////////////////////////////////////////////////
//
// test_conversions.cpp: converting a point through any reference frame must give
//     the same place as converting it directly
//
////////////////////////////////////////////////////////////////////////////////

#include "grid_testing.h"

// Converting a point through another reference frame gives the same result as
// converting it directly
void checkConversions (const Grid& grid, const std::string& name)
{
   const DgIDGGBase& dgg = grid.dgg();
   std::mt19937 rng(2);
   std::uniform_real_distribution<double> uniform(-1.0, 1.0);
   const double tol = 1e-9;
   for (int i = 0; i < 500; i++) {
      const double lon = 180.0 * uniform(rng);
      const double lat = std::asin(uniform(rng)) * 180.0 / PI;
      const auto point = grid.location(lon, lat);

      DgLocation direct(*point);
      dgg.planeRF().convert(&direct);
      const DgDVec2D expected = *dgg.planeRF().getAddress(direct);

      const std::vector<const DgRFBase*> frames =
                    { &dgg.projTriRF(), &dgg.vertexRF(), &dgg.q2ddRF() };
      for (const DgRFBase* frame : frames) {
         DgLocation via(*point);
         frame->convert(&via);
         check(angle(grid.position(*point), grid.position(via)) < tol, name,
               "the point " + str(lon) + "," + str(lat) + " moves by going through " +
               frame->name());
         dgg.planeRF().convert(&via);
         const DgDVec2D found = *dgg.planeRF().getAddress(via);
         check(std::hypot((double) (found.x() - expected.x()),
                          (double) (found.y() - expected.y())) < tol, name,
               "the plane coordinates of " + str(lon) + "," + str(lat) + " are " +
               str(expected) + ", but " + str(found) + " via " + frame->name());
      }
   }
}

////////////////////////////////////////////////////////////////////////////////
int main (void)
{
   for (const std::string proj : { "ISEA", "FULLER" })
      for (const GridType& type : gridTypes())
         checkConversions(Grid(type, proj, 2), proj + type.name);

   return reportResults();
}
