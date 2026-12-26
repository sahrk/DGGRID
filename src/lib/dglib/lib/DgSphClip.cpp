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
// DgSphClip.cpp: spherical open-hemisphere certification, ring containment,
//                enlarged spherical windows, and Sutherland-Hodgman pre-clipping
//
////////////////////////////////////////////////////////////////////////////////

#include <dglib/DgSphClip.h>

#include <algorithm>
#include <cmath>
#include <limits>

#include <dglib/DgBase.h>
#include <dglib/DgConstants.h>
#include <dglib/DgDVec2D.h>

namespace {

static constexpr long double kDupAngleTol = 1.0e-15L;
static constexpr long double kAntipodalDotTol = -1.0L + 1.0e-12L;
// Minimum hemisphere margin: every ring vertex v must satisfy v . h >= this.
// ringContains() projects onto the gnomonic plane at h, where a vertex at
// margin m lands about 1/m from the origin (~1e9 at the minimum), so the
// winding test loses precision only for queries very near such far-out
// edges. Raising this rejects near-hemisphere rings ("split the polygon")
// instead.
static constexpr long double kHemiMarginMin = 1.0e-9L;

// Build an orthonormal tangent basis (u, w) perpendicular to unit vector n
// with n x u = w.
void makeTangentBasis(const DgDVec3D& n, DgDVec3D& u, DgDVec3D& w)
{
   const DgDVec3D ref =
         (fabsl(n.z()) < 0.9L) ? DgDVec3D(0.0L, 0.0L, 1.0L)
                                    : DgDVec3D(1.0L, 0.0L, 0.0L);
   u = (ref - n * ref.dot(n)).normalized();
   w = n.cross(u).normalized();
}

// Closest point to the origin on segment [a, b].
DgDVec3D closestOnSegment(const DgDVec3D& a, const DgDVec3D& b,
                          std::vector<DgDVec3D>& active)
{
   const DgDVec3D ab = b - a;
   const long double denom = ab.dot(ab);
   if (!(denom > 0.0L)) {
      active = { a };
      return a;
   }
   const long double t = -a.dot(ab) / denom;
   if (t <= 0.0L) {
      active = { a };
      return a;
   }
   if (t >= 1.0L) {
      active = { b };
      return b;
   }
   active = { a, b };
   return a + ab * t;
}

// Closest point to the origin on triangle (a, b, c) using exact Voronoi regions.
DgDVec3D closestOnTriangle(const DgDVec3D& a, const DgDVec3D& b, const DgDVec3D& c,
                           std::vector<DgDVec3D>& active)
{
   const DgDVec3D ab = b - a;
   const DgDVec3D ac = c - a;
   const DgDVec3D ap = -1.0L * a;

   const long double d1 = ab.dot(ap);
   const long double d2 = ac.dot(ap);
   if (d1 <= 0.0L && d2 <= 0.0L) {
      active = { a };
      return a;
   }

   const DgDVec3D bp = -1.0L * b;
   const long double d3 = ab.dot(bp);
   const long double d4 = ac.dot(bp);
   if (d3 >= 0.0L && d4 <= d3) {
      active = { b };
      return b;
   }

   const long double vc = d1 * d4 - d3 * d2;
   if (vc <= 0.0L && d1 >= 0.0L && d3 <= 0.0L) {
      const long double v = d1 / (d1 - d3);
      active = { a, b };
      return a + ab * v;
   }

   const DgDVec3D cp = -1.0L * c;
   const long double d5 = ab.dot(cp);
   const long double d6 = ac.dot(cp);
   if (d6 >= 0.0L && d5 <= d6) {
      active = { c };
      return c;
   }

   const long double vb = d5 * d2 - d1 * d6;
   if (vb <= 0.0L && d2 >= 0.0L && d6 <= 0.0L) {
      const long double w = d2 / (d2 - d6);
      active = { a, c };
      return a + ac * w;
   }

   const long double va = d3 * d6 - d5 * d4;
   if (va <= 0.0L && (d4 - d3) >= 0.0L && (d5 - d6) >= 0.0L) {
      const long double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
      active = { b, c };
      return b + (c - b) * w;
   }

   const long double denom = va + vb + vc;
   if (!(denom > 0.0L)) {
      // Degenerate triangle: pick closest of the 3 edges.
      std::vector<DgDVec3D> a0, a1, a2;
      const DgDVec3D p0 = closestOnSegment(a, b, a0);
      const DgDVec3D p1 = closestOnSegment(b, c, a1);
      const DgDVec3D p2 = closestOnSegment(c, a, a2);
      const long double sq0 = p0.dot(p0), sq1 = p1.dot(p1), sq2 = p2.dot(p2);
      if (sq0 <= sq1 && sq0 <= sq2) { active = std::move(a0); return p0; }
      if (sq1 <= sq2) { active = std::move(a1); return p1; }
      active = std::move(a2);
      return p2;
   }

   const long double v = vb / denom;
   const long double w = vc / denom;
   active = { a, b, c };
   return a + ab * v + ac * w;
}

// Closest point to the origin on tetrahedron (a, b, c, d).
DgDVec3D closestOnTetrahedron(const DgDVec3D& a, const DgDVec3D& b,
                              const DgDVec3D& c, const DgDVec3D& d,
                              std::vector<DgDVec3D>& active)
{
   struct Face {
      const DgDVec3D* x;
      const DgDVec3D* y;
      const DgDVec3D* z;
      const DgDVec3D* opp;
   };
   const Face faces[4] = {
      { &a, &b, &c, &d },
      { &a, &c, &d, &b },
      { &a, &d, &b, &c },
      { &b, &d, &c, &a }
   };

   bool anyOutside = false;
   long double bestSq = std::numeric_limits<long double>::max();
   DgDVec3D bestPt(0.0L, 0.0L, 0.0L);
   std::vector<DgDVec3D> bestActive;

   for (const Face& f : faces) {
      DgDVec3D n = (*f.y - *f.x).cross(*f.z - *f.x);
      const long double oppSide = n.dot(*f.opp - *f.x);
      if (oppSide > 0.0L) n *= -1.0L;
      // Origin is strictly on the outward side of face iff n . (-x) > 0.
      const long double origSide = n.dot(-1.0L * (*f.x));
      if (origSide > 0.0L) {
         anyOutside = true;
         std::vector<DgDVec3D> candActive;
         const DgDVec3D cand = closestOnTriangle(*f.x, *f.y, *f.z, candActive);
         const long double sq = cand.dot(cand);
         if (sq < bestSq) {
            bestSq = sq;
            bestPt = cand;
            bestActive = std::move(candActive);
         }
      }
   }

   if (!anyOutside) {
      active = { a, b, c, d };
      return DgDVec3D(0.0L, 0.0L, 0.0L);
   }

   active = std::move(bestActive);
   return bestPt;
}

// Find the globally optimal open hemisphere pole h maximizing min_i (v_i . h)
// via exact 3D GJK minimum-norm point in conv(vertices). Returns true iff
// min_i (v_i . h) >= kHemiMarginMin.
bool findContainingHemisphere(const std::vector<DgDVec3D>& verts,
                              DgDVec3D& outPole,
                              long double& outMargin)
{
   if (verts.empty()) return false;

   std::vector<DgDVec3D> simplex = { verts[0] };
   DgDVec3D p = verts[0];

   for (int iter = 0; iter < 128; ++iter) {
      const long double pSq = p.dot(p);
      if (pSq <= 1.0e-24L) return false;

      // Support point in direction -p (minimizes v . p).
      size_t bestIdx = 0;
      long double minDot = verts[0].dot(p);
      for (size_t i = 1; i < verts.size(); ++i) {
         const long double d = verts[i].dot(p);
         if (d < minDot) {
            minDot = d;
            bestIdx = i;
         }
      }

      if (minDot >= pSq - 1.0e-15L) break;

      const DgDVec3D& cand = verts[bestIdx];
      bool dup = false;
      for (const DgDVec3D& s : simplex) {
         if ((s - cand).magnitude() <= 1.0e-15L) {
            dup = true;
            break;
         }
      }
      if (dup) break;

      simplex.push_back(cand);
      std::vector<DgDVec3D> reduced;
      if (simplex.size() == 2)
         p = closestOnSegment(simplex[0], simplex[1], reduced);
      else if (simplex.size() == 3)
         p = closestOnTriangle(simplex[0], simplex[1], simplex[2], reduced);
      else
         p = closestOnTetrahedron(simplex[0], simplex[1], simplex[2], simplex[3],
                                  reduced);
      simplex = std::move(reduced);
   }

   const long double pm = p.magnitude();
   if (!(pm > kHemiMarginMin)) return false;

   const DgDVec3D pole = p * (1.0L / pm);
   long double margin = std::numeric_limits<long double>::max();
   for (const DgDVec3D& v : verts)
      margin = std::min(margin, v.dot(pole));

   if (!(margin >= kHemiMarginMin)) return false;

   outPole = pole;
   outMargin = margin;
   return true;
}

// Minimum spherical angular distance from unit vector q to minor arc [a, b].
long double pointToArcAngle(const DgDVec3D& q, const DgDVec3D& a, const DgDVec3D& b)
{
   const DgDVec3D n = a.cross(b);
   const long double nm = n.magnitude();
   if (!(nm > 1.0e-15L))
      return std::min(DgDVec3D::angleBetween(q, a), DgDVec3D::angleBetween(q, b));

   const DgDVec3D nu = n * (1.0L / nm);
   // Tangent vectors along the great circle inward from endpoints a and b.
   const DgDVec3D ta = nu.cross(a);
   const DgDVec3D tb = b.cross(nu);
   if (q.dot(ta) >= 0.0L && q.dot(tb) >= 0.0L) {
      // Closest point lies in the interior of the arc: angle = asin(|q . nu|).
      const long double s = std::min(1.0L, fabsl(q.dot(nu)));
      return asinl(s);
   }
   return std::min(DgDVec3D::angleBetween(q, a), DgDVec3D::angleBetween(q, b));
}

// Project unit vector v (with v . pole > 0) to gnomonic tangent plane at pole.
inline DgDVec2D projectToHemiPlane(const DgDVec3D& v,
                                   const DgDVec3D& pole,
                                   const DgDVec3D& u,
                                   const DgDVec3D& w)
{
   const long double d = v.dot(pole);
   return DgDVec2D(v.dot(u) / d, v.dot(w) / d);
}

inline long double orient2D(const DgDVec2D& a, const DgDVec2D& b, const DgDVec2D& p)
{
   return (b.x() - a.x()) * (p.y() - a.y()) - (b.y() - a.y()) * (p.x() - a.x());
}

void deduplicateRing(std::vector<DgDVec3D>& ring)
{
   if (ring.empty()) return;
   std::vector<DgDVec3D> clean;
   clean.reserve(ring.size());
   for (const DgDVec3D& v : ring) {
      if (clean.empty() || DgDVec3D::angleBetween(clean.back(), v) > kDupAngleTol)
         clean.push_back(v);
   }
   while (clean.size() > 1 &&
          DgDVec3D::angleBetween(clean.back(), clean.front()) <= kDupAngleTol) {
      clean.pop_back();
   }
   ring = std::move(clean);
}

} // anonymous namespace

