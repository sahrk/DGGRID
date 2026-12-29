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
// DgOutGeoJSONFile.h: DgOutGeoJSONFile class definitions
//
// Version 7.0 - Kevin Sahr, 12/14/14
// - Matt Gregory, Added GeoJSON support, 10/4/13
// Version 6.1 - Kevin Sahr, 5/23/13
//
////////////////////////////////////////////////////////////////////////////////

#ifndef DGOUTGEOJSONFILE_H
#define DGOUTGEOJSONFILE_H

#include <dglib/DgOutLocTextFile.h>
#include <dglib/DgUtil.h>

#include <iostream>
#include <string>

class DgDVec2D;
class DgPolygon;
class DgGeoDegRF;

class DgOutGeoJSONFile : public DgOutLocTextFile
{
   public:

      DgOutGeoJSONFile(const DgGeoDegRF& rf,
         const std::string& filename = "", int precision = 7,
         bool isPointFile = false, DgReportLevel failLevel = DgBase::Fatal);

      ~DgOutGeoJSONFile();

      virtual void close(void) { std::ofstream::close(); }

   protected:

      virtual DgOutLocFile& writePoint (const DgLocation& loc,
                                const std::string* label,
                                const DgDataList* dataList);

      virtual DgOutLocFile& writePolyline (const DgLocVector& vec,
                                const std::string* label,
                                const DgLocation* cent,
                                const DgDataList* dataList);

      virtual DgOutLocFile& writePolygon (const DgPolygon& poly,
                                const std::string* label,
                                const DgLocation* cent,
                                const DgDataList* dataList);

      virtual DgOutLocFile& writeVec (const DgDVec2D& pt);

      virtual void setFormatStr(void)
      {
          std::ostringstream os;
          os << "[%#." << getPrecision() << "LF,"
             << "%#." << getPrecision() << "LF]";
             //<< "%#." << getPrecision() << "LF,0.0]";  // with altitude

          formatStr_ = os.str();
      }

   private:

      // GeoJSON helpers:
      void preamble();
      void postamble();

      // separates each feature from the one before
      void startFeature();
      bool isFirstFeature_ = true;
};

#endif
