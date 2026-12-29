////////////////////////////////////////////////////////////////////////////////
//
// test_diamond_metric.cpp: diamond grids must refuse metrics that are not for
//     diamonds
//
////////////////////////////////////////////////////////////////////////////////

#include "grid_testing.h"

// DGGRID ends the program on fatal errors, which is what should happen here
void refused (void)
{
   std::cout << "all checks passed" << std::endl;
   std::_Exit(EXIT_SUCCESS);
}

////////////////////////////////////////////////////////////////////////////////
int main (void)
{
   using namespace dgg::topo;
   const Grid good({ "4D", Diamond, D4, 4, false }, "ISEA", 1);

   std::atexit(refused);
   const Grid bad({ "4D", Diamond, D6, 4, false }, "ISEA", 1);

   std::cout << "FAIL a diamond grid with the metric D6 was made" << std::endl;
   std::_Exit(EXIT_FAILURE);
}