////////////////////////////////////////////////////////////////////////////////
DgSphRingStatus
DgSphClip::buildRing (const std::vector<DgDVec3D>& rawVertices,
                      DgSphRing& outRing,
                      std::string* errorMsg)
{
   std::vector<DgDVec3D> cleaned;
   cleaned.reserve(rawVertices.size());

   for (const DgDVec3D& v : rawVertices) {
      if (!v.isFinite()) {
         if (errorMsg) *errorMsg = "polygon contains non-finite vertex";
         return DgSphRingStatus::NonFiniteVertex;
      }
      const long double mag = v.magnitude();
      if (!(mag > 0.0L)) {
         if (errorMsg) *errorMsg = "polygon contains zero-length spherical vector";
         return DgSphRingStatus::NonFiniteVertex;
      }
      const DgDVec3D u = v * (1.0L / mag);
      if (cleaned.empty() || DgDVec3D::angleBetween(cleaned.back(), u) > kDupAngleTol)
         cleaned.push_back(u);
   }
   while (cleaned.size() > 1 &&
          DgDVec3D::angleBetween(cleaned.back(), cleaned.front()) <= kDupAngleTol) {
      cleaned.pop_back();
   }

   if (cleaned.size() < 3) {
      if (errorMsg) *errorMsg = "polygon has fewer than 3 distinct vertices";
      return DgSphRingStatus::TooFewVertices;
   }

   // Reject antipodal or nearly antipodal consecutive vertices whose minor
   // great-circle arc is ill-conditioned / ambiguous.
   for (size_t i = 0; i < cleaned.size(); ++i) {
      const DgDVec3D& a = cleaned[i];
      const DgDVec3D& b = cleaned[(i + 1) % cleaned.size()];
      if (a.dot(b) <= kAntipodalDotTol) {
         if (errorMsg) {
            *errorMsg = "polygon contains antipodal (or nearly antipodal) "
                        "consecutive vertices; break up the edge";
         }
         return DgSphRingStatus::AntipodalEdge;
      }
   }

   DgDVec3D pole;
   long double margin = 0.0L;
   if (!findContainingHemisphere(cleaned, pole, margin)) {
      if (errorMsg) {
         *errorMsg = "polygon does not lie strictly within an open hemisphere "
                     "(ambiguous spherical complement); split the polygon";
      }
      return DgSphRingStatus::NotInOpenHemisphere;
   }

   outRing.vertices = std::move(cleaned);
   outRing.hemiPole = pole;
   outRing.hemiMargin = margin;
   makeTangentBasis(pole, outRing.hemiU, outRing.hemiW);
   return DgSphRingStatus::OK;
}

