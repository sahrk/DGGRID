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
// DgClipperScale.h: checked floating-to-integer scaling helpers for Clipper
//
////////////////////////////////////////////////////////////////////////////////

#ifndef DGCLIPPERSCALE_H
#define DGCLIPPERSCALE_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace dgclip {

enum class ScaleStatus {
   OK = 0,
   NonFiniteCoord,
   InvalidScale,
   Overflow
};

// Largest integer <= hiRange that is exactly representable in a floating-point
// type with `fpDigits` binary significand bits, so comparing a rounded floating
// value against static_cast<long double>(bound) can never admit a value whose
// conversion to long long would exceed hiRange or trigger float-cast-overflow.
inline long long safeMaxScaledIntForDigits(long long hiRange, int fpDigits)
{
   if (hiRange <= 0 || fpDigits <= 0) return 0;
   const unsigned long long u = static_cast<unsigned long long>(hiRange);
   int bits = 0;
   while (bits < 64 && (u >> bits) != 0ULL) ++bits;
   if (fpDigits >= bits) return hiRange;
   const int shift = bits - fpDigits;
   if (shift >= 64) return 0;
   const unsigned long long mask = ~((1ULL << shift) - 1ULL);
   return static_cast<long long>(u & mask);
}

inline long long safeMaxScaledInt(long long hiRange)
{
   return safeMaxScaledIntForDigits(hiRange,
                                    std::numeric_limits<long double>::digits);
}

// Multiply `coord` by `scale` in long double, round to nearest with ties away
// from zero (std::roundl), validate against the platform-safe bound <= hiRange,
// and only then convert to long long.
inline ScaleStatus checkedScaleToInt(long double coord,
                                     long double scale,
                                     long long hiRange,
                                     long long& out,
                                     long double* roundedOut = nullptr)
{
   if (!std::isfinite(coord)) return ScaleStatus::NonFiniteCoord;
   if (!std::isfinite(scale) || !(scale > 0.0L)) return ScaleStatus::InvalidScale;

   const long long maxInt = safeMaxScaledInt(hiRange);
   if (maxInt <= 0) return ScaleStatus::Overflow;

   const long double product = coord * scale;
   if (!std::isfinite(product)) return ScaleStatus::Overflow;

   const long double rounded = std::roundl(product);
   if (roundedOut) *roundedOut = rounded;
   if (!std::isfinite(rounded)) return ScaleStatus::Overflow;

   const long double safeBound = static_cast<long double>(maxInt);
   if (std::fabsl(rounded) > safeBound) return ScaleStatus::Overflow;

   out = static_cast<long long>(rounded);
   return ScaleStatus::OK;
}

// Default target internal scale for gnomonic metres (1 nm storage lattice).
static constexpr long double kTargetGnomonicScale = 1.0e9L;

// Maximum scaled gnomonic coordinate allowed when selecting the internal
// gnomonic scale G. Keeps scaled coordinates well below 64-bit Clipper hiRange
// (~4.61e18) and within a tight double-precision accuracy budget (~16 nm ULP
// at 1e17, ~2-4 nm ULP for Earth quads at ~1.8e16).
static constexpr long double kMaxGnomonicScaledCoord = 1.0e17L;

// Select a common safe scale G <= targetScale for gnomonic subject and quad
// boundary coordinates whose maximum absolute coordinate is maxAbsCoordMetres.
// Steps down by powers of 2 from targetScale when needed so cache keys remain
// discrete and exact.
inline long double selectSafeGnomonicScale(
      long double maxAbsCoordMetres,
      long long hiRange,
      long double targetScale = kTargetGnomonicScale,
      long double maxAccuracyScaled = kMaxGnomonicScaledCoord)
{
   if (!std::isfinite(maxAbsCoordMetres) || maxAbsCoordMetres < 0.0L)
      return 0.0L;
   if (!std::isfinite(targetScale) || !(targetScale > 0.0L))
      return 0.0L;

   const long double safeIntLimit =
         0.5L * static_cast<long double>(safeMaxScaledInt(hiRange));
   if (!(safeIntLimit > 0.0L)) return 0.0L;

   const long double maxScaled =
         (std::isfinite(maxAccuracyScaled) && maxAccuracyScaled > 0.0L)
               ? std::min(safeIntLimit, maxAccuracyScaled)
               : safeIntLimit;

   if (maxAbsCoordMetres == 0.0L) return targetScale;

   long double g = targetScale;
   while (g > 0.0L && maxAbsCoordMetres * g > maxScaled) {
      g *= 0.5L;
   }
   return g;
}

} // namespace dgclip

#endif // DGCLIPPERSCALE_H
