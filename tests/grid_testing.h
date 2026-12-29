////////////////////////////////////////////////////////////////////////////////
//
// grid_testing.h: what the tests of grids share.
//
// The spherical geometry here is independent of DGGRID's, so that tests can find
// errors that DGGRID has always had.
//
////////////////////////////////////////////////////////////////////////////////

#ifndef GRID_TESTING_H
#define GRID_TESTING_H

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <dglib/DgBoundedIDGG.h>
#include <dglib/DgGeoSphRF.h>
#include <dglib/DgIDGGBase.h>
#include <dglib/DgIDGGSBase.h>
#include <dglib/DgPolygon.h>

typedef unsigned long long int CellID;

////////////////////////////////////////////////////////////////////////////////
// Spherical geometry

const double PI = std::acos(-1.0);

struct Vec { double x, y, z; };

double dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

Vec cross(const Vec& a, const Vec& b)
{
   return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

double angle(const Vec& a, const Vec& b)
{
   const Vec c = cross(a, b);
   return std::atan2(std::sqrt(dot(c, c)), dot(a, b));
}

// Signed area of a spherical triangle (Van Oosterom & Strackee, 1983)
double triangleArea(const Vec& a, const Vec& b, const Vec& c)
{
   return 2.0 * std::atan2(dot(a, cross(b, c)), 1.0 + dot(a, b) + dot(b, c) + dot(c, a));
}

////////////////////////////////////////////////////////////////////////////////
// Reporting

int failures = 0;

void check(bool ok, const std::string& grid, const std::string& what)
{
   if (ok) return;
   failures++;
   std::cout << "FAIL " << grid << ": " << what << std::endl;
}

template <class T> std::string str(const T& x)
{
   std::ostringstream os;
   os.precision(15);
   os << x;
   return os.str();
}

////////////////////////////////////////////////////////////////////////////////
// Grids

struct GridType {
   std::string name;
   dgg::topo::DgGridTopology topology;
   dgg::topo::DgGridMetric metric;
   unsigned int aperture;
   bool isMixed43;
};

class Grid {
   public:

      Grid (const GridType& type, const std::string& proj, int res)
         : res_ (res), geo_ (*DgGeoSphRF::makeRF(net_, "geo")),
           // An arbitrary orientation, to not put anything special at the poles
           dggs_ (*DgIDGGSBase::makeRF(net_, geo_, DgGeoCoord(-33.3L, 12.3L, false),
                    47.0L, type.aperture, res + 3, type.topology, type.metric,
                    "IDGGS", proj, false, DgApSeq::defaultApSeq, type.isMixed43,
                    type.isMixed43 ? 2 : 0)) { }

      const DgIDGGSBase& dggs (void) const { return dggs_; }
      const DgIDGGBase& dgg (int res) const { return dggs_.idggBase(res); }
      const DgIDGGBase& dgg (void) const { return dgg(res_); }

      std::unique_ptr<DgLocation> cell (CellID id) const { return cell(id, res_); }
      std::unique_ptr<DgLocation> cell (CellID id, int res) const
         { return std::unique_ptr<DgLocation>(dgg(res).bndRF().locFromSeqNum(id)); }

      // the cell containing a location in any reference frame
      CellID id (DgLocation loc) const { return id(loc, res_); }
      CellID id (DgLocation loc, int res) const
      {
         dgg(res).convert(&loc);
         return dgg(res).bndRF().seqNum(loc);
      }

      Vec position (DgLocation loc) const
      {
         geo_.convert(&loc);
         const DgGeoCoord& c = *geo_.getAddress(loc);
         return { std::cos((double) c.lat()) * std::cos((double) c.lon()),
                  std::cos((double) c.lat()) * std::sin((double) c.lon()),
                  std::sin((double) c.lat()) };
      }

      std::unique_ptr<DgLocation> location (double lonDeg, double latDeg) const
      {
         return std::unique_ptr<DgLocation>(
                    geo_.makeLocation(DgGeoCoord(lonDeg, latDeg, false)));
      }

      std::vector<Vec> vertices (CellID id) const
      {
         DgPolygon poly(dgg());
         dgg().setVertices(*cell(id), poly, 0);
         std::vector<Vec> v;
         for (int i = 0; i < poly.size(); i++) v.push_back(position(poly[i]));
         return v;
      }

   private:

      int res_;
      DgRFNetwork net_;
      const DgGeoSphRF& geo_;
      const DgIDGGSBase& dggs_;
};

////////////////////////////////////////////////////////////////////////////////

inline std::vector<GridType> gridTypes (void)
{
   using namespace dgg::topo;
   return {
      { "3H",  Hexagon,  D6, 3, false },
      { "4H",  Hexagon,  D6, 4, false },
      { "7H",  Hexagon,  D6, 7, false },
      { "43H", Hexagon,  D6, 4, true  },
      { "4D",  Diamond,  D4, 4, false },
      { "4T",  Triangle, D3, 4, false }
   };
}

inline int reportResults (void)
{
   std::cout << (failures ? str(failures) + " checks failed" : "all checks passed")
             << std::endl;
   return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}

#endif
