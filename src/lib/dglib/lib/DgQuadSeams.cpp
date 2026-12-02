/*******************************************************************************
    Copyright (C) 2026 DGGRID contributors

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
// DgQuadSeams.cpp: canonical spherical quad boundaries, seam topology, and
//                  seam-aware coordinate transfer
//
////////////////////////////////////////////////////////////////////////////////

#include <dglib/DgQuadSeams.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <sstream>
#include <utility>

#include <dglib/DgConstants.h>
#include <dglib/DgIDGGBase.h>
#include <dglib/DgIDGGutil.h>
#include <dglib/DgIcosaSliceDice.h>
#include <dglib/DgProjFuller.h>
#include <dglib/DgProjISEA.h>
#include <dglib/DgProjIcosaGnomonic.h>
#include <dglib/DgProjTriRF.h>

namespace {

inline DgDVec2D refTriVertex(int localCorner)
{
   switch (localCorner) {
      case 0: return DgDVec2D(M_HALF, M_SIN60);
      case 1: return DgDVec2D(M_ZERO, M_ZERO);
      case 2: return DgDVec2D(M_ONE, M_ZERO);
      default: return DgDVec2D();
   }
}

inline long double cross2D(const DgDVec2D& a, const DgDVec2D& b)
{
   return a.x() * b.y() - a.y() * b.x();
}

// Exact rotation by rot60 * 60 degrees CCW, matching DgProjTriToVertex2DD.
inline DgDVec2D rotate60(const DgDVec2D& p, int rot60)
{
   int k = rot60 % 6;
   if (k < 0) k += 6;
   static const long double cTab[6] = {
      1.0L, 0.5L, -0.5L, -1.0L, -0.5L, 0.5L
   };
   static const long double sTab[6] = {
      0.0L, M_SIN60, M_SIN60, 0.0L, -M_SIN60, -M_SIN60
   };
   const long double c = cTab[k];
   const long double s = sTab[k];
   return DgDVec2D(p.x() * c - p.y() * s, p.x() * s + p.y() * c);
}

struct DirectedFaceEdge {
   int vStart;
   int vEnd;
   int face;
   DgDVec2D projStart;
   DgDVec2D projEnd;
   DgDVec2D q2ddStart;
   DgDVec2D q2ddEnd;
};

inline int snapCornerBit(long double v)
{
   return (v > 0.5L) ? 1 : 0;
}

} // anonymous namespace

////////////////////////////////////////////////////////////////////////////////
void
DgQuadSeams::q2ddToAB (const DgDVec2D& p, long double& a, long double& b)
{
   b = p.y() / M_SIN60;
   a = p.x() + 0.5L * b;
}

////////////////////////////////////////////////////////////////////////////////
DgDVec2D
DgQuadSeams::abToQ2DD (long double a, long double b)
{
   return DgDVec2D(a - 0.5L * b, b * M_SIN60);
}

////////////////////////////////////////////////////////////////////////////////
DgDVec2D
DgQuadSeams::projTriToQ2DD (int face, const DgDVec2D& projTri)
{
   const DgVertTriVals& tv = DgVertex2DDRF::triTable(face);
   DgDVec2D q2 = rotate60(projTri, tv.rot60());
   q2 -= tv.trans();
   return q2;
}

////////////////////////////////////////////////////////////////////////////////
void
DgQuadSeams::build (const DgSphIcosa& sphIcosa)
{
   const SphIcosa& si = sphIcosa.sphIcosa();
   for (int v = 0; v < 12; ++v)
      vertices_[v] = DgDVec3D::fromGeo(si.icoverts[v]).normalized();

   // Collect the two faces belonging to each quad (1..10) and their CCW
   // directed edges in Q2DD.
   std::array<std::vector<DirectedFaceEdge>, 11> quadFaceEdges;
   for (int q = 1; q <= 10; ++q) {
      quads_[q].quadNum = q;
      quads_[q].faces[0] = -1;
      quads_[q].faces[1] = -1;
   }

   for (int f = 0; f < 20; ++f) {
      const DgVertTriVals& tv = DgVertex2DDRF::triTable(f);
      const int q = tv.quadNum();
      const int subTri = tv.subTri();
      if (q < 1 || q > 10 || (subTri != 0 && subTri != 1)) {
         report("DgQuadSeams::build(): unexpected triTable mapping for face " +
                std::to_string(f), DgBase::Fatal);
      }
      quads_[q].faces[subTri] = f;

      int vIds[3];
      DgDVec2D pTri[3];
      DgDVec2D q2[3];
      for (int c = 0; c < 3; ++c) {
         vIds[c] = DgIcosaSliceDice::kFaceVerts[f][c];
         pTri[c] = refTriVertex(c);
         // Snap corner Q2DD coordinates to exact {0, 1} in (a, b) basis.
         long double a = 0.0L, b = 0.0L;
         q2ddToAB(projTriToQ2DD(f, pTri[c]), a, b);
         q2[c] = abToQ2DD(static_cast<long double>(snapCornerBit(a)),
                          static_cast<long double>(snapCornerBit(b)));
      }

      // Ensure CCW winding in Q2DD so shared diagonals have opposite directions.
      if (cross2D(q2[1] - q2[0], q2[2] - q2[0]) < 0.0L) {
         std::swap(vIds[1], vIds[2]);
         std::swap(pTri[1], pTri[2]);
         std::swap(q2[1], q2[2]);
      }

      for (int e = 0; e < 3; ++e) {
         const int n = (e + 1) % 3;
         DirectedFaceEdge de;
         de.vStart = vIds[e];
         de.vEnd = vIds[n];
         de.face = f;
         de.projStart = pTri[e];
         de.projEnd = pTri[n];
         de.q2ddStart = q2[e];
         de.q2ddEnd = q2[n];
         quadFaceEdges[q].push_back(de);
      }
   }

   // Cancel the shared diagonal in each quad and order the 4 exterior edges
   // starting from Q2DD corner (a=0, b=0) in CCW Q2DD order.
   struct SeamIncident {
      int quadNum;
      int edgeIdx;
      int face;
   };
   std::map<std::pair<int, int>, std::vector<SeamIncident>> seamMap;

   for (int q = 1; q <= 10; ++q) {
      DgQuadInfo& qi = quads_[q];
      const auto& allEdges = quadFaceEdges[q];
      if (allEdges.size() != 6 || qi.faces[0] < 0 || qi.faces[1] < 0) {
         report("DgQuadSeams::build(): quad " + std::to_string(q) +
                " does not have 2 faces / 6 half-edges", DgBase::Fatal);
      }

      std::vector<DirectedFaceEdge> boundary;
      int cancelledCount = 0;
      for (size_t i = 0; i < allEdges.size(); ++i) {
         bool hasOpposite = false;
         for (size_t j = 0; j < allEdges.size(); ++j) {
            if (i != j &&
                allEdges[i].vStart == allEdges[j].vEnd &&
                allEdges[i].vEnd == allEdges[j].vStart) {
               hasOpposite = true;
               break;
            }
         }
         if (hasOpposite)
            ++cancelledCount;
         else
            boundary.push_back(allEdges[i]);
      }

      if (cancelledCount != 2 || boundary.size() != 4) {
         report("DgQuadSeams::build(): diagonal cancellation failed for quad " +
                std::to_string(q), DgBase::Fatal);
      }

      // Order edges into a closed cycle starting at corner (a=0, b=0).
      std::array<DirectedFaceEdge, 4> ordered;
      int curIdx = -1;
      for (int i = 0; i < 4; ++i) {
         long double a = 0.0L, b = 0.0L;
         q2ddToAB(boundary[i].q2ddStart, a, b);
         if (snapCornerBit(a) == 0 && snapCornerBit(b) == 0) {
            curIdx = i;
            break;
         }
      }
      if (curIdx < 0) {
         report("DgQuadSeams::build(): origin corner (0,0) missing in quad " +
                std::to_string(q), DgBase::Fatal);
      }

      ordered[0] = boundary[curIdx];
      for (int step = 1; step < 4; ++step) {
         int nextIdx = -1;
         for (int i = 0; i < 4; ++i) {
            if (boundary[i].vStart == ordered[step - 1].vEnd) {
               nextIdx = i;
               break;
            }
         }
         if (nextIdx < 0) {
            report("DgQuadSeams::build(): boundary cycle broken in quad " +
                   std::to_string(q), DgBase::Fatal);
         }
         ordered[step] = boundary[nextIdx];
      }
      if (ordered[3].vEnd != ordered[0].vStart) {
         report("DgQuadSeams::build(): boundary cycle not closed in quad " +
                std::to_string(q), DgBase::Fatal);
      }

      // Populate corners.
      for (int c = 0; c < 4; ++c) {
         long double a = 0.0L, b = 0.0L;
         q2ddToAB(ordered[c].q2ddStart, a, b);
         DgQuadCorner& corner = qi.corners[c];
         corner.vertId = ordered[c].vStart;
         corner.sph = vertices_[corner.vertId];
         corner.aConst = snapCornerBit(a);
         corner.bConst = snapCornerBit(b);
         corner.q2dd = abToQ2DD(static_cast<long double>(corner.aConst),
                                static_cast<long double>(corner.bConst));
      }

      // Quad center is the midpoint of the shared diagonal corners[0] -- corners[2].
      qi.centerSph = (qi.corners[0].sph + qi.corners[2].sph).normalized();

      // Signed spherical area (positive for outward orientation).
      const long double area0 =
            DgDVec3D::sphericalExcess(qi.corners[0].sph, qi.corners[1].sph,
                                      qi.corners[2].sph);
      const long double area1 =
            DgDVec3D::sphericalExcess(qi.corners[0].sph, qi.corners[2].sph,
                                      qi.corners[3].sph);
      // Verify both face triangles have the same orientation sign and take
      // positive solid angle; also record orientation for inward normals.
      if (area0 * area1 <= 0.0L) {
         report("DgQuadSeams::build(): inconsistent triangle winding in quad " +
                std::to_string(q), DgBase::Fatal);
      }
      qi.signedSphericalArea = std::fabsl(area0 + area1);

      // Populate edges.
      for (int e = 0; e < 4; ++e) {
         const DirectedFaceEdge& de = ordered[e];
         DgQuadEdge& edge = qi.edges[e];
         edge.quadNum = q;
         edge.edgeIdx = e;
         edge.seamId = -1;
         edge.vStartId = de.vStart;
         edge.vEndId = de.vEnd;
         edge.reversedFromCanonical = (de.vStart > de.vEnd);
         edge.incidentFace = de.face;
         edge.oppQuadNum = -1;
         edge.oppEdgeIdx = -1;
         edge.oppFace = -1;

         edge.sphStart = vertices_[de.vStart];
         edge.sphEnd = vertices_[de.vEnd];
         edge.inwardNormal = edge.sphStart.cross(edge.sphEnd).normalized();
         if (edge.inwardNormal.dot(qi.centerSph) < 0.0L)
            edge.inwardNormal *= -1.0L;

         edge.projTriStart = de.projStart;
         edge.projTriEnd = de.projEnd;
         edge.q2ddStart = qi.corners[e].q2dd;
         edge.q2ddEnd = qi.corners[(e + 1) % 4].q2dd;

         if (!edge.reversedFromCanonical) {
            edge.projTriLo = edge.projTriStart;
            edge.projTriHi = edge.projTriEnd;
            edge.q2ddLo = edge.q2ddStart;
            edge.q2ddHi = edge.q2ddEnd;
         } else {
            edge.projTriLo = edge.projTriEnd;
            edge.projTriHi = edge.projTriStart;
            edge.q2ddLo = edge.q2ddEnd;
            edge.q2ddHi = edge.q2ddStart;
         }

         const DgQuadCorner& c0 = qi.corners[e];
         const DgQuadCorner& c1 = qi.corners[(e + 1) % 4];
         if (c0.aConst == c1.aConst) {
            edge.fixedIsA = true;
            edge.fixedVal = static_cast<long double>(c0.aConst);
         } else if (c0.bConst == c1.bConst) {
            edge.fixedIsA = false;
            edge.fixedVal = static_cast<long double>(c0.bConst);
         } else {
            report("DgQuadSeams::build(): edge is neither constant a nor constant b",
                   DgBase::Fatal);
         }

         const std::pair<int, int> key(std::min(de.vStart, de.vEnd),
                                       std::max(de.vStart, de.vEnd));
         seamMap[key].push_back({q, e, de.face});
      }
   }

   if (seamMap.size() != 20) {
      report("DgQuadSeams::build(): expected 20 canonical seams, got " +
             std::to_string(seamMap.size()), DgBase::Fatal);
   }

   int sid = 0;
   for (const auto& entry : seamMap) {
      const int vLo = entry.first.first;
      const int vHi = entry.first.second;
      const auto& incs = entry.second;
      if (incs.size() != 2 || incs[0].quadNum == incs[1].quadNum) {
         report("DgQuadSeams::build(): seam (" + std::to_string(vLo) + "," +
                std::to_string(vHi) + ") does not have two distinct incident quads",
                DgBase::Fatal);
      }

      DgCanonicalSeam& seam = seams_[sid];
      seam.seamId = sid;
      seam.vLo = vLo;
      seam.vHi = vHi;
      seam.sphLo = vertices_[vLo];
      seam.sphHi = vertices_[vHi];

      for (int k = 0; k < 2; ++k) {
         seam.quad[k] = incs[k].quadNum;
         seam.edgeIdx[k] = incs[k].edgeIdx;
         seam.face[k] = incs[k].face;
      }

      DgQuadEdge& e0 = quads_[seam.quad[0]].edges[seam.edgeIdx[0]];
      DgQuadEdge& e1 = quads_[seam.quad[1]].edges[seam.edgeIdx[1]];
      e0.seamId = sid;
      e1.seamId = sid;
      e0.oppQuadNum = seam.quad[1];
      e0.oppEdgeIdx = seam.edgeIdx[1];
      e0.oppFace = seam.face[1];
      e1.oppQuadNum = seam.quad[0];
      e1.oppEdgeIdx = seam.edgeIdx[0];
      e1.oppFace = seam.face[0];

      // Verify opposite inward normals across the shared seam.
      const long double ndot = e0.inwardNormal.dot(e1.inwardNormal);
      if (ndot > -0.999999999999L) {
         report("DgQuadSeams::build(): seam normals are not opposite", DgBase::Fatal);
      }

      ++sid;
   }

   built_ = true;
}

////////////////////////////////////////////////////////////////////////////////
long double
DgQuadSeams::totalSphericalArea (void) const
{
   long double sum = 0.0L;
   for (int q = 1; q <= 10; ++q)
      sum += quads_[q].signedSphericalArea;
   return sum;
}

////////////////////////////////////////////////////////////////////////////////
bool
DgQuadSeams::mapCornerToQ2DD (int quadNum, int vertId, DgDVec2D& outQ2DD) const
{
   if (quadNum < 1 || quadNum > 10) return false;
   for (const DgQuadCorner& c : quads_[quadNum].corners) {
      if (c.vertId == vertId) {
         outQ2DD = c.q2dd;
         return true;
      }
   }
   return false;
}

////////////////////////////////////////////////////////////////////////////////
DgDVec2D
DgQuadSeams::reconstructOnEdge (const DgQuadEdge& edge, long double tCanonical)
{
   const long double t = std::max(0.0L, std::min(1.0L, tCanonical));
   const DgDVec2D raw = DgDVec2D::fracPoint(edge.q2ddLo, edge.q2ddHi, t);
   long double a = 0.0L, b = 0.0L;
   q2ddToAB(raw, a, b);
   if (edge.fixedIsA) {
      a = edge.fixedVal;
      b = std::max(0.0L, std::min(1.0L, b));
   } else {
      b = edge.fixedVal;
      a = std::max(0.0L, std::min(1.0L, a));
   }
   return abToQ2DD(a, b);
}

////////////////////////////////////////////////////////////////////////////////
bool
DgQuadSeams::forwardOnSingleFace (const DgIDGGBase& dgg,
                                  int face,
                                  const DgDVec3D& sphPt,
                                  DgDVec2D& outProjTri)
{
   if (face < 0 || face >= 20) return false;
   const DgDVec3D p = sphPt.normalized();
   if (!(p.magnitude() > 0.0L) || !p.isFinite()) return false;

   DgSphIcosa& sphIcosa = dgg.projTriRF().sphIcosa();
   const std::string& ptype = dgg.projType();

   if (ptype == "ISEA") {
      const GeoCoord ll = p.toGeo();
      const Vec2D xy = sllxy(ll, sphIcosa.sphIcosa(), face);
      outProjTri = DgDVec2D(xy.x, xy.y);
      return std::isfinite(outProjTri.x()) && std::isfinite(outProjTri.y());
   }
   if (ptype == "FULLER") {
      static const long double edgeScale = M_ATAN2;
      static const long double originXOff = M_ATAN2_2;
      static const long double originYOff = 0.3196063051256835802821381404218L;
      const SphIcosa& si = sphIcosa.sphIcosa();
      long double v1[3] = { si.icotri[face][0].lon, si.icotri[face][0].lat, M_ZERO };
      long double v2[3] = { si.icotri[face][1].lon, si.icotri[face][1].lat, M_ZERO };
      long double v3[3] = { si.icotri[face][2].lon, si.icotri[face][2].lat, M_ZERO };
      const Vec2D raw = fullerFwdOneTri(p.toGeo(), M_ONE, v1, v2, v3);
      outProjTri = DgDVec2D((raw.x + originXOff) / edgeScale,
                            (raw.y + originYOff) / edgeScale);
      return std::isfinite(outProjTri.x()) && std::isfinite(outProjTri.y());
   }
   if (ptype == "GNOMONIC") {
      static const long double kEps = 0.0000000000000001L;
      static const long double kInvRes0UGnomonic = 2.61803398874989588842L;
      const SphIcosa& si = sphIcosa.sphIcosa();
      const DgDVec3D c = DgDVec3D::fromGeo(si.triCen[face].pt);
      const DgDVec3D v0 = DgDVec3D::fromGeo(si.icotri[face][0]);
      const DgDVec3D u = (v0 - c * v0.dot(c)).normalized();
      const DgDVec3D w = c.cross(u);
      const DgDVec3D dv = c - p;
      const long double sqd = dv.dot(dv);
      long double r = 2.0L * asinl(std::min(1.0L, sqrtl(sqd) / 2.0L));
      DgDVec2D hex(0.0L, 0.0L);
      if (r >= kEps) {
         const DgDVec3D q = p - c * p.dot(c);
         const long double theta = atan2l(q.dot(w), q.dot(u));
         r = tanl(r) * kInvRes0UGnomonic;
         hex = DgDVec2D(r * cosl(theta), r * sinl(theta));
      }
      outProjTri = DgProjIcosaGnomonic::hex2d0ToProjTri(hex);
      return std::isfinite(outProjTri.x()) && std::isfinite(outProjTri.y());
   }
   if (ptype == "IVEA") {
      const DgIcosaSliceDice& sd =
            sphIcosa.sliceDice(DgIcosaSliceDice::RadialVertex::Vertex);
      DgIcosaSliceDice::V2 xy;
      const int sub = sd.whichSubTriSph(face, p);
      if (sd.forwardInSub(p, face, sub, xy) != DgIcosaSliceDice::Status::Fail) {
         outProjTri = DgDVec2D(xy.x, xy.y);
         return std::isfinite(outProjTri.x()) && std::isfinite(outProjTri.y());
      }
      for (int s = 0; s < 6; ++s) {
         if (s == sub) continue;
         if (sd.forwardInSub(p, face, s, xy) != DgIcosaSliceDice::Status::Fail) {
            outProjTri = DgDVec2D(xy.x, xy.y);
            return std::isfinite(outProjTri.x()) && std::isfinite(outProjTri.y());
         }
      }
      return false;
   }

   return false;
}

////////////////////////////////////////////////////////////////////////////////
bool
DgQuadSeams::projectPointOnSeamToQ2DD (const DgIDGGBase& dgg,
                                       int requestedQuad,
                                       int edgeIdx,
                                       const DgDVec3D& sphPt,
                                       DgDVec2D& outQ2DD,
                                       bool* usedFallback) const
{
   if (usedFallback) *usedFallback = false;
   if (!built_ || requestedQuad < 1 || requestedQuad > 10 ||
       edgeIdx < 0 || edgeIdx >= 4)
      return false;

   const DgQuadEdge& reqEdge = quads_[requestedQuad].edges[edgeIdx];
   const DgCanonicalSeam& seam = seams_[reqEdge.seamId];

   // Repair spherical point onto the true seam great circle.
   DgDVec3D p = sphPt.normalized();
   if (!(p.magnitude() > 0.0L) || !p.isFinite()) return false;
   p = (p - reqEdge.inwardNormal * p.dot(reqEdge.inwardNormal)).normalized();
   if (!(p.magnitude() > 0.0L) || !p.isFinite()) return false;

   // Check exact corner proximity first.
   static const long double kCornerAngTol = 1.0e-15L;
   if (DgDVec3D::angleBetween(p, seam.sphLo) <= kCornerAngTol) {
      outQ2DD = reqEdge.q2ddLo;
      return true;
   }
   if (DgDVec3D::angleBetween(p, seam.sphHi) <= kCornerAngTol) {
      outQ2DD = reqEdge.q2ddHi;
      return true;
   }

   // Run the existing geographic forward locator into ProjTri.
   DgGeoCoord gc(p.lon(), p.lat());
   gc.normalize();
   DgLocation* loc = dgg.geoRF().makeLocation(gc);
   dgg.projTriRF().convert(loc);
   const DgProjTriCoord ptc = *dgg.projTriRF().getAddress(*loc);
   delete loc;

   const int ownerFace = ptc.triNum();
   DgDVec2D ownerXY = ptc.coord();
   const DgQuadEdge* ownerEdge = nullptr;

   for (int k = 0; k < 2; ++k) {
      if (ownerFace == seam.face[k]) {
         ownerEdge = &quads_[seam.quad[k]].edges[seam.edgeIdx[k]];
         break;
      }
   }

   if (!ownerEdge) {
      // Locator picked a non-incident face (e.g., tie near a corner).
      // Fall back to verified single-face forward projection on the requested
      // quad's incident face.
      if (usedFallback) *usedFallback = true;
      if (!forwardOnSingleFace(dgg, reqEdge.incidentFace, p, ownerXY))
         return false;
      ownerEdge = &reqEdge;
   }

   const DgDVec2D d = ownerEdge->projTriHi - ownerEdge->projTriLo;
   const long double denom = d.dotProd(d);
   if (!(denom > 0.0L)) return false;

   const long double tCanonical = (ownerXY - ownerEdge->projTriLo).dotProd(d) / denom;
   outQ2DD = reconstructOnEdge(reqEdge, tCanonical);
   return std::isfinite(outQ2DD.x()) && std::isfinite(outQ2DD.y());
}
