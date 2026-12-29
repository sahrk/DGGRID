////////////////////////////////////////////////////////////////////////////////
//
// test_iteration.cpp: stepping through the cells of a grid must visit them in
//     order, in both directions
//
////////////////////////////////////////////////////////////////////////////////

#include "grid_testing.h"

// Stepping through the cells visits them in order, in both directions
void checkIteration (const Grid& grid, const std::string& name, CellID nCells)
{
   const DgBoundedIDGG& bnd = grid.dgg().bndRF();
   DgQ2DICoord add = bnd.firstAdd();
   for (CellID id = 1; id <= nCells; id++) {
      check(bnd.seqNumAddress(add) == id, name, "stepping forwards misses cell " + str(id));
      if (id == nCells) break;
      const DgQ2DICoord previous = add;
      bnd.incrementAddress(add);
      DgQ2DICoord back = add;
      bnd.decrementAddress(back);
      check(back == previous, name, "stepping back from cell " + str(id + 1) +
            " does not give the previous one");
   }
}

////////////////////////////////////////////////////////////////////////////////
int main (void)
{
   for (const std::string proj : { "ISEA", "FULLER" })
      for (const GridType& type : gridTypes())
         for (int res = 1; res <= 3; res++) {
            const Grid grid(type, proj, res);
            checkIteration(grid, proj + type.name + " res " + str(res), grid.dgg().bndRF().size());
         }

   return reportResults();
}
