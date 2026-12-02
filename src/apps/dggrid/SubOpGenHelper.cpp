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
// SubOpGenHelper.cpp: helper functions for SubOpGen class
//
////////////////////////////////////////////////////////////////////////////////

// USE_GDAL is set in MakeIncludes
#ifdef USE_GDAL
#include <gdal.h>
#endif

#define __STDC_FORMAT_MACROS
#include <inttypes.h>
#include <algorithm>
#include <cfloat>
#include <iomanip>
#include <iostream>
#include <set>
#include <stdexcept>
#include <cstdlib>
#include <cmath>
#include <sstream>
#include <utility>

#include "clipper.hpp"
#include <dglib/DgClipperScale.h>
#include <dglib/DgIVec2D.h>
#include <dglib/DgInputStream.h>
#include <dglib/DgInAIGenFile.h>
#include <dglib/DgInShapefile.h>
#include <dglib/DgInGdalFile.h>
#include <dglib/DgOutShapefile.h>
#include <dglib/DgInShapefileAtt.h>
#include <dglib/DgOutLocFile.h>
#include <dglib/DgOutKMLfile.h>
#include <dglib/DgOutGdalFile.h>
#include <dglib/DgOutPRPtsFile.h>
#include <dglib/DgOutPRCellsFile.h>
#include <dglib/DgOutNeighborsFile.h>
#include <dglib/DgOutChildrenFile.h>
#include <dglib/DgHexIDGG.h>
#include <dglib/DgHexIDGGS.h>
#include <dglib/DgIDGGBase.h>
#include <dglib/DgIDGGSBase.h>
#include <dglib/DgBoundedIDGG.h>
#include <dglib/DgGeoSphRF.h>
#include <dglib/DgBoundedRF2D.h>
#include <dgaplib/DgApParamList.h>
#include <dglib/DgProjGnomonicRF.h>
#include <dglib/DgGeoProjConverter.h>
#include <dglib/DgCell.h>
#include <dglib/DgLocList.h>
#include <dglib/DgDmdD4Grid2D.h>
#include <dglib/DgDmdD4Grid2DS.h>
#include <dglib/DgTriGrid2D.h>
/*
#include <dglib/DgZOrderRF.h>
#include <dglib/DgZOrderStringRF.h>
#include <dglib/DgZ3RF.h>
#include <dglib/DgZ3StringRF.h>
*/
#include "DgHexSF.h"

#include "OpBasic.h"
#include "SubOpGen.h"

