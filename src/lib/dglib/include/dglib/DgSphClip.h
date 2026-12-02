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
// DgSphClip.h: spherical open-hemisphere certification, ring containment,
//              enlarged spherical quad windows, and Sutherland-Hodgman
//              spherical pre-clipping
//
////////////////////////////////////////////////////////////////////////////////

#ifndef DGSPHCLIP_H
#define DGSPHCLIP_H

#include <array>
#include <string>
#include <vector>

#include <dglib/DgDVec3D.h>
#include <dglib/DgQuadSeams.h>

////////////////////////////////////////////////////////////////////////////////
enum class DgSphRingStatus {
   OK = 0,
   TooFewVertices,
   NonFiniteVertex,
   AntipodalEdge,
   NotInOpenHemisphere
};

////////////////////////////////////////////////////////////////////////////////
// Certified open-hemisphere spherical ring representation.
// Every vertex v in `vertices` satisfies v.dot(hemiPole) >= hemiMargin > 0.
struct DgSphRing {
   std::vector<DgDVec3D> vertices;
   DgDVec3D hemiPole;       // certified unit pole of containing open hemisphere
   DgDVec3D hemiU;          // orthonormal tangent basis at hemiPole
   DgDVec3D hemiW;          // hemiPole x hemiU
   long double hemiMargin;  // min_i (vertices[i] . hemiPole) > 0
};

////////////////////////////////////////////////////////////////////////////////
// Convex spherical window bounded by 4 great-circle half-spaces
// { x in S^2 : x . normals[i] >= 0 } around `center`.
struct DgSphWindow {
   DgDVec3D center;
   std::array<DgDVec3D, 4> normals;
   std::array<DgDVec3D, 4> corners;
   long double minCornerCenterDot;
};

////////////////////////////////////////////////////////////////////////////////
class DgSphClip {

   public:

      // Clean duplicate vertices, reject non-finite or antipodal consecutive
      // vertices, and certify an open hemisphere containing the ring using
      // exact 3D GJK minimum-norm point in conv(vertices).
      static DgSphRingStatus buildRing (const std::vector<DgDVec3D>& rawVertices,
                                        DgSphRing& outRing,
                                        std::string* errorMsg = nullptr);

      // Build the enlarged convex spherical window for a quad by rotating each
      // true inward edge normal `enlargeDeg` degrees toward the quad center.
      // Verifies that all true corners are strictly inside the window and all
      // window corners lie safely inside the gnomonic horizon of `center`.
      static DgSphWindow buildEnlargedWindow (const DgQuadInfo& quad,
                                              long double enlargeDeg = 15.0L);

      // Build a convex spherical window of 4 half-spaces centered at an
      // arbitrary unit vector `center` with half-width `halfAngleDeg` (< 80).
      static DgSphWindow buildCenteredWindow (const DgDVec3D& center,
                                              long double halfAngleDeg = 60.0L);

      // Exact point-in-ring test for a certified open-hemisphere ring.
      // Returns true if `query` lies strictly inside `ring`'s unique interior
      // within its open hemisphere (invariant to CW/CCW winding). If
      // `onBoundary` is non-null, sets it true when `query` lies within
      // `boundaryTolRad` of any edge arc of `ring`.
      static bool ringContains (const DgSphRing& ring,
                                const DgDVec3D& query,
                                bool* onBoundary = nullptr,
                                long double boundaryTolRad = 1.0e-13L);

      // True if minor great-circle arc a->b meets the closed convex spherical
      // region { x : x . normals[i] >= -tol }.
      static bool arcMeetsHalfSpaces (const DgDVec3D& a,
                                      const DgDVec3D& b,
                                      const std::array<DgDVec3D, 4>& normals,
                                      long double tol = 0.0L);

      // Conservative test: returns true if `ring` or its interior may meet the
      // closed convex region defined by `normals` and interior point `center`.
      static bool ringMeetsConvexRegion (const DgSphRing& ring,
                                         const std::array<DgDVec3D, 4>& normals,
                                         const DgDVec3D& center,
                                         long double tol = 1.0e-13L);

      // Clip a certified open-hemisphere ring against the 4 inward half-spaces
      // of `window` using spherical Sutherland-Hodgman.
      //  - If the ring completely encloses `window` with no boundary arc
      //    inside `window`, `outClipped` is set to the 4 corners of `window`
      //    (matching the ring's orientation) and `enclosedWindow` is set true.
      //  - If the ring is disjoint from `window`, returns empty `outClipped`.
      //  - Concave rings may produce a weakly simple ring joined by bridges
      //    along `window`'s boundary; downstream nonzero-fill clipping against
      //    the inner true quad removes those bridges.
      static void preclipRingToWindow (const DgSphRing& ring,
                                       const DgSphWindow& window,
                                       std::vector<DgDVec3D>& outClipped,
                                       bool* enclosedWindow = nullptr);

      // Signed spherical area (steradians) of a simple spherical polygon lying
      // in an open hemisphere (positive for CCW seen from outside the sphere).
      static long double signedSphericalArea (const std::vector<DgDVec3D>& ring);
};

#endif // DGSPHCLIP_H
