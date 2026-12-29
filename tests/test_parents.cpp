////////////////////////////////////////////////////////////////////////////////
//
// test_parents.cpp: the parents and children of hexagons must agree with one
//     another
//
////////////////////////////////////////////////////////////////////////////////

#include <iterator>

#include "grid_testing.h"

void checkHierarchy (const Grid& grid, const std::string& name, int res)
{
   const CellID nParents = grid.dgg(res).bndRF().size();
   const CellID nChildren = grid.dgg(res + 1).bndRF().size();

   std::set<std::pair<CellID, CellID>> fromParents, fromChildren;
   for (CellID id = 1; id <= nParents; id++) {
      DgLocVector vec;
      grid.dggs().setAllChildren(res, *grid.cell(id, res), vec);
      for (int i = 0; i < vec.size(); i++)
         fromParents.insert(std::make_pair(id, grid.id(vec[i], res + 1)));
   }

   for (CellID id = 1; id <= nChildren; id++) {
      const auto child = grid.cell(id, res + 1);
      DgLocVector vec;
      grid.dggs().setParents(res + 1, *child, vec);
      for (int i = 0; i < vec.size(); i++)
         fromChildren.insert(std::make_pair(grid.id(vec[i], res), id));
   }

   std::set<CellID> covered;
   for (const auto& link : fromParents) covered.insert(link.second);
   check(covered.size() == nChildren, name, "some cells are nobody's child");

   std::vector<std::pair<CellID, CellID>> diff;
   std::set_symmetric_difference(fromParents.begin(), fromParents.end(),
            fromChildren.begin(), fromChildren.end(), std::back_inserter(diff));
   check(diff.empty(), name, "parents and children disagree about " + str(diff.size()) +
         " of " + str(fromParents.size()) + " links");
}

////////////////////////////////////////////////////////////////////////////////
int main (void)
{
   for (const std::string proj : { "ISEA", "FULLER" })
      for (const GridType& type : gridTypes())
         if (type.topology == dgg::topo::Hexagon)
            for (int res = 1; res <= 2; res++)
               checkHierarchy(Grid(type, proj, res), proj + type.name + " res " + str(res), res);

   return reportResults();
}