////////////////////////////////////////////////////////////////////////////////
DgSphWindow
DgSphClip::buildEnlargedWindow (const DgQuadInfo& quad, long double enlargeDeg)
{
   DgSphWindow win;
   win.center = quad.centerSph.normalized();
   const long double rad = enlargeDeg * M_PI_180;
   const long double ca = cosl(rad);
   const long double sa = sinl(rad);

   for (int i = 0; i < 4; ++i) {
      const DgDVec3D& n = quad.edges[i].inwardNormal;
      const long double cDotN = win.center.dot(n);
      const DgDVec3D toward = (win.center - n * cDotN).normalized();
      win.normals[i] = (n * ca + toward * sa).normalized();
      if (win.normals[i].dot(win.center) <= 0.0L) {
         report("DgSphClip::buildEnlargedWindow(): enlarged normal does not face center",
                DgBase::Fatal);
      }
   }

   // Adjacent-plane intersections on the center side.
   win.minCornerCenterDot = std::numeric_limits<long double>::max();
   for (int i = 0; i < 4; ++i) {
      const DgDVec3D& nPrev = win.normals[(i + 3) % 4];
      const DgDVec3D& nCurr = win.normals[i];
      DgDVec3D corner = nPrev.cross(nCurr).normalized();
      if (corner.dot(win.center) < 0.0L) corner *= -1.0L;
      win.corners[i] = corner;
      const long double cd = corner.dot(win.center);
      win.minCornerCenterDot = std::min(win.minCornerCenterDot, cd);
      if (cd <= 0.1L) {
         report("DgSphClip::buildEnlargedWindow(): window corner too close to horizon",
                DgBase::Fatal);
      }
      for (int j = 0; j < 4; ++j) {
         if (corner.dot(win.normals[j]) < -1.0e-12L) {
            report("DgSphClip::buildEnlargedWindow(): window corner outside half-space",
                   DgBase::Fatal);
         }
      }
   }

   // Ensure window corners run CCW seen from outside (same orientation as quad).
   const long double wArea =
         DgDVec3D::sphericalExcess(win.corners[0], win.corners[1], win.corners[2]) +
         DgDVec3D::sphericalExcess(win.corners[0], win.corners[2], win.corners[3]);
   if (wArea < 0.0L) {
      std::reverse(win.corners.begin(), win.corners.end());
   }

   // Verify every true quad corner is strictly inside every enlarged half-space.
   for (int c = 0; c < 4; ++c) {
      for (int j = 0; j < 4; ++j) {
         if (quad.corners[c].sph.dot(win.normals[j]) <= 0.05L) {
            report("DgSphClip::buildEnlargedWindow(): true quad corner not strictly inside window",
                   DgBase::Fatal);
         }
      }
   }

   return win;
}