namespace {

class DgClipperError : public std::runtime_error {
   public:
      explicit DgClipperError(const std::string& msg) : std::runtime_error(msg) {}
};

std::string formatClipperContext(const char* stage,
                                 const std::string& proj,
                                 int quadNum,
                                 const DgDVec2D* coord,
                                 const char* units,
                                 long double effectiveScale,
                                 const DgIVec2D* cellId,
                                 const std::string& detail)
{
   std::ostringstream os;
   os << std::setprecision(17);
   os << "Clipper error [" << stage << "]: " << detail
      << " (proj=" << proj << ", quad=" << quadNum;
   if (cellId) os << ", cell=" << *cellId;
   if (coord) os << ", coord=(" << coord->x() << ", " << coord->y() << ")";
   if (units) os << ", units=" << units;
   os << ", scale=" << effectiveScale << ")";
   return os.str();
}

ClipperLib::IntPoint checkedToClipperPoint(const DgDVec2D& pt,
                                           long double scale,
                                           const char* stage,
                                           const std::string& proj,
                                           int quadNum,
                                           const char* units,
                                           const DgIVec2D* cellId = nullptr)
{
   long long ix = 0, iy = 0;
   const dgclip::ScaleStatus sx =
         dgclip::checkedScaleToInt(pt.x(), scale, ClipperLib::hiRange, ix);
   const dgclip::ScaleStatus sy =
         dgclip::checkedScaleToInt(pt.y(), scale, ClipperLib::hiRange, iy);
   if (sx != dgclip::ScaleStatus::OK || sy != dgclip::ScaleStatus::OK) {
      const dgclip::ScaleStatus st = (sx != dgclip::ScaleStatus::OK) ? sx : sy;
      std::string detail;
      switch (st) {
         case dgclip::ScaleStatus::NonFiniteCoord:
            detail = "non-finite coordinate";
            break;
         case dgclip::ScaleStatus::InvalidScale:
            detail = "non-finite or non-positive scale";
            break;
         case dgclip::ScaleStatus::Overflow: {
            std::ostringstream d;
            d << "scaled coordinate exceeds Clipper safe integer limit "
              << dgclip::safeMaxScaledInt(ClipperLib::hiRange);
            detail = d.str();
            break;
         }
         case dgclip::ScaleStatus::OK:
            break;
      }
      throw DgClipperError(formatClipperContext(
            stage, proj, quadNum, &pt, units, scale, cellId, detail));
   }
   return ClipperLib::IntPoint(static_cast<ClipperLib::cInt>(ix),
                               static_cast<ClipperLib::cInt>(iy));
}

void ensureGnomonicQuadContour(DgQuadClipRegion& cr,
                               long double gnomScale,
                               const std::string& proj)
{
   if (cr.gnomBndryScale() == gnomScale && !cr.gnomBndry().empty())
      return;

   ClipperLib::Path contour;
   contour.reserve(cr.gnomBndryPts().size());
   for (const DgDVec2D& pt : cr.gnomBndryPts()) {
      contour << checkedToClipperPoint(pt, gnomScale, "gnomonic_quad_boundary",
                                       proj, cr.quadNum(), "gnomonic_metres");
   }
   cr.gnomBndry().clear();
   cr.gnomBndry().push_back(std::move(contour));
   cr.setGnomBndryScale(gnomScale);
}

DgDVec2D projectSphToGnom(const DgDVec3D& sph,
                          const DgGeoSphRF& geoRF,
                          const DgProjGnomonicRF& gnomProj)
{
   DgGeoCoord gc(sph.lon(), sph.lat());
   gc.normalize();
   DgLocation* loc = geoRF.makeLocation(gc);
   gnomProj.convert(loc);
   const DgDVec2D pt = *gnomProj.getAddress(*loc);
   delete loc;
   return pt;
}

DgDVec3D invertGnomToSph(const DgDVec2D& gPt,
                         const DgProjGnomonicRF& gnomProj,
                         const DgGeoSphRF& geoRF)
{
   DgLocation* loc = gnomProj.makeLocation(gPt);
   geoRF.convert(loc);
   const DgGeoCoord gc = *geoRF.getAddress(*loc);
   delete loc;
   return DgDVec3D::fromLatLon(gc.lat(), gc.lon()).normalized();
}

// Convert a Clipper gnomonic output vertex `ip` (at effective scale G) into the
// requested quad's Q2DD coordinate, preserving identifiable genuine interior
// input vertices, snapping verified boundary points onto the true finite seam
// or corner, and recovering exact spherical crossings from original finite arcs
// for boundary / near-parallel / near-corner crossings.
DgDVec2D convertClippedVertexToQ2DD(
      const ClipperLib::IntPoint& ip,
      long double gnomScale,
      const DgIDGGBase& dgg,
      const DgQuadSeams& seams,
      const DgQuadClipRegion& cr,
      const std::vector<DgDVec3D>& preclippedSph,
      const ClipperLib::Path& subjInt)
{
   const int q = cr.quadNum();
   const DgQuadInfo& quad = cr.quadInfo();
   const auto& gnomCorners = cr.gnomBndryPts();
   const long double invG = 1.0L / gnomScale;
   const DgDVec2D gPt(static_cast<long double>(ip.X) * invG,
                      static_cast<long double>(ip.Y) * invG);

   auto directToRequestedQuad = [&](const DgDVec3D& sph, DgDVec2D& outQ2) -> bool {
      DgGeoCoord gc(sph.lon(), sph.lat());
      gc.normalize();
      DgLocation* loc = dgg.geoRF().makeLocation(gc);
      dgg.q2ddRF().convert(loc);
      const DgQ2DDCoord qc = *dgg.q2ddRF().getAddress(*loc);
      delete loc;
      if (qc.quadNum() == q) {
         outQ2 = qc.coord();
         return true;
      }
      return false;
   };

   // 1. Preserve identifiable genuine interior input vertices untouched.
   static constexpr long double kStrictInteriorDot = 1.0e-14L;
   int matchedSubjIdx = -1;
   for (size_t k = 0; k < subjInt.size(); ++k) {
      if (subjInt[k] == ip) {
         matchedSubjIdx = static_cast<int>(k);
         const DgDVec3D& s = preclippedSph[k];
         long double minDot = std::numeric_limits<long double>::max();
         int minEdge = 0;
         for (int e = 0; e < 4; ++e) {
            const long double d = s.dot(quad.edges[e].inwardNormal);
            if (d < minDot) {
               minDot = d;
               minEdge = e;
            }
         }
         if (minDot > kStrictInteriorDot) {
            DgDVec2D outQ2;
            if (directToRequestedQuad(s, outQ2)) return outQ2;
            // Tie in global face locator very close to a seam: project directly
            // onto this quad's incident face so the interior offset is kept.
            DgDVec2D projTri;
            if (DgQuadSeams::forwardOnSingleFace(
                      dgg, quad.edges[minEdge].incidentFace, s, projTri)) {
               return DgQuadSeams::projTriToQ2DD(
                     quad.edges[minEdge].incidentFace, projTri);
            }
         }
         break;
      }
   }

   // 2. Local distance bound in gnomonic metres combining encoding (1/G),
   // Clipper's double-precision intersection ULP, and gnomonic conditioning.
   const long double maxCoordM =
         std::max(std::fabsl(gPt.x()), std::fabsl(gPt.y()));
   const long double doubleUlpScaled =
         std::max(1.0L, maxCoordM * gnomScale * static_cast<long double>(DBL_EPSILON));
   const long double snapTolM =
         std::max(4.0L / gnomScale, 32.0L * doubleUlpScaled / gnomScale);

   // 3. Distance from gPt to each finite true quad edge and corner in metres.
   std::array<long double, 4> edgeDist;
   std::array<long double, 4> cornerDist;
   int bestEdge = 0;
   int bestCorner = 0;
   for (int e = 0; e < 4; ++e) {
      const DgDVec2D& A = gnomCorners[e];
      const DgDVec2D& B = gnomCorners[(e + 1) % 4];
      cornerDist[e] = (gPt - A).magnitude();
      if (cornerDist[e] < cornerDist[bestCorner]) bestCorner = e;

      const DgDVec2D AB = B - A;
      const long double lenSq = AB.dotProd(AB);
      long double u = (lenSq > 0.0L) ? ((gPt - A).dotProd(AB) / lenSq) : 0.0L;
      u = std::max(0.0L, std::min(1.0L, u));
      const DgDVec2D closest = A + AB * u;
      edgeDist[e] = (gPt - closest).magnitude();
      if (edgeDist[e] < edgeDist[bestEdge]) bestEdge = e;
   }

   // 4. Genuine interior vertex (not matching a subject vertex, e.g., self-
   // intersection inside quad, well away from all 4 true seams).
   if (edgeDist[bestEdge] > snapTolM) {
      const DgDVec3D sph = invertGnomToSph(gPt, cr.gnomProj(), dgg.geoRF());
      DgDVec2D outQ2;
      if (directToRequestedQuad(sph, outQ2)) return outQ2;
      // Fall through to seam transfer if global locator flipped across edge.
   }

   // 5. Boundary or corner vertex: check if it matches a subject vertex lying
   // on the seam or corner, or recover exact spherical crossing from original
   // finite arcs (eliminates near-parallel along-edge error and guarantees
   // identical coordinates on both sides of the seam).
   std::vector<int> candEdges;
   for (int e = 0; e < 4; ++e) {
      if (edgeDist[e] <= snapTolM) candEdges.push_back(e);
   }
   if (candEdges.empty()) candEdges.push_back(bestEdge);
   if (cornerDist[bestCorner] <= snapTolM) {
      const int prevE = (bestCorner + 3) % 4;
      if (std::find(candEdges.begin(), candEdges.end(), prevE) == candEdges.end())
         candEdges.push_back(prevE);
      if (std::find(candEdges.begin(), candEdges.end(), bestCorner) == candEdges.end())
         candEdges.push_back(bestCorner);
   }

   // If this vertex is an original subject vertex on the seam/corner, use its
   // exact spherical coordinate directly.
   if (matchedSubjIdx >= 0) {
      const DgDVec3D& s = preclippedSph[matchedSubjIdx];
      for (int c = 0; c < 4; ++c) {
         if (DgDVec3D::angleBetween(s, quad.corners[c].sph) <= 1.0e-14L)
            return quad.corners[c].q2dd;
      }
      int closestSeamE = candEdges[0];
      long double minAbsDot = std::fabsl(s.dot(quad.edges[closestSeamE].inwardNormal));
      for (int e : candEdges) {
         const long double ad = std::fabsl(s.dot(quad.edges[e].inwardNormal));
         if (ad < minAbsDot) {
            minAbsDot = ad;
            closestSeamE = e;
         }
      }
      DgDVec2D outQ2;
      if (seams.projectPointOnSeamToQ2DD(dgg, q, closestSeamE, s, outQ2))
         return outQ2;
   }

   // Check whether ip is an exact encoded quad corner (and not a distinct
   // near-corner crossing).
   bool isEncodedQuadCorner = false;
   int encodedCornerIdx = -1;
   if (!cr.gnomBndry().empty() && cr.gnomBndry()[0].size() == 4) {
      for (int c = 0; c < 4; ++c) {
         if (cr.gnomBndry()[0][c] == ip) {
            isEncodedQuadCorner = true;
            encodedCornerIdx = c;
            break;
         }
      }
   }

   // Recover exact crossing from original finite spherical source segments.
   if (!isEncodedQuadCorner && preclippedSph.size() >= 2) {
      bool foundExact = false;
      int exactEdge = -1;
      DgDVec3D exactSph;
      long double bestMatchDist = std::numeric_limits<long double>::max();

      const size_t nSeg = preclippedSph.size();
      for (size_t sIdx = 0; sIdx < nSeg; ++sIdx) {
         const DgDVec3D& sA = preclippedSph[sIdx];
         const DgDVec3D& sB = preclippedSph[(sIdx + 1) % nSeg];
         const DgDVec3D segNormalRaw = sA.cross(sB);
         const long double segNm = segNormalRaw.magnitude();
         if (!(segNm > 1.0e-15L)) continue;
         const DgDVec3D segNormal = segNormalRaw * (1.0L / segNm);

         for (int e : candEdges) {
            const DgDVec3D& n = quad.edges[e].inwardNormal;
            const long double da = n.dot(sA);
            const long double db = n.dot(sB);
            if (!((da > 0.0L && db < 0.0L) || (da < 0.0L && db > 0.0L)))
               continue;

            const long double frac = da / (da - db);
            DgDVec3D crossPt = DgDVec3D::fracPoint(sA, sB, frac).normalized();
            crossPt = (crossPt - n * crossPt.dot(n)).normalized();

            // Check that crossPt lies on the finite seam e (within tolerance).
            const int prevE = (e + 3) % 4;
            const int nextE = (e + 1) % 4;
            if (crossPt.dot(quad.edges[prevE].inwardNormal) < -1.0e-12L ||
                crossPt.dot(quad.edges[nextE].inwardNormal) < -1.0e-12L)
               continue;

            // Project exact crossing to gnomonic and match against gPt using an
            // angle-aware along-edge window (handles near-parallel intersections).
            if (crossPt.dot(quad.centerSph) <= 0.05L) continue;
            const DgDVec2D crossGnom =
                  projectSphToGnom(crossPt, dgg.geoRF(), cr.gnomProj());
            const long double distM = (crossGnom - gPt).magnitude();
            const long double sinTheta =
                  std::max(1.0e-7L, segNormal.cross(n).magnitude());
            const long double matchLimit =
                  std::min(1.0e4L, std::max(4.0L * snapTolM,
                                            (4.0L * snapTolM) / sinTheta));
            if (distM <= matchLimit && distM < bestMatchDist) {
               bestMatchDist = distM;
               foundExact = true;
               exactEdge = e;
               exactSph = crossPt;
            }
         }
      }

      if (foundExact) {
         for (int c = 0; c < 4; ++c) {
            if (DgDVec3D::angleBetween(exactSph, quad.corners[c].sph) <= 1.0e-15L)
               return quad.corners[c].q2dd;
         }
         DgDVec2D outQ2;
         if (seams.projectPointOnSeamToQ2DD(dgg, q, exactEdge, exactSph, outQ2))
            return outQ2;
      }
   }

   if (isEncodedQuadCorner && encodedCornerIdx >= 0)
      return quad.corners[encodedCornerIdx].q2dd;

   if (cornerDist[bestCorner] <= snapTolM)
      return quad.corners[bestCorner].q2dd;

   // Fallback for coincident/vertex-on-edge cases: snap inverted spherical
   // point onto the candidate finite seam and transfer via DgQuadSeams.
   const DgDVec3D sph = invertGnomToSph(gPt, cr.gnomProj(), dgg.geoRF());
   DgDVec2D outQ2;
   if (seams.projectPointOnSeamToQ2DD(dgg, q, bestEdge, sph, outQ2))
      return outQ2;

   report("convertClippedVertexToQ2DD(): failed to map clipped vertex into quad " +
          std::to_string(q), DgBase::Fatal);
   return DgDVec2D();
}

#ifdef USE_GDAL
std::shared_ptr<OGRGeometry> wrapOGRGeometry(OGRGeometry* g)
{
   return std::shared_ptr<OGRGeometry>(g, [](OGRGeometry* p) {
      if (p) OGRGeometryFactory::destroyGeometry(p);
   });
}

OGRLinearRing makeOGRRingFromClipperPath(const ClipperLib::Path& path,
                                         long double invScale)
{
   OGRLinearRing ring;
   for (const ClipperLib::IntPoint& pt : path) {
      ring.addPoint(static_cast<double>(static_cast<long double>(pt.X) * invScale),
                    static_cast<double>(static_cast<long double>(pt.Y) * invScale));
   }
   ring.closeRings();
   return ring;
}

void collectOGRPolygonsFromPolyNode(const ClipperLib::PolyNode& node,
                                    long double invScale,
                                    std::vector<OGRPolygon*>& outPolys)
{
   if (!node.IsHole() && !node.IsOpen() && node.Contour.size() >= 3) {
      OGRPolygon* poly = new OGRPolygon();
      OGRLinearRing ext = makeOGRRingFromClipperPath(node.Contour, invScale);
      poly->addRing(&ext);
      for (const ClipperLib::PolyNode* child : node.Childs) {
         if (child->IsHole() && child->Contour.size() >= 3) {
            OGRLinearRing inner =
                  makeOGRRingFromClipperPath(child->Contour, invScale);
            poly->addRing(&inner);
            for (const ClipperLib::PolyNode* island : child->Childs)
               collectOGRPolygonsFromPolyNode(*island, invScale, outPolys);
         }
      }
      if (poly->get_Area() > 0.0)
         outPolys.push_back(poly);
      else
         delete poly;
      return;
   }
   for (const ClipperLib::PolyNode* child : node.Childs)
      collectOGRPolygonsFromPolyNode(*child, invScale, outPolys);
}

// Normalize a spherical hole ring in a gnomonic chart into a valid GEOS-ready
// OGRPolygon or OGRMultiPolygon (eliminating any artificial bridge introduced
// by spherical pre-clipping of a concave hole).
std::shared_ptr<OGRGeometry> buildNormalizedGnomonicHole(
      const DgSphRing& holeRing,
      const DgGeoSphRF& geoRF,
      const DgProjGnomonicRF& gnomProj,
      const DgSphWindow& window,
      const std::string& projType,
      int quadNum,
      bool& wasPreclippedOut)
{
   wasPreclippedOut = false;
   bool allSafeInHorizon = true;
   for (const DgDVec3D& v : holeRing.vertices) {
      if (v.dot(window.center) <= 0.15L) {
         allSafeInHorizon = false;
         break;
      }
   }

   std::vector<DgDVec3D> sphVerts;
   if (allSafeInHorizon) {
      sphVerts = holeRing.vertices;
   } else {
      wasPreclippedOut = true;
      DgSphClip::preclipRingToWindow(holeRing, window, sphVerts);
   }
   if (sphVerts.size() < 3) return nullptr;

   std::vector<DgDVec2D> gnomPts;
   gnomPts.reserve(sphVerts.size());
   long double maxAbs = 0.0L;
   for (const DgDVec3D& v : sphVerts) {
      if (v.dot(window.center) <= 0.05L)
         return nullptr;
      const DgDVec2D p = projectSphToGnom(v, geoRF, gnomProj);
      if (!std::isfinite(p.x()) || !std::isfinite(p.y())) {
         throw DgClipperError(formatClipperContext(
               "gnomonic_hole", projType, quadNum, &p, "gnomonic_metres",
               dgclip::kTargetGnomonicScale, nullptr,
               "non-finite gnomonic hole vertex"));
      }
      maxAbs = std::max(maxAbs, std::max(std::fabsl(p.x()), std::fabsl(p.y())));
      gnomPts.push_back(p);
   }

   const long double gScale =
         dgclip::selectSafeGnomonicScale(maxAbs, ClipperLib::hiRange);
   if (!(gScale > 0.0L) || !std::isfinite(gScale)) {
      const DgDVec2D extent(maxAbs, maxAbs);
      throw DgClipperError(formatClipperContext(
            "gnomonic_hole_scale", projType, quadNum, &extent,
            "gnomonic_metres", gScale, nullptr,
            "unable to select safe gnomonic scale for hole"));
   }

   ClipperLib::Path path;
   path.reserve(gnomPts.size());
   for (const DgDVec2D& p : gnomPts) {
      path << checkedToClipperPoint(p, gScale, "gnomonic_hole", projType,
                                    quadNum, "gnomonic_metres");
   }

   ClipperLib::Clipper c;
   if (!c.AddPath(path, ClipperLib::ptSubject, true))
      return nullptr;

   ClipperLib::PolyTree tree;
   if (!c.Execute(ClipperLib::ctUnion, tree,
                  ClipperLib::pftNonZero, ClipperLib::pftNonZero)) {
      throw DgClipperError(formatClipperContext(
            "gnomonic_hole_normalize", projType, quadNum, nullptr,
            "gnomonic_metres", gScale, nullptr,
            "Clipper::Execute failed while normalizing hole"));
   }

   std::vector<OGRPolygon*> polys;
   collectOGRPolygonsFromPolyNode(tree, 1.0L / gScale, polys);
   if (polys.empty()) return nullptr;

   std::shared_ptr<OGRGeometry> result;
   if (polys.size() == 1) {
      result = wrapOGRGeometry(polys[0]);
   } else {
      OGRMultiPolygon* mp = new OGRMultiPolygon();
      for (OGRPolygon* p : polys) mp->addGeometryDirectly(p);
      result = wrapOGRGeometry(mp);
   }

   if (result && !result->IsValid()) {
      OGRGeometry* repaired = result->MakeValid();
      if (repaired) result = wrapOGRGeometry(repaired);
   }
   return result;
}
#endif

} // anonymous namespace

