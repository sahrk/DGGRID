/******************************************************************************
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
// SubOpIn.cpp: SubOpIn class implementation
//
////////////////////////////////////////////////////////////////////////////////

#include <algorithm>
#include <dglib/DgBoundedIDGG.h>
#include <dglib/DgLocation.h>
#include <dglib/DgInLocTextFile.h>
#include <dglib/DgInGdalFile.h>
//#include <dglib/DgHierNdxSysType.h>

#include "OpBasic.h"
#include "SubOpBasicMulti.h"
#include "SubOpIn.h"

using dgg::addtype::DgAddressType;
using dgg::addtype::DgHierNdxSysType;
using dgg::addtype::DgHierNdxFormType;

////////////////////////////////////////////////////////////////////////////////
SubOpIn::SubOpIn (OpBasic& op, bool _activate)
   : SubOpBasic (op, _activate),
     inFile (nullptr), pInRF (nullptr),
     inAddType (dgg::addtype::InvalidAddressType),
     inHierNdxSysType(InvalidHierNdxSysType), inHierNdxFormType(Int64), isPointInput (false),
     inSeqNum (false), inputDelimiter (' ')
{
}

////////////////////////////////////////////////////////////////////////////////
int
SubOpIn::initializeOp (void)
{
   // input_files <fileName1 fileName2 ... fileNameN>
   pList().insertParam(new DgStringParam("input_files", "vals.txt"));

   // input_file_name <fileName>
   // if user sets this it will override any setting of input_files
   pList().insertParam(new DgStringParam("input_file_name", "valsin.txt"));

/*
   if (op.mainOp.operation == "TRANSFORM_POINTS") {
      // input_address_field_type < FIRST_FIELD | NAMED_FIELD | GEO_POINT >
      // where is the location address in a feature?
      choices.push_back(new std::string("FIRST_FIELD"));
      choices.push_back(new std::string("NAMED_FIELD"));
*/
      // determines the index from the input point geometry
      // note this differs from having a geo point in a (text)
      // field (that is the intent when fully implemented)
/* not yet used
      pList().insertParam("input_address_field_type", "GEO_POINT", {"GEO_POINT"});
*/
/*
      // input_address_field_name <fieldName>
      // used when input_address_field_type is NAMED_FIELD
      pList().insertParam(new DgStringParam("input_address_field_name", "global_id"));
   }
*/
   // point_input_file_type <NONE | TEXT | GDAL>
   {
      std::vector<std::string> ch = {"NONE", "TEXT"};
#ifdef USE_GDAL
      ch.push_back("GDAL");
#endif
      std::string def = ((op.mainOp.operation == "GENERATE_GRID") ? "NONE" : "TEXT");
      pList().insertParam("point_input_file_type", def, ch);
   }

/*
#ifdef USE_GDAL
   // point_input_gdal_format <gdal driver type>
   pList().insertParam(new DgStringParam("point_input_gdal_format", "GeoJSON"));
#endif
*/

   // input_address_type < GEO | PROJTRI | Q2DD | Q2DI |
   //        SEQNUM | VERTEX2DD | HIERNDX >
   // KEVIN?? def = ((op.mainOp.operation != "TRANSFORM_POINTS") ? "GEO" : "SEQNUM");
   pList().insertParam("input_address_type", "GEO",
                       dgg::addtype::inputAddressTypeChoices());

    // input_hier_ndx_system < ZORDER | Z3 | Z7 | H3 | QUADTREE | NONE >
    // used if input_address_type is HIERNDX
   auto hierChoices = dgg::addtype::hierNdxSysTypeChoices();
   hierChoices.push_back("NONE");
#ifndef USE_H3
   // H3 is not a choice unless DGGRID is built with the H3 library
   hierChoices.erase(std::remove(hierChoices.begin(), hierChoices.end(), "H3"),
                     hierChoices.end());
#endif
   pList().insertParam("input_hier_ndx_system", "Z3", hierChoices);

    // input_hier_ndx_form < INT64 | DIGIT_STRING | NONE >
    // used if input_address_type is HIERNDX
   pList().insertParam("input_hier_ndx_form", "INT64",
                       {"INT64", "DIGIT_STRING", "NONE"});

   // input_delimiter <v is any character in long double quotes>
   pList().insertParam(new DgStringParam("input_delimiter", "\" \"", true ,false));

   return 0;

} // int SubOpIn::initializeOp

