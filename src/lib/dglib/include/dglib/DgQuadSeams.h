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
// DgQuadSeams.h: canonical spherical quad boundaries, seam topology, and
//                seam-aware coordinate transfer into a requested quad's Q2DD
//                frame
//
////////////////////////////////////////////////////////////////////////////////

#ifndef DGQUADSEAMS_H
#define DGQUADSEAMS_H

#include <array>
#include <vector>

#include <dglib/DgDVec2D.h>
#include <dglib/DgDVec3D.h>

class DgIDGGBase;
class DgSphIcosa;

////////////////////////////////////////////////////////////////////////////////
struct DgQuadCorner {
   int vertId;       // icosahedron vertex ID (0..11)
   DgDVec3D sph;     // unit vector on the sphere
   DgDVec2D q2dd;    // exact corner coordinates in the quad's Q2DD frame
   int aConst;       // 0 or 1 in Q2DD (a, b) basis
   int bConst;       // 0 or 1 in Q2DD (a, b) basis
};

////////////////////////////////////////////////////////////////////////////////
struct DgQuadEdge {
   int quadNum;      // owning quad (1..10)
   int edgeIdx;      // edge index around quad in CCW Q2DD order (0..3)
   int seamId;       // canonical seam index (0..19)

   int vStartId;     // icosahedron vertex ID at start of directed quad edge
   int vEndId;       // icosahedron vertex ID at end of directed quad edge
   bool reversedFromCanonical; // true iff vStartId > vEndId

   int incidentFace; // icosahedron face (0..19) inside quadNum bordering this edge
   int oppQuadNum;   // adjacent quad across this seam (1..10)
   int oppEdgeIdx;   // adjacent quad's edge index (0..3)
   int oppFace;      // adjacent icosahedron face (0..19)

   DgDVec3D sphStart;     // unit vector of vStartId
   DgDVec3D sphEnd;       // unit vector of vEndId
   DgDVec3D inwardNormal; // unit normal of great circle pointing into quadNum

   DgDVec2D projTriStart; // vStart in incidentFace ProjTri frame
   DgDVec2D projTriEnd;   // vEnd in incidentFace ProjTri frame
   DgDVec2D projTriLo;    // min(vStart, vEnd) in incidentFace ProjTri frame
   DgDVec2D projTriHi;    // max(vStart, vEnd) in incidentFace ProjTri frame

   DgDVec2D q2ddStart;    // vStart in quadNum Q2DD frame
   DgDVec2D q2ddEnd;      // vEnd in quadNum Q2DD frame
   DgDVec2D q2ddLo;       // min(vStart, vEnd) in quadNum Q2DD frame
   DgDVec2D q2ddHi;       // max(vStart, vEnd) in quadNum Q2DD frame

   bool fixedIsA;         // true if a == fixedVal on this edge; false if b == fixedVal
   long double fixedVal;  // 0.0L or 1.0L
};

////////////////////////////////////////////////////////////////////////////////
struct DgCanonicalSeam {
   int seamId;       // 0..19
   int vLo;          // min(vertexID1, vertexID2)
   int vHi;          // max(vertexID1, vertexID2)
   DgDVec3D sphLo;   // unit vector of vLo
   DgDVec3D sphHi;   // unit vector of vHi
   int quad[2];      // two incident quads (1..10)
   int edgeIdx[2];   // edge index (0..3) in each incident quad
   int face[2];      // incident icosahedron face (0..19) in each incident quad
};

////////////////////////////////////////////////////////////////////////////////
struct DgQuadInfo {
   int quadNum;                    // 1..10
   int faces[2];                   // [0]: subTri 0 face, [1]: subTri 1 face
   DgDVec3D centerSph;             // unit vector of quad center (midpoint of diagonal)
   std::array<DgQuadCorner, 4> corners; // CCW Q2DD order: (0,0), (1,0), (0.5,sin60), (-0.5,sin60)
   std::array<DgQuadEdge, 4> edges;     // edge[i]: corners[i] -> corners[(i+1)%4]
   long double signedSphericalArea;     // steradians (positive)
};

////////////////////////////////////////////////////////////////////////////////
class DgQuadSeams {

   public:

      DgQuadSeams (void) : built_(false) { }
      explicit DgQuadSeams (const DgSphIcosa& sphIcosa) : built_(false)
         { build(sphIcosa); }

      void build (const DgSphIcosa& sphIcosa);

      bool isBuilt (void) const { return built_; }

      const DgQuadInfo& quad (int quadNum) const { return quads_[quadNum]; }
      const std::array<DgCanonicalSeam, 20>& seams (void) const { return seams_; }
      const DgCanonicalSeam& seam (int seamId) const { return seams_[seamId]; }
      const std::array<DgDVec3D, 12>& vertices (void) const { return vertices_; }

      // Total signed spherical area across quads 1..10 (should equal 4*pi).
      long double totalSphericalArea (void) const;

      // Exact Q2DD coordinate of an icosahedron corner in quadNum, if incident.
      bool mapCornerToQ2DD (int quadNum, int vertId, DgDVec2D& outQ2DD) const;

      // Reconstruct a point on edge at canonical planar fraction t in [0, 1]
      // (from vLo to vHi), clamping t to [0, 1] and fixing the edge's constant
      // (a or b) coordinate to exact 0 or 1.
      static DgDVec2D reconstructOnEdge (const DgQuadEdge& edge,
                                         long double tCanonical);

      // Project a spherical point lying on (or near) quad `requestedQuad`'s
      // `edgeIdx` into `requestedQuad`'s Q2DD frame. Repairs the point onto
      // the true seam great circle, uses exact corner identity at endpoints,
      // and transfers the forward locator's planar edge fraction from whichever
      // incident face owns the point into `requestedQuad` (with a verified
      // single-face projection fallback if the global locator chooses a
      // non-incident face).
      bool projectPointOnSeamToQ2DD (const DgIDGGBase& dgg,
                                     int requestedQuad,
                                     int edgeIdx,
                                     const DgDVec3D& sphPt,
                                     DgDVec2D& outQ2DD,
                                     bool* usedFallback = nullptr) const;

      // Project a spherical point onto a specific icosahedron face in the
      // ProjTri frame (fallback helper for all four projections: ISEA, IVEA,
      // FULLER, GNOMONIC).
      static bool forwardOnSingleFace (const DgIDGGBase& dgg,
                                       int face,
                                       const DgDVec3D& sphPt,
                                       DgDVec2D& outProjTri);

      // Convert a ProjTri point on `face` into Q2DD coordinates of its quad.
      static DgDVec2D projTriToQ2DD (int face, const DgDVec2D& projTri);

      // Convert Q2DD (x, y) to rhombus basis (a, b) where
      // (x, y) = a*(1, 0) + b*(-0.5, sin(60 deg)).
      static void q2ddToAB (const DgDVec2D& p, long double& a, long double& b);
      static DgDVec2D abToQ2DD (long double a, long double b);

   private:

      bool built_;
      std::array<DgDVec3D, 12> vertices_;
      std::array<DgQuadInfo, 11> quads_; // indices 1..10 used
      std::array<DgCanonicalSeam, 20> seams_;
};

#endif // DGQUADSEAMS_H
