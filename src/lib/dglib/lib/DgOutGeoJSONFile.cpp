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
// DgOutGeoJSONFile.cpp: DgOutGeoJSONFile class implementation
//
////////////////////////////////////////////////////////////////////////////////

#include <sstream>
#include <iostream>

#include <dglib/DgOutGeoJSONFile.h>
#include <dglib/DgLocList.h>
#include <dglib/DgPolygon.h>
#include <dglib/DgLocation.h>
#include <dglib/DgCell.h>
#include <dglib/DgGeoDegRF.h>

DgOutGeoJSONFile::DgOutGeoJSONFile(const DgGeoDegRF& rf,
    const std::string& filename, int precision, bool isPointFile,
    DgReportLevel failLevel)
   : DgOutLocTextFile (filename, rf, isPointFile, "geojson", precision,
        failLevel)
{
   // test for override of vecAddress
   if (!rf.hasVecAddress())
      DgOutputStream::report("DgOutGeoJSONFile::DgOutGeoJSONFile(): RF " + rf.name() +
             " must override the vecAddress() method", DgBase::Fatal);

   DgOutGeoJSONFile::setFormatStr();
   preamble();
}

DgOutGeoJSONFile::~DgOutGeoJSONFile()
{
   postamble();
   DgOutGeoJSONFile::close();
}

void DgOutGeoJSONFile::preamble()
{
   DgOutGeoJSONFile& o(*this);   // make life a bit easier
   o << "{";
   o << "\"type\":\"FeatureCollection\",";
   o << "\"features\":[";
   o.flush();
}

void DgOutGeoJSONFile::startFeature()
{
   if (!isFirstFeature_) *this << ",\n";
   isFirstFeature_ = false;
}

void DgOutGeoJSONFile::postamble()
{
   DgOutGeoJSONFile& o(*this);

   o << "]}\n";
   o.flush();
}

DgOutLocFile&
DgOutGeoJSONFile::writeVec (const DgDVec2D& pt)
{
   DgOutGeoJSONFile& o(*this);

   const std::string buff = formatVec(pt.x(), pt.y());

   o << buff;

   o.flush();

   return o;
}

DgOutLocFile&
DgOutGeoJSONFile::writePoint (const DgLocation& loc, const std::string* label,
                  const DgDataList* /* dataList */)
{
   DgOutGeoJSONFile& o(*this);

   startFeature();
   o << "{\"type\":\"Feature\",";
   o << "\"properties\":{";
   if (label)
      o << "\"name\": \"" << *label << "\"";
   o << "},";
   o << "\"geometry\":{";
   o << "\"type\":\"Point\",";
   o << "\"coordinates\":";

   o.writeVec(rf().getVecLocation(loc));

   o << "}}";
   o.flush();

   return *this;
}

DgOutLocFile&
DgOutGeoJSONFile::writePolyline (const DgLocVector& vec, const std::string* label,
   const DgLocation* /* cent */,
                  const DgDataList* /* dataList */)
{
   DgOutGeoJSONFile& o(*this);

   startFeature();
   o << "{\"type\":\"Feature\",";
   o << "\"properties\":{";
   if (label)
      o << "\"name\": \"" << *label << "\"";
   o << "},";
   o << "\"geometry\":{";
   o << "\"type\":\"Polygon\",";
   o << "\"coordinates\":[[";

   const std::vector<DgAddressBase *>& v = vec.addressVec();
   for(std::vector<DgAddressBase *>::const_iterator i = v.begin(); v.end() != i; ++i)
   {
         o.writeVec(rf().getVecAddress(*(*i)));
         o << ",";
   }

   // rewrite first vertex:
   o.writeVec(rf().getVecAddress(*v[0]));

   o << "]]}}";
   o.flush();

   return *this;
}

DgOutLocFile&
DgOutGeoJSONFile::writePolygon (const DgPolygon& poly, const std::string* label,
   const DgLocation* /* cent */,
   const DgDataList* /* dataList */)
{
   DgOutGeoJSONFile& o(*this);

   startFeature();
   o << "{\"type\":\"Feature\",";
   o << "\"properties\":{";
   if (label)
      o << "\"name\": \"" << *label << "\"";
   o << "},";
   o << "\"geometry\":{";
   o << "\"type\":\"Polygon\",";
   o << "\"coordinates\":[[";

   const std::vector<DgAddressBase *>& v = poly.addressVec();
   for(std::vector<DgAddressBase *>::const_iterator i = v.begin(); v.end() != i; ++i)
   {
         o.writeVec(rf().getVecAddress(*(*i)));
         o << ",";
   }

   // rewrite first vertex:
   o.writeVec(rf().getVecAddress(*v[0]));

   o << "]]}}";
   o.flush();

   return *this;
}