////////////////////////////////////////////////////////////////////////////////
int
SubOpIn::setupOp (void)
{
   /////// fill state variables from the parameter list //////////

   std::string inFileStr;
   getParamValue(pList(), "input_files", inFileStr, false);

   // input file name
   getParamValue(pList(), "input_file_name", inTextFileName, false);

   // check if input_file_name was user set; if it is override input_files
   DgApAssoc* assoc = pList().getParam("input_file_name", false);
   bool isSingleUserSet = assoc && assoc->isUserSet();
   assoc = pList().getParam("input_files", false);
   bool isMultiUserSet = assoc && assoc->isUserSet();
   if (!isMultiUserSet || isSingleUserSet){
      inFileStr = inTextFileName;
   }

   // file names are separated by spaces and/or tabs
   dgg::util::ssplit(inFileStr, inputFiles, " \t");

/*
   if (op.mainOp.operation == "TRANSFORM_POINTS") {
      // input address field type
      getParamValue(pList(), "input_address_field_type", addFldType, false);

      // input address field name
      getParamValue(pList(), "input_address_field_name", addFldName, false);
   } else {
*/
      addFldType = "GEO_POINT";
      addFldName = "global_id"; // not currently used
//   }

   // type of point input file
   getParamValue(pList(), "point_input_file_type", pointInputFileType, false);
   const bool operationUsesPointInput =
       op.mainOp.operation == "GENERATE_GRID_FROM_POINTS" ||
       op.mainOp.operation == "BIN_POINT_VALS" ||
       op.mainOp.operation == "BIN_POINT_PRESENCE" ||
       op.mainOp.operation == "TRANSFORM_POINTS";
   isPointInput = operationUsesPointInput && pointInputFileType != "NONE";

/*
#ifdef USE_GDAL
   // input gdal driver
   getParamValue(pList(), "point_input_gdal_format", gdalDriver, false);
#endif
*/

   // input address type
   std::string dummy;
   getParamValue(pList(), "input_address_type", dummy, false);
   dummy = dgg::util::toUpper(dummy);
   inAddType = dgg::addtype::stringToAddressType(dummy);

   getParamValue(pList(), "input_hier_ndx_system", dummy, false);
   dummy = dgg::util::toUpper(dummy);
   inHierNdxSysType = dgg::addtype::stringToHierNdxSysType(dummy);

   getParamValue(pList(), "input_hier_ndx_form", dummy, false);
   dummy = dgg::util::toUpper(dummy);
   inHierNdxFormType = dgg::addtype::stringToHierNdxFormType(dummy);
/*
   if (inAddType == dgg::addtype::DgAddressType::HierNdx) {
       // KEVIN: this will all go away in version 9.0
        if (inHierNdxFormType == dgg::addtype::Int64) {
           switch (inHierNdxSysType) {
               case dgg::addtype::DgHierNdxSysType::Z3:
                   inAddType = dgg::addtype::Z3V8;
                   break;
                case dgg::addtype::DgHierNdxSysType::ZOrder:
                   inAddType = dgg::addtype::DgAddressType::ZOrderV8;
                   break;
               default: ;
           }
       } else { // must be DigitString
           switch (inHierNdxSysType) {
               case dgg::addtype::DgHierNdxSysType::Z3:
                   inAddType = dgg::addtype::Z3String;
                   break;
               case dgg::addtype::DgHierNdxSysType::ZOrder:
                   inAddType = dgg::addtype::ZOrderString;
                   break;
               default: ;
           }
       }

    }
 */
    // not for a dggs_type preset (e.g. ISEA3HSZ) that supplies Z3 itself
    const DgApAssoc* inAddTypeParam = pList().getParam("input_address_type", false);
    const DgApAssoc* inSysParam = pList().getParam("input_hier_ndx_system", false);
    const bool inZ3UserSet = (inAddTypeParam && inAddTypeParam->isUserSet()) ||
                          (inSysParam && inSysParam->isUserSet());
    if (inAddType == dgg::addtype::HierNdx && inHierNdxSysType == dgg::addtype::Z3 &&
        inZ3UserSet) {
        ::report("in DGGRID version 9.0 the default padding digit for Z3 indexes has switched "
                 "from 0 to 3.\n"
                 "Set parameter z3_invalid_digit if you want a different digit used.",
                 DgBase::Warning);
    }

   // input delimiter
   getParamValue(pList(), "input_delimiter", dummy, false);
   if (dummy.length() != 3 || dummy.c_str()[0] != '"' ||
          dummy.c_str()[2] != '"') {
      ::report(
      "invalid input_delimiter; must be a single char in double quotes",
      DgBase::Fatal);
   }
   inputDelimiter = dummy.c_str()[1];

   return 0;

} // SubOpIn::setupOp

////////////////////////////////////////////////////////////////////////////////
int
SubOpIn::cleanupOp (void) {

   return 0;

} // SubOpIn::cleanupOp

//////////////////////////////////////////////////////////////////////////////
DgInLocStreamFile*
SubOpIn::makeNewInFile (const DgRFBase& rfIn, const std::string* fileNameIn,
           DgBase::DgReportLevel failLevel)
{
   DgInLocStreamFile* newFile = nullptr;
   if (pointInputFileType == "TEXT") {
     newFile = new DgInLocTextFile(rfIn, fileNameIn, failLevel);
#ifdef USE_GDAL
   } else if (pointInputFileType == "GDAL") {
      // GDAL point geometry is longitude/latitude, independent of the
      // address type used for text records.
      newFile = new DgInGdalFile (op.dggOp.inputDeg(), fileNameIn, failLevel);
#endif
   } else {
      ::report("SubOpIn::makeNewInFile(): invalid point input file type " +
          pointInputFileType, DgBase::Fatal);
   }

   return newFile;

} // DgInLocStreamFile* SubOpIn::makeNewInFile