#ifdef USE_GDAL
// Intersection can also return lines and points where polygons only touch.
static double polygonalArea(const OGRGeometry* geometry)
{
   if (!geometry) return 0.0;
   const OGRwkbGeometryType type = wkbFlatten(geometry->getGeometryType());
   if (type == wkbPolygon)
      return static_cast<const OGRPolygon*>(geometry)->get_Area();
   if (type == wkbMultiPolygon || type == wkbGeometryCollection) {
      const OGRGeometryCollection* collection =
          static_cast<const OGRGeometryCollection*>(geometry);
      double area = 0.0;
      for (int i = 0; i < collection->getNumGeometries(); ++i)
         area += polygonalArea(collection->getGeometryRef(i));
      return area;
   }
   return 0.0;
}
#endif

////////////////////////////////////////////////////////////////////////////////
void
SubOpGen::outputStatus (bool force)
{
   if (force || (op.outOp.nCellsTested &&
             (op.mainOp.updateFreq && (op.outOp.nCellsTested % op.mainOp.updateFreq == 0)))) {
      if (wholeEarth)
         dgcout << "* generated " << dgg::util::addCommas(op.outOp.nCellsAccepted)
              << " cells" << std::endl;
      else {
         dgcout << "accepted " << dgg::util::addCommas(op.outOp.nCellsAccepted)
              << " cells / ";
         dgcout << dgg::util::addCommas(op.outOp.nCellsTested) << " tested" << std::endl;
      }
   }

} // void SubOpGen::outputStatus

////////////////////////////////////////////////////////////////////////////////
bool
SubOpGen::evalCell (const DgIDGGBase& dgg, const DgContCartRF& cc1,
               const DgDiscRF2D& grid, DgQuadClipRegion& clipRegion,
               const DgIVec2D& add2D)
{
   // skip any sub-frequence cells
   if (!dgg.bndRF().bnd2D().validAddressPattern(add2D))
    return false;

   op.outOp.nCellsTested++;

   if (op.mainOp.megaVerbose)
      dgcout << "Testing #" << op.outOp.nCellsTested << ": " << add2D << std::endl;

   bool accepted = false;

   // start by checking the points
   std::set<DgIVec2D>::iterator it = clipRegion.points().find(add2D);
   if (it != clipRegion.points().end()) {

      accepted = true;
      clipRegion.points().erase(it);

      if (op.outOp.buildShapeFileAttributes) {

         // add the fields for this point
         std::map<DgIVec2D, std::set<DgDBFfield> >::iterator itFields =
                           clipRegion.ptFields().find(add2D);
         const std::set<DgDBFfield>& fields = itFields->second;
         for (std::set<DgDBFfield>::iterator it = fields.begin();
                it != fields.end(); it++)
            op.outOp.curFields.insert(*it);

         clipRegion.ptFields().erase(itFields);
      } else // only need one intersection
         return accepted;
   }

   // generate the boundary

   DgLocation* loc = grid.makeLocation(add2D);

   DgPolygon verts;
   grid.setVertices(add2D, verts);

   cc1.convert(loc);
   delete loc;

   cc1.convert(verts);

   // discard cells that don't meet poly-intersect clipping criteria if
   // applicable

   if (doPolyIntersect)
   {
      bool failure = true;

      // check against bounding box
      bool okminx = false;
      bool okmaxx = false;
      bool okminy = false;
      bool okmaxy = false;
      for (int i = 0; i < verts.size(); i++) {
         const DgDVec2D& p0 = *cc1.getAddress((verts)[i]);
         if (!okminx && p0.x() > clipRegion.minx()) okminx = true;
         if (!okminy && p0.y() > clipRegion.miny()) okminy = true;
         if (!okmaxx && p0.x() < clipRegion.maxx()) okmaxx = true;
         if (!okmaxy && p0.y() < clipRegion.maxy()) okmaxy = true;
      }

      if (!(okminx && okmaxx) || !(okminy && okmaxy)) {
         accepted = false;
      } else {
         ClipperLib::Paths cellPoly(1);
         if (polyclipAlgo == CLIPPER1) {
            const long double q2ddScale = static_cast<long double>(clipperFactor);
            cellPoly[0].reserve(verts.size());
            for (int i = 0; i < verts.size(); i++) {
               cellPoly[0] << checkedToClipperPoint(
                     *cc1.getAddress(verts[i]), q2ddScale, "q2dd_cell",
                     dgg.projType(), clipRegion.quadNum(), "q2dd", &add2D);
            }
         }
#ifdef USE_GDAL
         OGRPolygon gdalCell;
         if (polyclipAlgo == GDAL_POLYCLIP) {
            OGRLinearRing ring;
            for (int i = 0; i < verts.size(); i++) {
               const DgDVec2D& p = *cc1.getAddress(verts[i]);
               ring.addPoint(static_cast<double>(p.x()), static_cast<double>(p.y()));
            }
            ring.closeRings();
            gdalCell.addRing(&ring);
         }
#endif

         for (unsigned int i = 0; i < clipRegion.clpPolys().size(); i++) {

           bool intersects = false;
           if (polyclipAlgo == CLIPPER1) {
              ClipperLib::Clipper c;
              const bool subjAccepted = c.AddPaths(cellPoly, ClipperLib::ptSubject, true);
              const bool clipAccepted =
                    c.AddPaths(clipRegion.clpPolys()[i].exterior, ClipperLib::ptClip, true);

              ClipperLib::Paths solution;
              if (subjAccepted && clipAccepted) {
                 if (!c.Execute(ClipperLib::ctIntersection, solution,
                                ClipperLib::pftNonZero, ClipperLib::pftNonZero)) {
                    throw DgClipperError(formatClipperContext(
                          "q2dd_cell_execute", dgg.projType(), clipRegion.quadNum(),
                          nullptr, "q2dd", static_cast<long double>(clipperFactor),
                          &add2D, "Clipper::Execute returned false"));
                 }
              }

              // Coarse clipping cell boundaries run along fine cell edges and
              // vertices. Integer rounding can turn touches into thin slivers;
              // treat overlaps thinner than half a Clipper unit as touching.
              if (coarseCellClip && !solution.empty()) {
                 long double solArea = 0.0L;
                 for (const auto& path: solution)
                    solArea += std::fabs(ClipperLib::Area(path));

                 long double perimeter = 0.0L;
                 const ClipperLib::Path& cp = cellPoly[0];
                 for (size_t j = 0; j < cp.size(); j++) {
                    const ClipperLib::IntPoint& p1 = cp[j];
                    const ClipperLib::IntPoint& p2 = cp[(j + 1) % cp.size()];
                    perimeter += std::hypot((long double) (p2.X - p1.X),
                                            (long double) (p2.Y - p1.Y));
                 }

                 if (solArea < 0.5L * perimeter)
                    solution.clear();
              }
              intersects = !solution.empty();
           }
#ifdef USE_GDAL
           else {
              OGRGeometry* intersection = gdalCell.Intersection(
                  &clipRegion.clpPolys()[i].gdalExterior);
              if (!intersection) {
                 std::ostringstream message;
                 message << "polyclip_algo GDAL intersection failed for quad "
                         << clipRegion.quadNum() << ", cell " << add2D
                         << ", clipping polygon " << i << ": "
                         << CPLGetLastErrorMsg();
                 ::report(message.str(), DgBase::Fatal);
              }
              double area = polygonalArea(intersection);
              OGRGeometryFactory::destroyGeometry(intersection);
              if (area > 0.0) {
                 if (coarseCellClip) {
                    // Clipper rejects area < 0.5 * cell perimeter in integer
                    // coordinates. Converting that rule to Snyder units gives
                    // area < 0.5 * perimeter / clipper_scale_factor.
                    double perimeter = 0.0;
                    const OGRLinearRing* ring = gdalCell.getExteriorRing();
                    for (int j = 0; j + 1 < ring->getNumPoints(); ++j)
                       perimeter += std::hypot(ring->getX(j + 1) - ring->getX(j),
                                               ring->getY(j + 1) - ring->getY(j));
                    intersects = area >= 0.5 * perimeter *
                                       static_cast<double>(invClipperFactor);
                 } else intersects = true;
              }
           }
#endif

           if (intersects) {
              accepted = true; // a hole may make this false
#ifdef USE_GDAL
              if (useHoles) {
                 const int numHoles = (int) clipRegion.clpPolys()[i].holes.size();
                 if (numHoles > 0) {

                    // assume hole on the Q2DD quad is most likely
                    OGRPolygon* snyderHex = DgOutGdalFile::createPolygon(verts);
                    // lazy instantiate the spherical & quad gnomonic cell if needed
                    bool gnomCellBuilt = false;
                    bool gnomCellInWindow = false;
                    bool gnomCellInHorizon = false;
                    std::vector<DgDVec3D> cellSphVerts;
                    OGRPolygon* gnomHex = NULL;

                    auto ensureCellSphAndGnom = [&]() {
                       if (gnomCellBuilt) return;
                       gnomCellBuilt = true;
                       DgLocation* tLoc = dgg.makeLocation(
                            DgQ2DICoord(clipRegion.quadNum(), add2D));
                       DgPolygon gHex(dgg);
                       dgg.setVertices(*tLoc, gHex,
                          ((op.outOp.nDensify > 1) ? op.outOp.nDensify : 1));
                       delete tLoc;

                       dgg.geoRF().convert(gHex);
                       cellSphVerts.reserve(gHex.size());
                       gnomCellInWindow = true;
                       gnomCellInHorizon = true;
                       const DgSphWindow& win = clipRegion.preclipWindow();
                       for (int vIdx = 0; vIdx < gHex.size(); ++vIdx) {
                          const DgGeoCoord& gc = *dgg.geoRF().getAddress(gHex[vIdx]);
                          const DgDVec3D sv =
                                DgDVec3D::fromLatLon(gc.lat(), gc.lon()).normalized();
                          cellSphVerts.push_back(sv);
                          if (sv.dot(win.center) <= 0.05L)
                             gnomCellInHorizon = false;
                          for (const DgDVec3D& wn : win.normals) {
                             if (sv.dot(wn) <= 1.0e-9L)
                                gnomCellInWindow = false;
                          }
                       }
                       if (gnomCellInHorizon) {
                          clipRegion.gnomProj().convert(&gHex);
                          gnomHex = DgOutGdalFile::createPolygon(gHex);
                       }
                    };

                    for (int h = 0; h < numHoles; h++) {
                       const DgClippingHole& clipHole = clipRegion.clpPolys()[i].holes[h];

                       if (!clipHole.isGnomonic) {
                          if (clipHole.hole && clipHole.hole->Contains(snyderHex)) {
                             accepted = false;
                             break;
                          }
                          continue;
                       }

                       ensureCellSphAndGnom();
                       if (clipHole.hole && gnomHex &&
                           (!clipHole.isPreclipped || gnomCellInWindow)) {
                          if (clipHole.hole->Contains(gnomHex)) {
                             accepted = false;
                             break;
                          }
                       } else if (clipHole.sphRing && cellSphVerts.size() >= 3) {
                          // Safe chart centered on the candidate cell for whole-cell
                          // containment when a pre-clipped hole window does not cover
                          // the full candidate cell.
                          DgDVec3D cellCenter(0.0L, 0.0L, 0.0L);
                          for (const DgDVec3D& sv : cellSphVerts) cellCenter += sv;
                          if (cellCenter.magnitude() > 0.0L) {
                             cellCenter.normalize();
                             DgRFNetwork tmpNet;
                             const DgGeoSphRF* tmpGeo =
                                   DgGeoSphRF::makeRF(tmpNet, "holeGeo",
                                                      dgg.geoRF().a());
                             DgGeoCoord cGeo(cellCenter.lon(), cellCenter.lat());
                             cGeo.normalize();
                             const DgProjGnomonicRF* tmpGnom =
                                   DgProjGnomonicRF::makeRF(tmpNet, "holeGnom", cGeo);
                             Dg2WayGeoProjConverter(*tmpGeo, *tmpGnom);
                             const DgSphWindow localWin =
                                   DgSphClip::buildCenteredWindow(cellCenter, 70.0L);
                             bool localPre = false;
                             std::shared_ptr<OGRGeometry> localHole =
                                   buildNormalizedGnomonicHole(
                                         *clipHole.sphRing, *tmpGeo, *tmpGnom,
                                         localWin, dgg.projType(),
                                         clipRegion.quadNum(), localPre);
                             if (localHole) {
                                OGRLinearRing cellRing;
                                bool allCellOk = true;
                                for (const DgDVec3D& sv : cellSphVerts) {
                                   if (sv.dot(cellCenter) <= 0.05L) {
                                      allCellOk = false;
                                      break;
                                   }
                                   const DgDVec2D gp =
                                         projectSphToGnom(sv, *tmpGeo, *tmpGnom);
                                   cellRing.addPoint(static_cast<double>(gp.x()),
                                                     static_cast<double>(gp.y()));
                                }
                                if (allCellOk) {
                                   cellRing.closeRings();
                                   OGRPolygon localCell;
                                   localCell.addRing(&cellRing);
                                   if (localHole->Contains(&localCell)) {
                                      accepted = false;
                                      break;
                                   }
                                }
                             }
                          }
                       }
                    }

                    delete snyderHex;
                    if (gnomHex) delete gnomHex;
                 }
              }
           }

           if (accepted) {
#endif
              failure  = false;
              if (op.outOp.buildShapeFileAttributes) {
                 // add the fields for this polygon
                 const std::set<DgDBFfield>& fields = clipRegion.polyFields()[i];
                 for (std::set<DgDBFfield>::iterator it = fields.begin();
                          it != fields.end(); it++)
                   op.outOp.curFields.insert(*it);
              } else { // only need one intersection
                 goto EVALCELL_FINISH;
              }
           }
        }
     }

     // If we are here, we did not fail:
     failure = false;

     goto EVALCELL_FINISH;

EVALCELL_FINISH:

     if (failure)
        throw "Out of memory in evalCell()";
   }

   return accepted;

} // bool SubOpGen::evalCell

