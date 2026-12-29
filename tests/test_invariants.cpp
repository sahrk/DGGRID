////////////////////////////////////////////////////////////////////////////////
//
// test_invariants.cpp: checks properties that any correct discrete global grid
//     must have, for every topology, aperture, and projection.
//
// There is no recorded output to compare with. The checks use only the spherical
// geometry in grid_testing.h, so they can find errors that DGGRID
// has always had.
//
////////////////////////////////////////////////////////////////////////////////

#include "grid_testing.h"

// Numbers the distinct vertices of a grid
class VertexIndex {
   public:
      int operator() (const Vec& v)
      {
         const double scale = 1e7;
         const std::vector<long long> key = { std::llround(v.x * scale),
                         std::llround(v.y * scale), std::llround(v.z * scale) };
         // the same vertex may round differently when found from another cell
         for (int dx = -1; dx <= 1; dx++)
            for (int dy = -1; dy <= 1; dy++)
               for (int dz = -1; dz <= 1; dz++) {
                  const auto it = ids_.find({ key[0] + dx, key[1] + dy, key[2] + dz });
                  if (it != ids_.end()) return it->second;
               }
         const int id = (int) ids_.size();
         ids_[key] = id;
         return id;
      }
      int size (void) const { return (int) ids_.size(); }
   private:
      std::map<std::vector<long long>, int> ids_;
};

////////////////////////////////////////////////////////////////////////////////
// The properties

void checkTiling (const Grid& grid, const std::string& name, CellID nCells,
                  dgg::topo::DgGridTopology topology)
{
   VertexIndex vertexIndex;
   std::map<std::pair<int, int>, std::set<CellID>> edges;
   double totalArea = 0.0;
   int nPentagons = 0;

   for (CellID id = 1; id <= nCells; id++) {
      const Vec center = grid.position(*grid.cell(id));
      const std::vector<Vec> v = grid.vertices(id);

      double area = 0.0;
      for (size_t i = 0; i < v.size(); i++) {
         const size_t j = (i + 1) % v.size();
         area += triangleArea(center, v[i], v[j]);
         const int a = vertexIndex(v[i]);
         const int b = vertexIndex(v[j]);
         edges[std::make_pair(std::min(a, b), std::max(a, b))].insert(id);
      }
      totalArea += std::fabs(area);
      if (v.size() == 5) nPentagons++;
   }

   // the cells neither overlap nor leave gaps
   check(std::fabs(totalArea / (4 * PI) - 1.0) < 1e-9, name,
         "cells cover " + str(totalArea / (4 * PI)) + " spheres");

   size_t notShared = 0;
   std::set<std::pair<CellID, CellID>> adjacent;
   for (const auto& edge : edges) {
      if (edge.second.size() != 2) {
         notShared++;
         continue;
      }
      const CellID a = *edge.second.begin();
      const CellID b = *edge.second.rbegin();
      adjacent.insert(std::make_pair(a, b));
      adjacent.insert(std::make_pair(b, a));
   }
   check(notShared == 0, name, str(notShared) + " edges are not shared by two cells");
   check(vertexIndex.size() - (long) edges.size() + (long) nCells == 2, name,
         "Euler's formula does not hold");
   check(nPentagons == (topology == dgg::topo::Hexagon ? 12 : 0), name,
         "there are " + str(nPentagons) + " pentagons");

   // neighbors are the cells that share an edge
   if (topology != dgg::topo::Triangle) {
      std::set<std::pair<CellID, CellID>> neighbors;
      for (CellID id = 1; id <= nCells; id++) {
         auto loc = grid.cell(id);
         grid.dgg().convert(loc.get());
         DgLocVector vec(grid.dgg());
         grid.dgg().setAddNeighbors(*grid.dgg().getAddress(*loc), vec);
         for (int i = 0; i < vec.size(); i++)
            neighbors.insert(std::make_pair(id, grid.id(vec[i])));
      }
      check(neighbors == adjacent, name, "neighbors are not the cells sharing an edge");
   }
}

void checkPoints (const Grid& grid, const std::string& name, CellID nCells)
{
   for (CellID id = 1; id <= nCells; id++) {
      DgLocation center(*grid.cell(id));
      DgLocation geo(center);
      grid.dggs().geoRF().convert(&geo);
      const CellID found = grid.id(geo);
      check(found == id, name, "the center of cell " + str(id) + " is in cell " + str(found));
   }

   // a cell's width is about the square root of its area
   const double width = std::sqrt(4 * PI / nCells);
   std::mt19937 rng(1);
   std::uniform_real_distribution<double> uniform(-1.0, 1.0);
   for (int i = 0; i < 2000; i++) {
      const double lon = 180.0 * uniform(rng);
      const double lat = std::asin(uniform(rng)) * 180.0 / PI;
      const auto point = grid.location(lon, lat);
      const CellID id = grid.id(*point);
      const std::string what = "the point " + str(lon) + "," + str(lat) +
                               " is given cell " + str(id);
      check(id >= 1 && id <= nCells, name, what + ", which does not exist");
      if (id < 1 || id > nCells) continue;
      const double dist = angle(grid.position(*point), grid.position(*grid.cell(id)));
      check(dist < 1.5 * width, name, what + ", " + str(dist / width) + " cell widths away");
   }
}

////////////////////////////////////////////////////////////////////////////////
int main (void)
{
   using namespace dgg::topo;
   const std::vector<GridType> types = gridTypes();

   for (const std::string proj : { "ISEA", "FULLER" }) {
      for (const GridType& type : types) {
         for (int res = 1; res <= 3; res++) {
            const std::string name = proj + type.name + " res " + str(res);
            const Grid grid(type, proj, res);
            const CellID nCells = grid.dgg().bndRF().size();
            check(nCells == grid.dgg().gridStats().nCells(), name,
                  "the grid statistics have the wrong number of cells");
            checkPoints(grid, name, nCells);
            checkTiling(grid, name, nCells, type.topology);
         }
      }
   }

   return reportResults();

} // main