////////////////////////////////////////////////////////////////////////////////
DgLocationData*
SubOpIn::getNextLoc (void) {

   DgLocationData* loc = nullptr;

   // currently only works on point files
   if (!isPointInput)
      return loc;

   // executeOp should have been called
   if (!inFile)
      return loc;

   while (1) {
      if (pointInputFileType == "TEXT") {
         std::string line;
         bool haveLine = false;
         while (std::getline(*inFile, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) { haveLine = true; break; }
         }
         if (haveLine) {  // we have an input line
            loc = op.primarySubOp->inStrToPointLoc(line);
            break;
         }
      } else if (pointInputFileType == "GDAL") {
         loc = new DgLocationData();
         *inFile >> *loc;

         if (!inFile->eof()) {  // we have an input line
            break;
         } else { // eof so loc is invalid
            delete loc;
            loc = nullptr;
         }
      } else {
         ::report("SubOpIn::getNextLoc(): invalid point input file type " +
                   pointInputFileType, DgBase::Fatal);
      }

      // if we're here we're at EOF
      inFile->close();
      delete inFile;
      inFile = nullptr;

      // try to go to the next file
      fileNum++;
      if (fileNum < inputFiles.size()) {
         // open next file and try to read again
         inTextFileName = inputFiles[fileNum];
         inFile = makeNewInFile(*pInRF, &inTextFileName, DgBase::Fatal);
      } else { // at EOF on last file
        break;
      }
   }

#if DGDEBUG
   if (loc) dgcout << "INPUT: " << *loc << std::endl;
#endif
   return loc;

} // DgLocationData* SubOpIn::getNextLoc

////////////////////////////////////////////////////////////////////////////////
void
SubOpIn::checkAddress (const DgLocation& loc, const std::string& inStr) const {

   // Superfund input does not use inAddType
   if (op.dggOp.isSuperfund) return;

   const DgIDGGBase& dgg = op.dggOp.dgg();
   bool valid = true;
   switch (inAddType) {

      case dgg::addtype::Geo: {
         const long double lat = op.dggOp.inputDeg().getAddress(loc)->y();
         valid = lat >= -90.0L && lat <= 90.0L;
         break;
      }

      case dgg::addtype::ProjTri: {
         const int tri = dgg.projTriRF().getAddress(loc)->triNum();
         valid = tri >= 0 && tri < 20;
         break;
      }

      case dgg::addtype::Vertex2DD: {
         const DgVertex2DDCoord& v = *dgg.vertexRF().getAddress(loc);
         valid = v.vertNum() >= 0 && v.vertNum() < 12 &&
                 v.triNum() >= 0 && v.triNum() < 6;
         break;
      }

      case dgg::addtype::Q2DD: {
         const int quad = dgg.q2ddRF().getAddress(loc)->quadNum();
         valid = quad >= 0 && quad < 12;
         break;
      }

      case dgg::addtype::Q2DI: {
         // not every (i, j) within the bounds of a Class II or III grid is a cell
         const DgQ2DICoord& q2di = *dgg.getAddress(loc);
         valid = q2di.quadNum() >= 0 && q2di.quadNum() < 12 &&
                 dgg.bndRF().validAddress(q2di) &&
                 dgg.bndRF().bnd2D().validAddress(q2di.coord());
         break;
      }

      default: ;
   }

   if (!valid)
      ::report(std::string("invalid ") + dgg::addtype::addTypeStrings[inAddType] +
               " input address: " + inStr, DgBase::Fatal);

} // void SubOpIn::checkAddress

////////////////////////////////////////////////////////////////////////////////
void
SubOpIn::resetInFile (void) {

   // currently only for point files
   if (!isPointInput) return;

   if (inFile) {
      inFile->close();
      delete inFile;
      inFile = nullptr;
   }

   fileNum = 0; // use first file
   inTextFileName = inputFiles[fileNum];
   inFile = makeNewInFile(*pInRF, &inTextFileName, DgBase::Fatal);

} // void SubOpIn::resetInFile

////////////////////////////////////////////////////////////////////////////////
int
SubOpIn::executeOp (void) {

   // currently only setup for point files
   if (!isPointInput)
      return 0;

   const DgIDGGBase& dgg = op.dggOp.dgg();

   // set-up the input reference frame
    if (inSeqNum) {
        pInRF = &dgg;
    } else if (!op.dggOp.isSuperfund) { // use input address type
      inSeqNum = op.dggOp.addressTypeToRF(inAddType, inHierNdxSysType, inHierNdxFormType, &pInRF,
                                         nullptr, nullptr, nullptr, -1, SubOpDGG::GeographicBoundary::Input);
      if (!pInRF)
         ::report("SubOpIn::executeOp(): invalid input RF", DgBase::Fatal);
   }

   // open first file
   resetInFile();

   return 0;

} // SubOpIn::executeOp


////////////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