////////////////////////////////////////////////////////////////////////////////
bool
SubOpGen::evalCell (DgEvalData* data, DgIVec2D& add2D)
{
   if (op.outOp.buildShapeFileAttributes)
      op.outOp.curFields.clear();

   bool accepted = false;

   if (!data->overageSet.empty())
   {
      std::set<DgIVec2D>::iterator it = data->overageSet.find(add2D);
      if (it != data->overageSet.end()) // found add2D
      {
         accepted = true;

         data->overageSet.erase(it);

         if (op.outOp.buildShapeFileAttributes)
         {
            // add the fields for this polygon

            std::map<DgIVec2D, std::set<DgDBFfield> >::iterator itFields =
                              data->overageFields.find(add2D);
            const std::set<DgDBFfield>& fields = itFields->second;
            for (std::set<DgDBFfield>::iterator it = fields.begin();
                   it != fields.end(); it++)
               op.outOp.curFields.insert(*it);

            data->overageFields.erase(itFields);
         }
         else // only need one intersection
            return true;
      }
   }

   if (op.outOp.buildShapeFileAttributes && accepted)
   {
      evalCell(data->dgg, data->cc1, data->grid,
                      data->clipRegion, add2D);
      return true;
   }

   if (add2D.i() < data->lLeft.i() || add2D.i() > data->uRight.i() ||
       add2D.j() < data->lLeft.j() || add2D.j() > data->uRight.j())
      return false;
   else
      return evalCell(data->dgg, data->cc1, data->grid,
                      data->clipRegion, add2D);

} // bool SubOpGen::evalCell