////////////////////////////////////////////////////////////////////////////////
DgSphWindow
DgSphClip::buildCenteredWindow (const DgDVec3D& centerIn, long double halfAngleDeg)
{
   DgSphWindow win;
   win.center = centerIn.normalized();
   DgDVec3D u, w;
   makeTangentBasis(win.center, u, w);

   // Half-space boundary at distance halfAngle from center => pole at
   // (90 - halfAngle) from center: n = sin(halfAngle)*center + cos(halfAngle)*dir
   // Wait: boundary p . n = 0 for p = cos(h)*center - sin(h)*dir =>
   // n = sin(h)*center + cos(h)*dir gives center . n = sin(h) > 0, and
   // boundary at angle h from center along -dir!
   const long double h = halfAngleDeg * M_PI_180;
   const long double sh = sinl(h);
   const long double ch = cosl(h);
   const DgDVec3D dirs[4] = { u, w, -1.0L * u, -1.0L * w };
   for (int i = 0; i < 4; ++i)
      win.normals[i] = (win.center * sh + dirs[i] * ch).normalized();

   win.minCornerCenterDot = std::numeric_limits<long double>::max();
   for (int i = 0; i < 4; ++i) {
      DgDVec3D corner = win.normals[(i + 3) % 4].cross(win.normals[i]).normalized();
      if (corner.dot(win.center) < 0.0L) corner *= -1.0L;
      win.corners[i] = corner;
      win.minCornerCenterDot = std::min(win.minCornerCenterDot, corner.dot(win.center));
   }
   const long double wArea =
         DgDVec3D::sphericalExcess(win.corners[0], win.corners[1], win.corners[2]) +
         DgDVec3D::sphericalExcess(win.corners[0], win.corners[2], win.corners[3]);
   if (wArea < 0.0L) {
      std::reverse(win.corners.begin(), win.corners.end());
   }
   return win;
}

