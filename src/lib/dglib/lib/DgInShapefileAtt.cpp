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
// DgInShapefileAtt.cpp: DgInShapefileAtt class implementation
//
////////////////////////////////////////////////////////////////////////////////

#include <sstream>

#include <dglib/DgInShapefileAtt.h>
#include <dglib/DgLocList.h>
#include <dglib/DgPolygon.h>
#include <dglib/DgPolygon.h>
#include <dglib/DgLocation.h>
#include <dglib/DgCell.h>
#include <dglib/DgContCartRF.h>

////////////////////////////////////////////////////////////////////////////////
DgInShapefileAtt::DgInShapefileAtt (const DgEllipsoidRF& geoRFIn,
            const std::string* fileNameIn, DgReportLevel failLevelIn)
   : DgInShapefile (geoRFIn, fileNameIn, failLevelIn),
      dbfFile_ (NULL), numFields_ (0)
{
   if (fileNameIn && shpFile_)
      if (!openDbf(DgBase::Silent))
         report("DgInShapefileAtt::DgInShapefileAtt() unable to open file " +
                fileName_, failLevel());

} // DgInShapefileAtt::DgInShapefileAtt

////////////////////////////////////////////////////////////////////////////////
bool
DgInShapefileAtt::open (const std::string* fileNameIn, DgReportLevel failLevelIn)
{
   if (!openShp(fileNameIn, failLevelIn))
      return false;

   return openDbf(failLevelIn);
}

////////////////////////////////////////////////////////////////////////////////
bool
DgInShapefileAtt::openDbf (DgReportLevel failLevelIn)
{
   if (dbfFile_)
   {
      DBFClose(dbfFile_);
      dbfFile_ = NULL;
      numFields_ = 0;
      fields_.clear();
   }

   dbfFile_ = DBFOpen(fileName_.c_str(), "rb");
   if (dbfFile_ == NULL)
   {
      report("DgInShapefileAtt::open() unable to open dbf file " +
             fileName_, failLevelIn);
      return false;
   }

   DBFFieldType type;
   char fName[12];
   int w, p;
   numFields_ = DBFGetFieldCount(dbfFile_);
   for (int i = 0; i < numFields_; i++)
   {
      type = DBFGetFieldInfo(dbfFile_, i, fName, &w, &p);
      if (type == FTInvalid)
      {
         report("DgInShapefileAtt::open() invalid field #" +
                dgg::util::to_string(i) + " in dbf file " +
                fileName_, failLevelIn);
         return false;
      }

      DgDBFfield f(fName, type, i, w, p);
      fields_.insert(f);
   }

   return true;
}

////////////////////////////////////////////////////////////////////////////////
void
DgInShapefileAtt::close (void)
{
   if (dbfFile_)
   {
      DBFClose(dbfFile_);
      dbfFile_ = NULL;
      numFields_ = 0;
      fields_.clear();
   }

   DgInShapefile::close();
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
void
DgInShapefileAtt::getNextEntity (void)
{
   DgInShapefile::getNextEntity();

   curObjFields_.clear();

   for (std::set<DgDBFfield>::iterator it = fields_.begin(); it != fields_.end(); it++)
   {
      if (!DBFIsAttributeNULL(dbfFile_, curRecNum_, it->fieldNum()))
         curObjFields_.insert(*it);
   }
}

////////////////////////////////////////////////////////////////////////////////