////////////////////////////////////////////////////////////////////////////////
int
SubOpGen::executeOp (void)
{
   const DgIDGGBase& dgg = op.dggOp.dgg();
   const DgIDGGSBase* dggs = dgg.dggs();

   // set-up the input reference frame
   // this should be moved as much as possible to SubOpIn
   const DgRFBase* chdRF = nullptr;
   const DgRFBase* prtRF = nullptr;
   int clipRes = -1; // will use dggOp res
    if (coarseCellClip) {
        clipRes = clipCellRes;
        if (clipRes < 0 || clipRes > op.dggOp.actualRes)
            ::report("genGrid(): invalid clipCellRes", DgBase::Fatal);
    }
      op.inOp.inSeqNum = op.dggOp.addressTypeToRF(op.inOp.inAddType, op.inOp.inHierNdxSysType, op.inOp.inHierNdxFormType, &op.inOp.pInRF, &op.inOp.hierNdxSystem, &chdRF, &prtRF, clipRes, SubOpDGG::GeographicBoundary::Input);

   if (!op.inOp.pInRF)
      ::report("genGrid(): invalid input RF", DgBase::Fatal);

   // output setup in the SubOpOut object

   ////// do applicable clipping mode /////

   const int maxLine = 1000;
   char buff[maxLine];

   // convert any incoming addresses to seqnums
   // use a set to ensure each cell is printed only once
   // KEVIN currently only works for addresses in files, so not for coarse cells
   // KEVIN: coarse cell only on parameter line
   std::set<uint64_t> seqnums;
   //if (addressGen || coarseCellClip) {
   if (addressGen) {

      op.outOp.nCellsAccepted = 0;
      op.outOp.nCellsTested = 0;

      // read from files or the parameter line
      if (addressFiles) {

         // read-in the sequence numbers from files
         for (const auto &regionfile: regionFiles) {
            DgInputStream fin(regionfile.c_str(), "", DgBase::Fatal);

            while (1) {
               op.outOp.nCellsTested++;

               // get the next line
               fin.getline(buff, maxLine);
               if (fin.eof()) break;

               uint64_t sNum = 0;
               if (op.inOp.inAddType == SeqNum) {
                  if (sscanf(buff, "%" SCNu64, &sNum) != 1)
                     ::report("genGrid(): invalid SEQNUM " + std::string(buff), DgBase::Fatal);
                  } else { // must be some index
                     // parse the address
                     DgLocation* tmpLoc = NULL;
                     tmpLoc = new DgLocation(*op.inOp.pInRF);
                     tmpLoc->fromString(buff, op.inOp.inputDelimiter);
                     dgg.convert(tmpLoc);

                     sNum = static_cast<const DgIDGGBase&>(dgg).bndRF().seqNum(*tmpLoc);
                     delete tmpLoc;
                  }

                  seqnums.insert(sNum);
            }

            fin.close();
         }
      } else {
         // handling the indices on the parameter line would go here
      }
   }

   // generate the cells
   if (addressGen) {
      for (std::set<uint64_t>::iterator i=seqnums.begin();i!=seqnums.end();i++) {

         DgLocation* loc = static_cast<const DgIDGG&>(dgg).bndRF().locFromSeqNum(*i);
         if (!dgg.bndRF().validLocation(*loc)) {
                    dgcerr<<"genGrid(): SEQNUM " << (*i)<< " is not a valid location"<<std::endl;
                    ::report("genGrid(): Invalid SEQNUM found.", DgBase::Fatal);
         }

         op.outOp.nCellsAccepted++;
         outputStatus();

         op.outOp.outputCellAdd2D(*loc);

         delete loc;
      }
/*
   } else if (pointClip) {
      op.outOp.nCellsAccepted = 0;

      std::set<DgQ2DICoord> cells; // To ensure each cell is printed only output once

      // read-in and bin the points
      for (unsigned long fc = 0; fc < regionFiles.size(); fc++) {
         DgInLocFile* pRegionFile = new DgInAIGenFile(op.dggOp.inputGeoRF(), &regionFiles[fc]);
         DgInLocFile& regionFile = *pRegionFile;

         DgLocList points;
         regionFile >> points;
         regionFile.close();
         delete pRegionFile;

         if (op.mainOp.megaVerbose) dgcout << "input: " << points << std::endl;

         dgg.convert(&points);

         if (op.mainOp.megaVerbose) dgcout << " -> " << points << std::endl;

         list<DgLocBase*>::const_iterator it;
         for (it = points.begin(); it != points.end(); it++) {
           DgQ2DICoord q2di = *(dgg.getAddress(*(static_cast<const DgLocation*>(*it))));
           cells.insert(q2di);
         }
      }

      // generate the cells
      for(std::set<DgQ2DICoord>::iterator i=cells.begin(); i!=cells.end(); i++){
        DgLocation* loc = dgg.makeLocation(*i);

        op.outOp.nCellsTested++;
        op.outOp.nCellsAccepted++;
        outputStatus();

        op.outOp.outputCellAdd2D(*loc);

        delete loc;
      }
*/
   } else if (wholeEarth) {
      op.outOp.nCellsAccepted = 0;
      op.outOp.nCellsTested = 0;
      if (!op.dggOp.isSuperfund)
      {
         unsigned long long int startCell = op.outOp.outFirstSeqNum - 1;
         //unsigned long long int startCell = op.outOp.maxCellsPerFile * (op.outOp.outFirstSeqNum - 1);
         DgLocation* addLoc = new DgLocation(dgg.bndRF().first());
         bool more = true;

         // skip cells up to the first desired output file; this needs to be done
         // with seqNum to address converters
         while (op.outOp.nCellsTested < startCell)
         {
            //op.outOp.nCellsAccepted++;
            op.outOp.nCellsTested++;
            outputStatus();

            dgg.bndRF().incrementLocation(*addLoc);
            if (!dgg.bndRF().validLocation(*addLoc))
            {
               more = false;
               break;
            }
         }

         if (more)
         {
            while (op.outOp.nCellsTested < op.outOp.outLastSeqNum)
            {
               op.outOp.nCellsAccepted++;
               op.outOp.nCellsTested++;
               outputStatus();

               op.outOp.outputCellAdd2D(*addLoc);

               dgg.bndRF().incrementLocation(*addLoc);
               if (!dgg.bndRF().validLocation(*addLoc)) break;
            }
         }
         delete addLoc;
      }
      else { // isSuperfund
         for (int q = 0; q < 12; q++) {
            DgHexSF baseTile(*this, 0, 0, 0, 0, true, q);
            baseTile.setType('P');
            baseTile.depthFirstTraversal(*dggs, dgg, op.dggOp.deg(), 2);
         }
      }
   } else { // use clip regions

// USE_GDAL is set in MakeIncludes
#ifdef USE_GDAL
      if (clipGDAL) {
        report("Registering GDAL drivers...", DgBase::Info);
        GDALAllRegister();
      }
#endif

      DgQuadClipRegion clipRegions[12]; // clip regions for each quad
      std::set<DgIVec2D> overageSet[12];     // overage sets
      std::map<DgIVec2D, std::set<DgDBFfield> > overageFields[12]; // associated fields

      try {
         createClipRegions(dgg, clipRegions, overageSet, overageFields);
      } catch (const DgClipperError& e) {
         report(e.what(), DgBase::Fatal);
      } catch (ClipperLib::clipperException& e) {
         dgcerr << "ERROR: clipping preparation failed (" << e.what() << ").\n";
         report("Try reducing the value of parameter clipper_scale_factor and/or breaking-up large clipping polygons.", DgBase::Fatal);
      }

      if (op.outOp.buildShapeFileAttributes)
      {
         if (op.outOp.outCellAttributes)
            op.outOp.cellOutShp->addFields(op.outOp.allFields);

         if (op.outOp.outPointAttributes)
            op.outOp.ptOutShp->addFields(op.outOp.allFields);
      }

      //// now process the cells by quad ////

      const DgContCartRF& cc1 = dgg.ccFrame();
      const DgDiscRF2D& grid = dgg.grid2D();

      dgcout << "\n";
      try {
      for (int q = 0; q < 12; q++)
      {
         if (overageSet[q].empty() && !clipRegions[q].isQuadUsed())
         {
            dgcout << std::string("* No intersections in quad ")
                 << dgg::util::to_string(q) << "." << std::endl;
            continue;
         }

         dgcout << std::string("* Testing quad ") << dgg::util::to_string(q)
              << "... " << std::endl;

         if (op.mainOp.megaVerbose)
            dgcout << "Generating: " << q << " " << clipRegions[q].offset()
                 << " " << clipRegions[q].upperRight() << std::endl;

         DgIVec2D lLeft;
         DgIVec2D uRight;

         if (clipRegions[q].isQuadUsed())
         {
            lLeft = clipRegions[q].offset();
            uRight = clipRegions[q].upperRight();
         }

         // assume isSuperfund
         if (op.dggOp.isSuperfund)
         {
            DgEvalData ed(dgg, cc1, grid, clipRegions[q], overageSet[q],
                          overageFields[q], op.dggOp.deg(), lLeft, uRight);

            DgHexSF baseTile(*this, 0, 0, 0, 0, true, q);
            baseTile.setType('P');
            baseTile.depthFirstTraversal(*dggs, dgg, op.dggOp.deg(), 2, &ed);
         }
         else // !isSuperfund
         {
            DgBoundedRF2D b1(grid, DgIVec2D(0, 0), (uRight - lLeft));
            DgIVec2D tCoord = lLeft; // where are we on the grid?
            while (!overageSet[q].empty() || clipRegions[q].isQuadUsed())
            {
               DgIVec2D coord = tCoord;
               bool accepted = false;

               // first check if there are cells on the overage set

               if (!overageSet[q].empty())
               {
                  if (clipRegions[q].isQuadUsed())
                  {
                     std::set<DgIVec2D>::iterator it = overageSet[q].find(tCoord);
                     if (it != overageSet[q].end()) // found tCoord
                     {
                        accepted = true;
                        overageSet[q].erase(it);
                        if (op.mainOp.megaVerbose) dgcout << "found OVERAGE coord " << coord << std::endl;

                        tCoord -= lLeft;
                        tCoord = b1.incrementAddress(tCoord);
                        if (tCoord == b1.invalidAdd())
                           clipRegions[q].setIsQuadUsed(false);

                        tCoord += lLeft;
                     }
                     else
                     {
                        std::set<DgIVec2D>::iterator it = overageSet[q].begin();
                        if (*it < tCoord)
                        {
                           accepted = true;
                           coord = *it;
                           overageSet[q].erase(it);
                           if (op.mainOp.megaVerbose) dgcout << "processing OVERAGE " << coord << std::endl;
                        }
                        else
                        {
                           tCoord -= lLeft;
                           tCoord = b1.incrementAddress(tCoord);
                           if (tCoord == b1.invalidAdd())
                              clipRegions[q].setIsQuadUsed(false);

                           tCoord += lLeft;
                        }
                     }
                  }
                  else
                  {
                     std::set<DgIVec2D>::iterator it = overageSet[q].begin();
                     coord = *it;
                     overageSet[q].erase(it);
                     accepted = true;
                     if (op.mainOp.megaVerbose) dgcout << "processing OVERAGE " << coord << std::endl;
                  }
               }
               else if (clipRegions[q].isQuadUsed())
               {
                  tCoord -= lLeft;
                  tCoord = b1.incrementAddress(tCoord);
                  if (tCoord == b1.invalidAdd())
                     clipRegions[q].setIsQuadUsed(false);

                  tCoord += lLeft;
               }

               // skip subfrequency cells as appropriate if doing classII
               // (this should all be done using the seqNum methods, would be
               // much cleaner)

               if (op.mainOp.megaVerbose) {
                  dgcout << "# testing coord: " << coord << std::endl;
                  //dgcout << "DGG: " << dgg << std::endl;
               }
/* this gets checked in evalCell
                if (op.dggOp.gridTopo == Hexagon && !dgg.isClassI()) {
                    printf("HERE\n");
                    fflush(stdout);
                    if ((coord.j() + coord.i()) % 3) continue;
                }
 */

               outputStatus();

               if (!accepted)
                  accepted = evalCell(dgg, cc1, grid, clipRegions[q], coord);

               if (!accepted) continue;

               // if we're here we have a good one

               op.outOp.nCellsAccepted++;
               //cout << "XX " << q << " " << coord << std::endl;

               DgLocation* addLoc = dgg.makeLocation(DgQ2DICoord(q, coord));
               op.outOp.outputCellAdd2D(*addLoc);
	           delete addLoc;

               // check for special cases
               if (q == 0 || q == 11) break; // only one cell
            }
         } // else !dp.isSuperfund

         dgcout << "...quad " << q << " complete." << std::endl;
      }
      } catch (const DgClipperError& e) {
         report(e.what(), DgBase::Fatal);
      } catch (ClipperLib::clipperException& e) {
         dgcerr << "ERROR: cell clipping failed (" << e.what() << ").\n";
         report("Try reducing the value of parameter clipper_scale_factor.", DgBase::Fatal);
      }

   } // end if wholeEarth else

   dgcout << "\n** grid generation complete **" << std::endl;
   outputStatus(true);
   if (!wholeEarth && !addressGen)
      dgcout << "acceptance rate is " <<
          100.0 * (long double) op.outOp.nCellsAccepted / (long double) op.outOp.nCellsTested <<
          "%" << std::endl;

   dgcout << std::endl;

   return 0;

} // int SubOpGen::executeOp

////////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
ClipperLib::Paths*
SubOpGen::intersectPolyWithQuad (const std::vector<DgDVec3D>& preclippedSph,
                                 const DgIDGGBase& dgg,
                                 DgQuadClipRegion& clipRegion,
                                 long double& effectiveScaleOut,
                                 ClipperLib::Path& subjIntOut)
//
// caller takes responsibility for the returned memory
//
{
   subjIntOut.clear();
   if (preclippedSph.size() < 3)
      return new ClipperLib::Paths();

   //// verify gnomonic horizon domain on actual vertices handed to the chart
   const DgDVec3D& chartCenter = clipRegion.quadInfo().centerSph;
   std::vector<DgDVec2D> subjGnom;
   subjGnom.reserve(preclippedSph.size());
   for (size_t i = 0; i < preclippedSph.size(); ++i) {
      const DgDVec3D& sv = preclippedSph[i];
      if (!sv.isFinite() || sv.dot(chartCenter) <= 0.05L) {
         std::ostringstream msg;
         msg << "pre-clipped vertex lies outside safe gnomonic horizon for quad "
             << clipRegion.quadNum() << " (dot=" << sv.dot(chartCenter) << ")";
         report(msg.str(), DgBase::Fatal);
      }
      subjGnom.push_back(projectSphToGnom(sv, dgg.geoRF(), clipRegion.gnomProj()));
   }

   //// choose a common safe internal gnomonic scale G for subject and mask
   long double maxAbsCoord = 0.0L;
   for (const DgDVec2D& bp : clipRegion.gnomBndryPts()) {
      if (!std::isfinite(bp.x()) || !std::isfinite(bp.y())) {
         throw DgClipperError(formatClipperContext(
               "gnomonic_quad_boundary", dgg.projType(), clipRegion.quadNum(),
               &bp, "gnomonic_metres", dgclip::kTargetGnomonicScale, nullptr,
               "non-finite quad boundary coordinate"));
      }
      maxAbsCoord = std::max(maxAbsCoord, std::max(std::fabsl(bp.x()), std::fabsl(bp.y())));
   }
   for (const DgDVec2D& p0 : subjGnom) {
      if (!std::isfinite(p0.x()) || !std::isfinite(p0.y())) {
         throw DgClipperError(formatClipperContext(
               "gnomonic_subject", dgg.projType(), clipRegion.quadNum(),
               &p0, "gnomonic_metres", dgclip::kTargetGnomonicScale, nullptr,
               "non-finite gnomonic subject coordinate"));
      }
      maxAbsCoord = std::max(maxAbsCoord, std::max(std::fabsl(p0.x()), std::fabsl(p0.y())));
   }

   const long double gnomScale =
         dgclip::selectSafeGnomonicScale(maxAbsCoord, ClipperLib::hiRange);
   if (!(gnomScale > 0.0L) || !std::isfinite(gnomScale)) {
      const DgDVec2D extent(maxAbsCoord, maxAbsCoord);
      throw DgClipperError(formatClipperContext(
            "gnomonic_scale_selection", dgg.projType(), clipRegion.quadNum(),
            &extent, "gnomonic_metres", gnomScale, nullptr,
            "unable to select safe internal gnomonic scale"));
   }
   effectiveScaleOut = gnomScale;

   ensureGnomonicQuadContour(clipRegion, gnomScale, dgg.projType());

   //// now create a clipper poly version at the common scale G
   ClipperLib::Paths clpPoly(1);
   clpPoly[0].reserve(subjGnom.size());
   subjIntOut.reserve(subjGnom.size());

   for (size_t i = 0; i < subjGnom.size(); i++) {
      const DgDVec2D& p0 = subjGnom[i];
      if (op.mainOp.megaVerbose) dgcout << "clipper: \n" << " i: " << i << " " << p0 << std::endl;

      const ClipperLib::IntPoint ip = checkedToClipperPoint(
            p0, gnomScale, "gnomonic_subject", dgg.projType(),
            clipRegion.quadNum(), "gnomonic_metres");
      clpPoly[0] << ip;
      subjIntOut.push_back(ip);
   }

   //// find the intersections

   ClipperLib::Paths* solution = new ClipperLib::Paths();
   ClipperLib::Clipper c;
   const bool subjAccepted = c.AddPaths(clpPoly, ClipperLib::ptSubject, true);
   const bool clipAccepted = c.AddPaths(clipRegion.gnomBndry(), ClipperLib::ptClip, true);

   if (subjAccepted && clipAccepted) {
      if (!c.Execute(ClipperLib::ctIntersection, *solution,
                     ClipperLib::pftNonZero, ClipperLib::pftNonZero)) {
         delete solution;
         throw DgClipperError(formatClipperContext(
               "gnomonic_intersection_execute", dgg.projType(),
               clipRegion.quadNum(), nullptr, "gnomonic_metres", gnomScale,
               nullptr, "Clipper::Execute returned false"));
      }
   }

   return solution;
} // ClipperLib::Paths* SubOpGen::intersectPolyWithQuad