////////////////////////////////////////////////////////////////////////////////
bool
DgSphClip::ringContains (const DgSphRing& ring,
                         const DgDVec3D& queryIn,
                         bool* onBoundary,
                         long double boundaryTolRad)
{
   if (onBoundary) *onBoundary = false;
   if (ring.vertices.size() < 3) return false;

   const DgDVec3D query = queryIn.normalized();
   if (!(query.magnitude() > 0.0L) || !query.isFinite()) return false;

   // Check boundary proximity first.
   const size_t n = ring.vertices.size();
   for (size_t i = 0; i < n; ++i) {
      const DgDVec3D& a = ring.vertices[i];
      const DgDVec3D& b = ring.vertices[(i + 1) % n];
      if (pointToArcAngle(query, a, b) <= boundaryTolRad) {
         if (onBoundary) *onBoundary = true;
         return false;
      }
   }

   // Since the entire ring and its interior lie strictly in the open hemisphere
   // { x : x . hemiPole > 0 }, any point outside that open hemisphere is outside.
   if (query.dot(ring.hemiPole) <= 0.0L) return false;

   // Project the ring and query into the gnomonic tangent plane centered at
   // ring.hemiPole. Every minor great-circle arc maps to an exact straight
   // segment, and exact 2D Dan Sunday winding number handles vertex/edge ray
   // degeneracies without ambiguity.
   const DgDVec2D qp =
         projectToHemiPlane(query, ring.hemiPole, ring.hemiU, ring.hemiW);
   int winding = 0;
   DgDVec2D prev =
         projectToHemiPlane(ring.vertices.back(), ring.hemiPole,
                            ring.hemiU, ring.hemiW);
   for (size_t i = 0; i < n; ++i) {
      const DgDVec2D curr =
            projectToHemiPlane(ring.vertices[i], ring.hemiPole,
                               ring.hemiU, ring.hemiW);
      if (prev.y() <= qp.y()) {
         if (curr.y() > qp.y() && orient2D(prev, curr, qp) > 0.0L)
            ++winding;
      } else {
         if (curr.y() <= qp.y() && orient2D(prev, curr, qp) < 0.0L)
            --winding;
      }
      prev = curr;
   }
   return winding != 0;
}

////////////////////////////////////////////////////////////////////////////////
bool
DgSphClip::arcMeetsHalfSpaces (const DgDVec3D& a,
                               const DgDVec3D& b,
                               const std::array<DgDVec3D, 4>& normals,
                               long double tol)
{
   long double enter = 0.0L, leave = 1.0L;
   for (const DgDVec3D& normal : normals) {
      const long double da = normal.dot(a) + tol;
      const long double db = normal.dot(b) + tol;
      if (da < 0.0L && db < 0.0L) return false;
      if (da < 0.0L) enter = std::max(enter, da / (da - db));
      if (db < 0.0L) leave = std::min(leave, da / (da - db));
      if (enter > leave + 1.0e-15L) return false;
   }
   return true;
}

