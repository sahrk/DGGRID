////////////////////////////////////////////////////////////////////////////////
//
// test_overflow.cpp: grids with too many cells to number must be recognized
//
////////////////////////////////////////////////////////////////////////////////

#include "grid_testing.h"

// Grids whose cells cannot be numbered are recognized
void checkCellCount (const Grid& grid, const std::string& name, int res)
{
   const DgGridStats& stats = grid.dgg(res).gridStats();
   const DgGridStats& before = grid.dgg(res - 1).gridStats();
   const double ratio = (double) (before.cellAreaKM() / stats.cellAreaKM());
   check(ratio > 2.9 && ratio < 7.1, name, "cells shrink by a factor of " + str(ratio));
   check(stats.tooManyCells() || stats.nCells() > before.nCells(), name,
         "the number of cells overflows");
   check(grid.dgg(res).bndRF().validSize() == !stats.tooManyCells(), name,
         "too many cells to number are not reported");
}

////////////////////////////////////////////////////////////////////////////////
int main (void)
{
   for (const GridType& type : gridTypes()) {
      const Grid grid(type, "ISEA", 34);
      for (int res = 1; res <= 35; res++)
         checkCellCount(grid, type.name + " res " + str(res), res);
   }

   return reportResults();
}