static DgDVec3D unitVector(const DgGeoCoord& point)
{
   return DgDVec3D::fromLatLon(point.lat(), point.lon()).normalized();
}

static std::vector<DgDVec3D> sphericalRing(const DgPolygon& ring, const DgGeoSphRF& geo)
{
   std::vector<DgDVec3D> vertices;
   vertices.reserve(ring.size());
   for (int i = 0; i < ring.size(); ++i)
      vertices.push_back(unitVector(*geo.getAddress(ring[i])));
   return vertices;
}

//////////////////////////////////////////////////////////////////////////////
void
SubOpGen::processOneClipPoly (DgPolygon& polyIn, const DgIDGGBase& dgg,
             const DgQuadSeams& seams,
             DgQuadClipRegion clipRegions[], DgInShapefileAtt* pAttributeFile)
{
   if (op.mainOp.megaVerbose) dgcout << "processOneClipPoly input: " << polyIn << std::endl;
   dgg.geoRF().convert(polyIn);
   if (op.mainOp.megaVerbose) dgcout << "-> geoRF: " << polyIn << std::endl;

   if (geoDens > 0.000000000001)
      DgGeoSphRF::densify(polyIn, geoDens);

   if (op.mainOp.megaVerbose) dgcout << "densified: " << polyIn << std::endl;

   const auto rawExterior = sphericalRing(polyIn, dgg.geoRF());
   DgSphRing exteriorRing;
   std::string ringErr;
   const DgSphRingStatus extStatus =
         DgSphClip::buildRing(rawExterior, exteriorRing, &ringErr);
   if (extStatus == DgSphRingStatus::TooFewVertices) return;
   if (extStatus != DgSphRingStatus::OK) {
      report("processOneClipPoly(): " + ringErr, DgBase::Fatal);
   }

#ifdef USE_GDAL
   // Allow the fast Q2DD-space hole shortcut ONLY when geometric checks place
   // every vertex strictly inside the intended quad interior (positive margin
   // from all four true spherical quad seams).
   struct HoleRing {
      int strictOwner;
      std::shared_ptr<DgSphRing> ring;
   };
   std::vector<HoleRing> holeRings;
   if (useHoles) {
      static constexpr long double kHoleInteriorMargin = 1.0e-9L;
      for (const DgPolygon* hole : polyIn.holes()) {
         const auto rawHole = sphericalRing(*hole, dgg.geoRF());
         std::shared_ptr<DgSphRing> sphHole(new DgSphRing());
         std::string holeErr;
         const DgSphRingStatus hStatus =
               DgSphClip::buildRing(rawHole, *sphHole, &holeErr);
         if (hStatus == DgSphRingStatus::TooFewVertices) continue;
         if (hStatus != DgSphRingStatus::OK) {
            report("processOneClipPoly() hole: " + holeErr, DgBase::Fatal);
         }

         int strictOwner = -1;
         for (int qCand = 1; qCand <= 10; ++qCand) {
            const DgQuadInfo& qi = seams.quad(qCand);
            bool allStrictlyInside = true;
            for (const DgDVec3D& sv : sphHole->vertices) {
               for (int e = 0; e < 4; ++e) {
                  if (sv.dot(qi.edges[e].inwardNormal) <= kHoleInteriorMargin) {
                     allStrictlyInside = false;
                     break;
                  }
               }
               if (!allStrictlyInside) break;
            }
            if (allStrictlyInside) {
               strictOwner = qCand;
               break;
            }
         }
         holeRings.push_back({ strictOwner, std::move(sphHole) });
      }
   }
#endif

   for (int q = 1; q < 11; q++) {
      DgQuadClipRegion& cr = clipRegions[q];
      const DgQuadInfo& qi = cr.quadInfo();
      const std::array<DgDVec3D, 4> trueNormals = {
         qi.edges[0].inwardNormal,
         qi.edges[1].inwardNormal,
         qi.edges[2].inwardNormal,
         qi.edges[3].inwardNormal
      };

      if (!DgSphClip::ringMeetsConvexRegion(exteriorRing, trueNormals, qi.centerSph))
         continue;

      std::vector<DgDVec3D> preclippedSph;
      DgSphClip::preclipRingToWindow(exteriorRing, cr.preclipWindow(), preclippedSph);
      if (preclippedSph.size() < 3) continue;

      if (op.mainOp.megaVerbose) dgcout << "INTERSECTING quad " << q << std::endl;

      long double effectiveGnomScale = 0.0L;
      ClipperLib::Path subjInt;
      ClipperLib::Paths* solution =
                intersectPolyWithQuad (preclippedSph, dgg, cr,
                                       effectiveGnomScale, subjInt);

      if (solution->size() == 0) {
         if (op.mainOp.megaVerbose)
            dgcout << "no intersection in quad " << q << std::endl;

         delete solution;
         continue;
      }

      // if we're here we have intersection(s)
      if (op.mainOp.megaVerbose)
         dgcout << solution->size() << " intersections FOUND in quad " << q << std::endl;

#ifdef USE_GDAL
      bool quadHolesBuilt = false;
      std::vector<DgClippingHole> quadPreparedHoles;
#endif
      auto updateIJBounds = [&](const DgDVec2D& pt) {
         DgLocation* tloc = dgg.ccFrame().makeLocation(pt);
         dgg.grid2D().convert(tloc);
         const DgIVec2D& coord = *dgg.grid2D().getAddress(*tloc);

         if (coord.i() < cr.offset().i())
            cr.setOffset(DgIVec2D(coord.i(), cr.offset().j()));

         if (coord.j() < cr.offset().j())
            cr.setOffset(DgIVec2D(cr.offset().i(), coord.j()));

         if (coord.i() > cr.upperRight().i())
            cr.setUpperRight(DgIVec2D(coord.i(), cr.upperRight().j()));

         if (coord.j() > cr.upperRight().j())
            cr.setUpperRight(DgIVec2D(cr.upperRight().i(), coord.j()));

         delete tloc;
      };

      for (size_t i = 0; i < solution->size(); i++) {

         // Convert every clipped vertex into quad q's Q2DD frame using true
         // seam identification, genuine-interior preservation, exact spherical
         // crossing recovery, and affine seam transfer.
         std::vector<DgDVec2D> q2ddVerts;
         q2ddVerts.reserve((*solution)[i].size());
         for (size_t j = 0; j < (*solution)[i].size(); j++) {
            const DgDVec2D q2 = convertClippedVertexToQ2DD(
                  (*solution)[i][j], effectiveGnomScale, dgg, seams, cr,
                  preclippedSph, subjInt);
            if (q2ddVerts.empty() || q2ddVerts.back().distance(q2) > 1.0e-15L)
               q2ddVerts.push_back(q2);
         }
         while (q2ddVerts.size() > 1 &&
                q2ddVerts.back().distance(q2ddVerts.front()) <= 1.0e-15L) {
            q2ddVerts.pop_back();
         }

         if (q2ddVerts.size() < 3) continue;

         // Build the clipping poly in the representation this backend consumes
         // and discard contours that collapse in that representation.
         DgClippingPoly clipPoly;
         long double pieceMinX = std::numeric_limits<long double>::max();
         long double pieceMinY = std::numeric_limits<long double>::max();
         long double pieceMaxX = std::numeric_limits<long double>::lowest();
         long double pieceMaxY = std::numeric_limits<long double>::lowest();

         if (polyclipAlgo == CLIPPER1) {
            const long double q2ddScale = static_cast<long double>(clipperFactor);
            ClipperLib::Paths cfinVerts(1);
            cfinVerts[0].reserve(q2ddVerts.size());
            for (const DgDVec2D& p0 : q2ddVerts) {
               const ClipperLib::IntPoint ip = checkedToClipperPoint(
                     p0, q2ddScale, "q2dd_exterior", dgg.projType(), q, "q2dd");
               cfinVerts[0] << ip;
               const long double qx = static_cast<long double>(ip.X) * invClipperFactor;
               const long double qy = static_cast<long double>(ip.Y) * invClipperFactor;
               pieceMinX = std::min(pieceMinX, std::min(p0.x(), qx));
               pieceMinY = std::min(pieceMinY, std::min(p0.y(), qy));
               pieceMaxX = std::max(pieceMaxX, std::max(p0.x(), qx));
               pieceMaxY = std::max(pieceMaxY, std::max(p0.y(), qy));
            }

            bool usable = std::fabs(ClipperLib::Area(cfinVerts[0])) > 0.0;
            if (!usable) {
               ClipperLib::Paths simplified;
               ClipperLib::SimplifyPolygon(cfinVerts[0], simplified,
                                           ClipperLib::pftNonZero);
               usable = !simplified.empty();
            }
            if (!usable) continue;

            // Pad bounding box conservatively to cover cell rounding in CLIPPER1.
            pieceMinX -= invClipperFactor;
            pieceMinY -= invClipperFactor;
            pieceMaxX += invClipperFactor;
            pieceMaxY += invClipperFactor;

            clipPoly.exterior = std::move(cfinVerts);
         }
#ifdef USE_GDAL
         else {
            OGRLinearRing ring;
            for (const DgDVec2D& p0 : q2ddVerts) {
               const double dx = static_cast<double>(p0.x());
               const double dy = static_cast<double>(p0.y());
               ring.addPoint(dx, dy);
               pieceMinX = std::min(pieceMinX, std::min(p0.x(), static_cast<long double>(dx)));
               pieceMinY = std::min(pieceMinY, std::min(p0.y(), static_cast<long double>(dy)));
               pieceMaxX = std::max(pieceMaxX, std::max(p0.x(), static_cast<long double>(dx)));
               pieceMaxY = std::max(pieceMaxY, std::max(p0.y(), static_cast<long double>(dy)));
            }
            ring.closeRings();
            clipPoly.gdalExterior.addRing(&ring);

            const double gdalArea = clipPoly.gdalExterior.get_Area();
            if (!(gdalArea > 0.0) || !std::isfinite(gdalArea)) continue;

            const long double epsPad = 16.0L * static_cast<long double>(DBL_EPSILON);
            pieceMinX -= epsPad;
            pieceMinY -= epsPad;
            pieceMaxX += epsPad;
            pieceMaxY += epsPad;
         }

         if (!quadHolesBuilt) {
            for (size_t h = 0; h < holeRings.size(); ++h) {
               const HoleRing& hr = holeRings[h];
               const bool meets =
                     (hr.strictOwner == q) ||
                     DgSphClip::ringMeetsConvexRegion(
                           *hr.ring, cr.preclipWindow().normals,
                           cr.preclipWindow().center);
               if (!meets) continue;

               DgClippingHole clipHole;
               if (hr.strictOwner == q) {
                  clipHole.isGnomonic = false;
                  clipHole.isPreclipped = false;
                  OGRLinearRing ring;
                  for (const DgDVec3D& sv : hr.ring->vertices) {
                     DgGeoCoord gc(sv.lon(), sv.lat());
                     gc.normalize();
                     DgLocation* tloc = dgg.geoRF().makeLocation(gc);
                     dgg.q2ddRF().convert(tloc);
                     const DgQ2DDCoord q2v = *dgg.q2ddRF().getAddress(*tloc);
                     delete tloc;
                     ring.addPoint(static_cast<double>(q2v.coord().x()),
                                   static_cast<double>(q2v.coord().y()));
                  }
                  ring.closeRings();
                  OGRPolygon* ogrPoly = new OGRPolygon();
                  ogrPoly->addRing(&ring);
                  clipHole.hole = wrapOGRGeometry(ogrPoly);
               } else {
                  clipHole.isGnomonic = true;
                  clipHole.sphRing = hr.ring;
                  clipHole.hole = buildNormalizedGnomonicHole(
                        *hr.ring, dgg.geoRF(), cr.gnomProj(),
                        cr.preclipWindow(), dgg.projType(), q,
                        clipHole.isPreclipped);
               }
               if (clipHole.hole)
                  quadPreparedHoles.push_back(std::move(clipHole));
            }
            quadHolesBuilt = true;
         }

         clipPoly.holes = quadPreparedHoles;
#endif
         // Accept usable contour: mark quad used, update bounds, store poly and attributes.
         cr.setIsQuadUsed(true);
         if (pieceMinX < cr.minx()) cr.setMinx(pieceMinX);
         if (pieceMinY < cr.miny()) cr.setMiny(pieceMinY);
         if (pieceMaxX > cr.maxx()) cr.setMaxx(pieceMaxX);
         if (pieceMaxY > cr.maxy()) cr.setMaxy(pieceMaxY);

         cr.clpPolys().push_back(std::move(clipPoly));

         //// add the attributes for this polygon
         if (op.outOp.buildShapeFileAttributes) {
            const std::set<DgDBFfield>& fields = pAttributeFile->curObjFields();
            cr.polyFields().push_back(fields);
         }

         //// update the i,j bounds for this quad
         for (const DgDVec2D& p0 : q2ddVerts)
            updateIJBounds(p0);
         if (polyclipAlgo == CLIPPER1) {
            updateIJBounds(DgDVec2D(pieceMinX, pieceMinY));
            updateIJBounds(DgDVec2D(pieceMaxX, pieceMinY));
            updateIJBounds(DgDVec2D(pieceMaxX, pieceMaxY));
            updateIJBounds(DgDVec2D(pieceMinX, pieceMaxY));
         }
      }

      delete solution;
   }

} // void SubOpGen::processOneClipPoly