////////////////////////////////////////////////////////////////////////////////
bool
DgSphClip::ringMeetsConvexRegion (const DgSphRing& ring,
                                  const std::array<DgDVec3D, 4>& normals,
                                  const DgDVec3D& center,
                                  long double tol)
{
   if (ring.vertices.size() < 3) return false;

   // Separating-plane test: because the ring lies in an open hemisphere, if all
   // its vertices lie strictly on the outside of any half-space plane, its
   // entire interior also lies outside that half-space.
   for (const DgDVec3D& normal : normals) {
      bool anyInside = false;
      for (const DgDVec3D& v : ring.vertices) {
         if (normal.dot(v) >= -tol) {
            anyInside = true;
            break;
         }
      }
      if (!anyInside) return false;
   }

   DgDVec3D prev = ring.vertices.back();
   for (const DgDVec3D& v : ring.vertices) {
      if (arcMeetsHalfSpaces(prev, v, normals, tol)) return true;
      prev = v;
   }

   // No boundary arc meets the region: either the entire region is enclosed by
   // the ring, or completely outside it.
   bool onBdry = false;
   const bool inside = ringContains(ring, center, &onBdry, tol);
   return inside || onBdry;
}

////////////////////////////////////////////////////////////////////////////////
void
DgSphClip::preclipRingToWindow (const DgSphRing& ring,
                                const DgSphWindow& window,
                                std::vector<DgDVec3D>& outClipped,
                                bool* enclosedWindow)
{
   if (enclosedWindow) *enclosedWindow = false;
   outClipped.clear();
   if (ring.vertices.size() < 3) return;

   std::vector<DgDVec3D> poly = ring.vertices;
   static constexpr long double kPlaneZero = 1.0e-15L;

   for (int k = 0; k < 4; ++k) {
      if (poly.size() < 3) {
         poly.clear();
         break;
      }
      const DgDVec3D& n = window.normals[k];
      std::vector<DgDVec3D> next;
      next.reserve(poly.size() + 4);

      auto pushUnique = [&](const DgDVec3D& pt) {
         if (next.empty() || DgDVec3D::angleBetween(next.back(), pt) > kDupAngleTol)
            next.push_back(pt);
      };

      const size_t m = poly.size();
      DgDVec3D prev = poly.back();
      long double dPrev = n.dot(prev);
      if (fabsl(dPrev) <= kPlaneZero) dPrev = 0.0L;
      bool prevIn = (dPrev >= 0.0L);

      for (size_t i = 0; i < m; ++i) {
         const DgDVec3D& curr = poly[i];
         long double dCurr = n.dot(curr);
         if (fabsl(dCurr) <= kPlaneZero) dCurr = 0.0L;
         const bool currIn = (dCurr >= 0.0L);

         if (prevIn && currIn) {
            pushUnique(curr);
         } else if (prevIn && !currIn) {
            if (dPrev > 0.0L) {
               const long double t = dPrev / (dPrev - dCurr);
               DgDVec3D inter = DgDVec3D::fracPoint(prev, curr, t).normalized();
               inter = (inter - n * inter.dot(n)).normalized();
               pushUnique(inter);
            }
         } else if (!prevIn && currIn) {
            if (dCurr > 0.0L) {
               const long double t = dPrev / (dPrev - dCurr);
               DgDVec3D inter = DgDVec3D::fracPoint(prev, curr, t).normalized();
               inter = (inter - n * inter.dot(n)).normalized();
               pushUnique(inter);
            }
            pushUnique(curr);
         }

         prev = curr;
         dPrev = dCurr;
         prevIn = currIn;
      }

      deduplicateRing(next);
      poly = std::move(next);
   }

   if (poly.size() >= 3) {
      // Check if poly collapsed to zero area along a single window edge (e.g.
      // an edge touch with the outer window collar).
      if (fabsl(signedSphericalArea(poly)) > 0.0L) {
         outClipped = std::move(poly);
         return;
      }
   }

   // No interior boundary piece remained in the window: check whether the ring
   // completely encloses the enlarged window.
   bool onBdry = false;
   if (ringContains(ring, window.center, &onBdry)) {
      if (enclosedWindow) *enclosedWindow = true;
      outClipped.assign(window.corners.begin(), window.corners.end());
      // Preserve the input ring's winding orientation.
      if (signedSphericalArea(ring.vertices) < 0.0L)
         std::reverse(outClipped.begin(), outClipped.end());
   }
}

////////////////////////////////////////////////////////////////////////////////
long double
DgSphClip::signedSphericalArea (const std::vector<DgDVec3D>& ring)
{
   if (ring.size() < 3) return 0.0L;
   const DgDVec3D& anchor = ring[0];
   long double sum = 0.0L;
   for (size_t i = 1; i + 1 < ring.size(); ++i)
      sum += DgDVec3D::sphericalExcess(anchor, ring[i], ring[i + 1]);
   return sum;
}
