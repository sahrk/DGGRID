/*******************************************************************************
    Copyright (C) 2023 Kevin Sahr

    This file is part of DGGRID.

    DGGRID is free software: you can redistribute it and/or modify
    it under the terms of the GNU Affero General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    DGGRID is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU Affero General Public License for more details.

    You should have received a copy of the GNU Affero General Public License
    along with this program.  If not, see <https://www.gnu.org/licenses/>.
*******************************************************************************/
////////////////////////////////////////////////////////////////////////////////
//
// DgTriGrid2D.cpp: DgTriGrid2D class implementation
//
////////////////////////////////////////////////////////////////////////////////

#include <cmath>

#include <dglib/DgTriGrid2D.h>
#include <dglib/DgPolygon.h>

////////////////////////////////////////////////////////////////////////////////
void
DgTriGrid2D::setAddVertices (const DgIVec2D& add, DgPolygon& vec) const
{
   std::vector<DgAddressBase*>& v = vec.addressVec();

   // find the center

   DgLocation tmpLoc;
   setAddPoint(add, tmpLoc);
   const DgDVec2D& cent = *(backFrame().getAddress(tmpLoc));

   if (isUp(add))
   {
      v.push_back(new DgAddress<DgDVec2D>(cent + DgDVec2D(-e() / 2.0, -0.5)));
      v.push_back(new DgAddress<DgDVec2D>(cent + DgDVec2D(       0.0,  1.0)));
      v.push_back(new DgAddress<DgDVec2D>(cent + DgDVec2D( e() / 2.0, -0.5)));
   }
   else
   {
      v.push_back(new DgAddress<DgDVec2D>(cent + DgDVec2D(-e() / 2.0,  0.5)));
      v.push_back(new DgAddress<DgDVec2D>(cent + DgDVec2D( e() / 2.0,  0.5)));
      v.push_back(new DgAddress<DgDVec2D>(cent + DgDVec2D(       0.0, -1.0)));
   }

/*
   std::cout << "triangle: " << add << " " << tmpLoc << std::endl;
   std::cout << vec << std::endl;
*/

} // void DgTriGrid2D::setAddVertices

////////////////////////////////////////////////////////////////////////////////
void
DgTriGrid2D::setAddNeighbors (const DgIVec2D& add, DgLocVector& vec) const
{
   std::vector<DgAddressBase*>& v = vec.addressVec();

   if (isUp(add))
   {
      v.push_back(new DgAddress<DgIVec2D>(DgIVec2D(add.i(),     add.j() + 1)));
      v.push_back(new DgAddress<DgIVec2D>(DgIVec2D(add.i() + 1, add.j() + 1)));
      v.push_back(new DgAddress<DgIVec2D>(DgIVec2D(add.i(),     add.j() - 1)));
   }
   else
   {
      v.push_back(new DgAddress<DgIVec2D>(DgIVec2D(add.i(),     add.j() + 1)));
      v.push_back(new DgAddress<DgIVec2D>(DgIVec2D(add.i(),     add.j() - 1)));
      v.push_back(new DgAddress<DgIVec2D>(DgIVec2D(add.i() - 1, add.j() - 1)));
   }

} // void DgTriGrid2D::setAddNeighbors

////////////////////////////////////////////////////////////////////////////////
DgIVec2D
DgTriGrid2D::quantify (const DgDVec2D& point) const
{
   DgDVec2D p(point);  // p prime
   p += DgDVec2D(e() / 2.0L, 0.5L);   // move origin to lower left

   // rhombus coordinates; the (0,0)-(1,1) diagonal splits it into 2 triangles.
   // Choose the triangle from the same two values that choose the rhombus, so
   // that round-off at a triangle corner cannot make them disagree.
   const long double u = (p.x() + p.y() / M_SQRT3) / e();
   const long double v = p.y() * 2.0L / 3.0L;
   const long double fu = floorl(u);
   const long double fv = floorl(v);
   const long long int i = static_cast<long long int>(fu);
   const long long int j = 2 * static_cast<long long int>(fv) +
                           (((u - fu) < (v - fv)) ? 1 : 0);

   return DgIVec2D(i, j);

} // DgIVec2D DgTriGrid2D::quantify

////////////////////////////////////////////////////////////////////////////////
// floor(n / 2) for either sign of n
static inline long long int floorDiv2 (long long int n)
{
   return (n >= 0) ? n / 2 : -((1 - n) / 2);
}

////////////////////////////////////////////////////////////////////////////////
DgDVec2D
DgTriGrid2D::invQuantify (const DgIVec2D& add) const
{
   // floor division: j may be negative
   const long long int j = add.j();
   const long long int jRow = floorDiv2(j);         // floor(j / 2)
   long double x = ((long double) add.i() * e()) -
                 ((long double) floorDiv2(j + 1) * e() / 2.0);
   long double y = 1.5 * (long double) jRow + 0.5 * (long double) (j - 2 * jRow);

   return DgDVec2D(x, y);

} // DgDVec2D DgTriGrid2D::invQuantify

////////////////////////////////////////////////////////////////////////////////
long long int
DgTriGrid2D::dist (const DgIVec2D&, const DgIVec2D&) const
{
   return 0;
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