//////////////////////////////////////////////////////////////////////////////
void
SubOpGen::createClipRegions (const DgIDGGBase& dgg,
             DgQuadClipRegion clipRegions[], std::set<DgIVec2D> overageSet[],
             std::map<DgIVec2D, std::set<DgDBFfield> > overageFields[])
{
   dgcout << "\n* building clipping regions..." << std::endl;

   // initialize the i,j bounds
   for (int q = 1; q < 11; q++) {
      clipRegions[q].setQuadNum(q);
      clipRegions[q].setOffset(DgIVec2D(dgg.maxD(), dgg.maxJ()));
      clipRegions[q].setUpperRight(DgIVec2D(0, 0));
   }

   // Build canonical true spherical quad boundaries and enlarged pre-clip windows
   if (op.mainOp.megaVerbose)
      dgcout << "creating canonical gnomonic quad boundaries..." << std::endl;

   DgQuadSeams seams(dgg.projTriRF().sphIcosa());

   for (int q = 1; q < 11; q++) {

      if (op.mainOp.megaVerbose) dgcout << "quad " << q << std::endl;

      const DgQuadInfo& qi = seams.quad(q);
      clipRegions[q].setQuadInfo(qi);
      clipRegions[q].setPreclipWindow(DgSphClip::buildEnlargedWindow(qi, 15.0L));

      DgGeoCoord centerGeo(qi.centerSph.lon(), qi.centerSph.lat());
      centerGeo.normalize();

      clipRegions[q].setGnomProj(DgProjGnomonicRF::makeRF(dgg.network(),
           std::string("gnom") + dgg::util::to_string(q, 2),
           centerGeo));

      Dg2WayGeoProjConverter(dgg.geoRF(), clipRegions[q].gnomProj());

      // Store the unscaled true quad corners in gnomonic metres; the integer
      // Clipper contour is built and cached per effective internal scale G on demand.
      clipRegions[q].gnomBndryPts().clear();
      clipRegions[q].gnomBndryPts().reserve(4);
      for (int c = 0; c < 4; ++c) {
         clipRegions[q].gnomBndryPts().push_back(
               projectSphToGnom(qi.corners[c].sph, dgg.geoRF(),
                                clipRegions[q].gnomProj()));
      }
      clipRegions[q].gnomBndry().clear();
      clipRegions[q].setGnomBndryScale(0.0L);
   }

   // load the clipping polygons or points
   if (regionClip || pointClip) {

      //// read in the region boundary files
      for (unsigned long fc = 0; fc < regionFiles.size(); fc++) {

         DgInLocFile* pRegionFile = NULL;
         DgInShapefileAtt* pAttributeFile = NULL;
         if (clipAIGen)
            pRegionFile = new DgInAIGenFile(op.dggOp.inputGeoRF(), &regionFiles[fc]);
         else if (clipShape) {
            if (op.outOp.buildShapeFileAttributes) {

               pRegionFile = pAttributeFile =
                     new DgInShapefileAtt(op.dggOp.inputGeoRF(), &regionFiles[fc]);

               // add any new fields to the global list
               const std::set<DgDBFfield>& fields = pAttributeFile->fields();
               for (std::set<DgDBFfield>::iterator it = fields.begin();
                    it != fields.end(); it++) {
                  if (it->fieldName() == "global_id") continue;

                  std::set<DgDBFfield>::iterator cur = op.outOp.allFields.find(*it);
                  if (cur == op.outOp.allFields.end()) // new field
                     op.outOp.allFields.insert(*it);
                  else if (cur->type() != it->type())
                     report("input files contain incompatible definitions "
                            "of attribute field " + it->fieldName(), DgBase::Fatal);
               }
            } else {
               pRegionFile = new DgInShapefile(op.dggOp.inputGeoRF(), &regionFiles[fc]);
            }
#ifdef USE_GDAL
         } else if (clipGDAL) {
               pRegionFile = new DgInGdalFile(op.dggOp.inputDeg(), &regionFiles[fc]);
#endif
         } else {
               report("invalid clip file parameters.", DgBase::Fatal);
         }

         DgInLocFile& regionFile = *pRegionFile;

         if (!regionFile.isPointFile()) {
            // read in each poly
            while (true) {
               DgPolygon v;
               regionFile >> v;
               if (regionFile.isEOF()) break;

               // add to the clipRegions
               processOneClipPoly(v, dgg, seams, clipRegions, pAttributeFile);
            }
         } else { // point file

            // read in each point and add to sets
            while (true) {

               DgLocVector v;
               regionFile >> v;
               if (regionFile.isEOF()) break;

               if (op.mainOp.megaVerbose) dgcout << "input: " << v << std::endl;

               dgg.convert(&v);
               for (int i = 0; i < v.size(); i++) {

                  const DgQ2DICoord& q2di = *dgg.getAddress(v[i]);
                  int q = q2di.quadNum();
                  const DgIVec2D& coord = q2di.coord();
                  clipRegions[q].setIsQuadUsed(true);

                  clipRegions[q].points().insert(coord);

                  //// add the attributes for this point
                  if (op.outOp.buildShapeFileAttributes) {
                     const std::set<DgDBFfield>& fields =
                           pAttributeFile->curObjFields();
                     clipRegions[q].ptFields().insert(
                           std::pair<DgIVec2D, std::set<DgDBFfield> >(coord, fields));
                  }

                  //// update the i,j bounds for this quad

                  if (coord.i() < clipRegions[q].offset().i())
                     clipRegions[q].setOffset(
                        DgIVec2D(coord.i(), clipRegions[q].offset().j()));

                  if (coord.j() < clipRegions[q].offset().j())
                     clipRegions[q].setOffset(
                        DgIVec2D(clipRegions[q].offset().i(), coord.j()));

                  if (coord.i() > clipRegions[q].upperRight().i())
                     clipRegions[q].setUpperRight(
                      DgIVec2D(coord.i(), clipRegions[q].upperRight().j()));

                  if (coord.j() > clipRegions[q].upperRight().j())
                     clipRegions[q].setUpperRight(
                      DgIVec2D(clipRegions[q].upperRight().i(), coord.j()));
               }
            }
         }

         regionFile.close();
         delete pRegionFile;
      }
   } else if (coarseCellClip) {

      // check for valid state
      if (dgg.gridTopo() != dgg::topo::Hexagon)
          ::report("clip_subset_type of COARSE_CELLS only implemented for hexagon grids",
                   DgBase::Fatal);

      if (clipCellRes >= op.dggOp.actualRes)
          ::report("clip_cell_res must be less than the grid resolution being generated",
                   DgBase::Fatal);

      if (clipCellRes == 0)
          ::report("clip_cell_res must be greater than 0", DgBase::Fatal);

      // get the clipping cell dgg resolution
      const DgIDGGBase& clipDgg = dgg.dggs()->idggBase(clipCellRes);

//cout << "INRF: " << *op.inOp.pInRF << std::endl;
//cout << "CLIPDGG: " << clipDgg << std::endl;
      // the coarse clipping cells
      // use a set to avoid duplicates
      std::set<uint64_t> clipSeqNums;

      // Parse one clipping-cell address and add its sequence number. Return
      // the first unconsumed character so multipart addresses can share the
      // space delimiter with the address list.
      auto addClipCell = [&](const char* address) -> const char* {
         uint64_t sNum = 0;
         if (op.inOp.inSeqNum) {
            if (sscanf(address, "%" SCNu64, &sNum) != 1)
               ::report("gridgen(): invalid coarse cell sequence number " +
                         std::string(address), DgBase::Fatal);
         } else { // must be indexToPoly
            // parse the address
            DgLocation tmpLoc(*op.inOp.pInRF);
            const char* next = tmpLoc.fromString(address,
                                                 op.inOp.inputDelimiter);
            clipDgg.convert(&tmpLoc);

            sNum = static_cast<const DgIDGGBase&>(clipDgg).bndRF().seqNum(tmpLoc);
            clipSeqNums.insert(sNum);
            return next;
         }

         clipSeqNums.insert(sNum);
         return nullptr;
      };

      if (addressFiles) {
         const int maxAddressLine = 1000;
         char addressBuffer[maxAddressLine];
         for (const auto& regionFile: regionFiles) {
            DgInputStream input(regionFile.c_str(), "", DgBase::Fatal);
            while (true) {
               input.getline(addressBuffer, maxAddressLine);
               if (input.eof()) break;
               if (addressBuffer[0] != '\0')
                  addClipCell(addressBuffer);
            }
            input.close();
         }
      } else {
         const bool multiPartSpaceDelimited =
             op.inOp.inputDelimiter == ' ' &&
             op.inOp.inAddType != dgg::addtype::SeqNum &&
             op.inOp.inAddType != dgg::addtype::HierNdx;

         if (multiPartSpaceDelimited) {
            const char* next = clipCellsStr.c_str();
            while (next && *next) {
               while (*next == ' ') next++;
               if (!*next) break;

               const char* current = next;
               next = addClipCell(current);
               if (next && next <= current)
                  ::report("gridgen(): unable to parse clip_cell_addresses",
                           DgBase::Fatal);
            }
         } else {
            std::vector<std::string> clipCellAddressStrs;
            dgg::util::ssplit(clipCellsStr, clipCellAddressStrs);
            for (const auto& address: clipCellAddressStrs)
               addClipCell(address.c_str());
         }
      }
//cout << " sNum: " << sNum << std::endl;

      // add the cell boundaries to the clip regions
      for (std::set<uint64_t>::iterator i = clipSeqNums.begin();
             i != clipSeqNums.end(); i++){

        DgLocation* loc = static_cast<const DgIDGG&>(clipDgg).bndRF().locFromSeqNum(*i);
//cout << " clip seq num " << *i << " " << *loc << std::endl;
        if (!clipDgg.bndRF().validLocation(*loc)) {
          dgcerr << "genGrid(): invalid clipping cell res: " << clipCellRes
                    << " address: " << (*i)<< std::endl;
          ::report("genGrid(): Invalid clipping cell address found.", DgBase::Fatal);
        }

        DgPolygon verts(clipDgg);
        clipDgg.setVertices(*loc, verts, nClipCellDensify,
                             op.outOp.edgeCrossings);

        // add to the clipRegions
        processOneClipPoly(verts, dgg, seams, clipRegions, NULL);

        delete loc;
      }
   } else {
        ::report("genGrid(): Invalid clipping choices.", DgBase::Fatal);
   }

   //// adjust the bounds for boundary buffers if needed ////

   // Class III cell vertices extend two substrate index rows from a Class I
   // center and three from a Class II center. A polygon edge can cross a cell
   // even when both of its endpoints quantize to other cells, so its center
   // can be as far as twice that reach beyond the endpoints' index bounds.
   // Cells owned by a neighboring quad can lie two rows beyond its edge.
   const long long int quadOverRows = (dgg.isClassIII()) ? 2 : 0;
   int skipVal = (op.dggOp.aperture == 3) ? 3 : 1;
   if (dgg.isClassIII()) skipVal = dgg.isClassI() ? 4 : 6;
   for (int q = 1; q < 11; q++) {
      if (!clipRegions[q].isQuadUsed()) continue;

      if (op.mainOp.megaVerbose) {
         dgcout << "POLY FINAL: ";
         dgcout << "q: " << q << " " << clipRegions[q].offset()
                   << " " << clipRegions[q].upperRight() << std::endl;
      }

      // create a buffer zone if applicable

      if (op.dggOp.gridTopo == Triangle || op.dggOp.gridTopo == Hexagon) {

         // build the adjusted minimum

         DgIVec2D newOff(clipRegions[q].offset().i() - skipVal,
                         clipRegions[q].offset().j() - skipVal);

         if (newOff.i() < 0) {
            if (quadOverRows) clipRegions[q].setUnderI(true);
            newOff = DgIVec2D(0, newOff.j());
         }

         if (newOff.j() < 0) {
            if (quadOverRows) clipRegions[q].setUnderJ(true);
            newOff = DgIVec2D(newOff.i(), 0);
         }

         // build the adjusted upper right; track for quad overage

         DgIVec2D newUR(clipRegions[q].upperRight());

         if (newUR.i() <= dgg.maxI())
            newUR = DgIVec2D(newUR.i() + skipVal, newUR.j());

         if (newUR.j() <= dgg.maxJ())
            newUR = DgIVec2D(newUR.i(), newUR.j() + skipVal);

         if (newUR.i() > dgg.maxI()) {
            clipRegions[q].setOverI(true);
            newUR = DgIVec2D(dgg.maxI(), newUR.j());
         }

         if (newUR.j() > dgg.maxJ()) {
            clipRegions[q].setOverJ(true);
            newUR = DgIVec2D(newUR.i(), dgg.maxJ());
         }

         clipRegions[q].setUpperRight(newUR);
         clipRegions[q].setOffset(newOff);

         if (op.mainOp.megaVerbose) {
            dgcout << "AFTER ADJUSTMENT: ";
            dgcout << "q: " << q << " " << clipRegions[q].offset()
                << " " << clipRegions[q].upperRight() << std::endl;
         }
      }
   }

   //////// now do a quad at a time ///////

   // look for possible overage

   op.outOp.nCellsTested = 0;
   op.outOp.nCellsAccepted = 0;
   op.dggOp.nSamplePts = 0;

   const DgContCartRF& cc1 = dgg.ccFrame();
   const DgDiscRF2D& grid = dgg.grid2D();

   if (!dgg.isCongruent()) {

      const long long int topEdgeI = dgg.maxI() + 1;
      const long long int topEdgeJ = dgg.maxJ() + 1;

      for (int q = 1; q < 11; q++) {
         DgQuadClipRegion& cr = clipRegions[q];
         if (!cr.isQuadUsed()) continue;

         if (op.mainOp.verbosity > 0)
            dgcout << "Checking OVERAGE quad " << q << std::endl;

         // the cells of this quad's clip region that lie beyond the quad's
         // edges (and so are owned by a neighboring quad) are tested here
         // against this quad's portion of the clipping polygons, and any
         // hits are transferred to their owning quad
         const long long int iLo = cr.underI() ? -quadOverRows : cr.offset().i();
         const long long int jLo = cr.underJ() ? -quadOverRows : cr.offset().j();
         const long long int iHi = cr.overI() ? topEdgeI + quadOverRows
                                              : cr.upperRight().i();
         const long long int jHi = cr.overJ() ? topEdgeJ + quadOverRows
                                              : cr.upperRight().j();

         auto testCell = [&](long long int i, long long int j) {
            const DgIVec2D coord(i, j);

            // cells beyond two edges belong to no quad except at the quad's
            // far corner (see DgQ2DDtoIConverter)
            const bool oI = i > dgg.maxI(), oJ = j > dgg.maxJ();
            const int numOver = oI + oJ + (i < 0) + (j < 0);
            if (numOver > 1 && !(oI && oJ)) return;

            if (op.outOp.buildShapeFileAttributes)
               op.outOp.curFields.clear();

            if (evalCell(dgg, cc1, grid, cr, coord))
               addQuadOverage(dgg, q, coord, overageSet, overageFields);
         };

         // check for over J
         if (cr.overJ()) {
            for (long long int j = topEdgeJ; j <= jHi; j++)
               for (long long int i = iLo; i <= cr.upperRight().i(); i++)
                  testCell(i, j);
         }

         // check for over I
         if (cr.overI()) {
            for (long long int i = topEdgeI; i <= iHi; i++)
               for (long long int j = jLo; j <= jHi; j++)
                  testCell(i, j);
         }

         // check for under J (Class III only)
         if (cr.underJ()) {
            for (long long int j = jLo; j < 0; j++)
               for (long long int i = cr.offset().i(); i <= cr.upperRight().i(); i++)
                  testCell(i, j);
         }

         // check for under I (Class III only)
         if (cr.underI()) {
            for (long long int i = iLo; i < 0; i++)
               for (long long int j = cr.offset().j(); j <= cr.upperRight().j(); j++)
                  testCell(i, j);
         }
      }
   }

} // void SubOpGen::createClipRegions

////////////////////////////////////////////////////////////////////////////////
void
SubOpGen::addQuadOverage (const DgIDGGBase& dgg, int q, const DgIVec2D& coord,
             std::set<DgIVec2D> overageSet[],
             std::map<DgIVec2D, std::set<DgDBFfield> > overageFields[])
//
// coord is a cell on quad q's grid that lies beyond the quad's edges; add it
// to the overage set of the quad that owns it, using the same mapping as
// point binning (DgQ2DDtoIConverter)
//
{
   DgLocation* loc = dgg.grid2D().makeLocation(coord);
   dgg.ccFrame().convert(loc);
   DgLocation* q2dd = dgg.q2ddRF().makeLocation(
                        DgQ2DDCoord(q, *dgg.ccFrame().getAddress(*loc)));
   delete loc;

   dgg.convert(q2dd);
   const DgQ2DICoord owner = *dgg.getAddress(*q2dd);
   delete q2dd;

   const int newQ = owner.quadNum();
   const DgIVec2D& newC = owner.coord();

   overageSet[newQ].insert(newC);
   if (op.outOp.buildShapeFileAttributes)
      overageFields[newQ].insert(
        std::pair<DgIVec2D, std::set<DgDBFfield> >(newC, op.outOp.curFields));

   if (op.mainOp.megaVerbose)
      dgcout << "ADD OVERAGE: " << q << ": " << coord <<
              " -> " << newQ << ": " << newC << std::endl;

} // void SubOpGen::addQuadOverage

////////////////////////////////////////////////////////////////////////////////
