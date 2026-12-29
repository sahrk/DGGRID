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
// SubOpGen.cpp: SubOpGen class implementation
//
////////////////////////////////////////////////////////////////////////////////

// USE_GDAL is set in MakeIncludes
#ifdef USE_GDAL
#include <gdal.h>
#endif

#include <iostream>
#include <set>
#include <sstream>
#include <cstdlib>

#include "clipper.hpp"
#include <dglib/DgClipperScale.h>
#include <dglib/DgIVec2D.h>
#include <dglib/DgInputStream.h>
#include <dglib/DgInAIGenFile.h>
#include <dglib/DgInShapefile.h>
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
#include <dglib/DgRandom.h>
#include <dglib/DgCell.h>
#include <dglib/DgLocList.h>
#include <dglib/DgDmdD4Grid2D.h>
#include <dglib/DgDmdD4Grid2DS.h>
#include <dglib/DgTriGrid2D.h>
#include <dglib/DgOutRandPtsText.h>
/*
#include <dglib/DgZOrderRF.h>
#include <dglib/DgZOrderStringRF.h>
#include <dglib/DgZ3RF.h>
#include <dglib/DgZ3StringRF.h>
*/
#include "DgHexSF.h"

#include "OpBasic.h"
#include "SubOpGen.h"

////////////////////////////////////////////////////////////////////////////////
SubOpGen::SubOpGen (OpBasic& op, bool _activate)
   : SubOpBasicMulti (op, _activate),
     wholeEarth (false), regionClip (false),
     //seqToPoly(false), indexToPoly (false),
     pointClip (false),
     coarseCellClip (false), addressGen (false), useGDAL (false),
     clipAIGen (false), clipGDAL(false), clipShape(false), clipCellRes (0),
     addressFiles(false),
     nClipCellDensify (1), doPointInPoly (true),
     doPolyIntersect (false), polyclipAlgo (CLIPPER1)
{
   // turn-on/off the available sub operations
   op.mainOp.active = true;
   op.dggOp.active = true;
   op.inOp.active = true;
   op.outOp.active = true;
}

////////////////////////////////////////////////////////////////////////////////
int
SubOpGen::initializeOp (void)
{
#ifdef USE_GDAL
   // clip_using_holes <TRUE | FALSE>
   pList().insertParam(new DgBoolParam("clip_using_holes", false));
#endif

   // geodetic_densify <long double: decimal degrees> (v >= 0.0)
   pList().insertParam(new DgDoubleParam("geodetic_densify", 0.0, 0.0, 360.0));

/* v8
   // clip_subset_type <WHOLE_EARTH | AIGEN | SHAPEFILE | GDAL | SEQNUMS | ADDRESSES |
   //                    COARSE_CELLS | INPUT_ADDRESS_TYPE >
   // KEVIN: currently no ADDRESSES or COARSE_CELL_FILES
   // clip_subset_type <WHOLE_EARTH | AIGEN | SHAPEFILE | GDAL |
   //                   ADDRESSES | ADDRESS_FILES | COARSE_CELLS | COARSE_CELL_FILES >
*/
   // KEVIN: currently no ADDRESSES
   // clip_subset_type <WHOLE_EARTH | AIGEN | SHAPEFILE | GDAL |
   //                   ADDRESS_FILES | COARSE_CELLS | COARSE_CELL_FILES >
   {
      std::vector<std::string> ch = {"WHOLE_EARTH", "AIGEN", "SHAPEFILE",
                                     "ADDRESS_FILES", "INPUT_ADDRESS_TYPE", "COARSE_CELLS",
                                     "COARSE_CELL_FILES"};
#ifdef USE_GDAL
      ch.insert(ch.begin() + 3, "GDAL");
#endif
      pList().insertParam(new DgStringChoiceParam("clip_subset_type", "WHOLE_EARTH", ch));
   }

   // clip_cell_addresses <clipCell1 clipCell2 ... clipCellN>
   pList().insertParam(new DgStringParam("clip_cell_addresses", ""));

   // clip_cell_res <int> (0 < v <= MAX_DGG_RES)
   pList().insertParam(new DgIntParam("clip_cell_res", 1, 1, SubOpDGG::MAX_DGG_RES));

   // clip_cell_densification <int> (0 <= v <= 500)
   pList().insertParam(new DgIntParam("clip_cell_densification", 1, 0, 500));

   // clip_region_files <fileName1 fileName2 ... fileNameN>
   pList().insertParam(new DgStringParam("clip_region_files", "test.gen"));

   // clip_type <POLY_INTERSECT>
   pList().insertParam("clip_type", "POLY_INTERSECT", {"POLY_INTERSECT"});

   // clipper_scale_factor <unsigned long int>
   pList().insertParam(new DgULIntParam("clipper_scale_factor", 1000000L, 1, ULONG_MAX, true));

   // polyclip_algo <GDAL (with GEOS) | CLIPPER1>; GDAL is the default when
   // built with GDAL
   {
#ifdef USE_GDAL
      std::vector<std::string> choices = {"GDAL", "CLIPPER1"};
#else
      std::vector<std::string> choices = {"CLIPPER1"};
#endif
      pList().insertParam(new DgStringChoiceParam("polyclip_algo", choices[0], choices));
   }

   return 0;

} // int SubOpGen::initializeOp

////////////////////////////////////////////////////////////////////////////////
int
SubOpGen::setupOp (void)
{
   /////// fill state variables from the parameter list //////////

   std::string dummy;
   getParamValue(pList(), "clip_subset_type", dummy, false);
   dummy = dgg::util::toUpper(dummy);
   // handle deprecated value
   if (dummy == "INPUT_ADDRESS_TYPE") {
      dummy = "ADDRESS_FILES";
      ::report(
         "clip_subset_type value INPUT_ADDRESS_TYPE has been renamed ADDRESS_FILES "
         "in version 9.0b. The name INPUT_ADDRESS_TYPE will go away in a future version.", DgBase::Warning);
   }

   wholeEarth = false;
   useGDAL = false;
   clipAIGen = false;
   clipGDAL = false;
   coarseCellClip = false;
   addressGen = false;
   addressFiles = false;
   //clipCellFiles = false;
   //seqToPoly = false;
   //indexToPoly = false;
   if (dummy == "WHOLE_EARTH")
      wholeEarth = true;
   else if (dummy == "AIGEN"){
      regionClip = true;
      clipAIGen  = true;
   } else if (dummy == "SHAPEFILE"){
      regionClip = true;
      clipShape  = true;
// USE_GDAL is set in MakeIncludes
#ifdef USE_GDAL
   } else if (dummy == "GDAL") {
      regionClip = true;
      useGDAL = true;
      clipGDAL  = true;
#endif
/*
   } else if (dummy == "SEQNUMS") {
      if (op.dggOp.isApSeq)
         ::report("clip_subset_type of SEQNUMS not supported for dggs_aperture_type of SEQUENCE",
                  DgBase::Fatal);

      seqToPoly = true;
   } else if (dummy == "POINTS") {
      pointClip = true;
*/
//KEVIN: currently no ADDRESSES (on line in metafile)
   } else if (dummy == "ADDRESSES" || dummy == "ADDRESS_FILES") {
      addressGen = true;

      // Superfund indexes are only known while traversing the grid
      if (op.dggOp.isSuperfund)
         ::report("dggs_type SUPERFUND does not support clip_subset_type "
                  + dummy, DgBase::Fatal);

      if (dummy == "ADDRESS_FILES")
          addressFiles = true;
   } else if (dummy == "COARSE_CELLS" || dummy == "COARSE_CELL_FILES") {
      coarseCellClip = true;
      if (dummy == "COARSE_CELL_FILES")
         addressFiles = true;
   } else
      ::report("Unrecognised value for 'clip_subset_type'", DgBase::Fatal);

   getParamValue(pList(), "clip_cell_res", clipCellRes, false);
   getParamValue(pList(), "clip_cell_densification", nClipCellDensify, false);
   getParamValue(pList(), "clip_cell_addresses", clipCellsStr, false);

   //// region file names

   std::string regFileStr;
   getParamValue(pList(), "clip_region_files", regFileStr, false);

   dgg::util::ssplit(regFileStr, regionFiles, " \t");

   getParamValue(pList(), "geodetic_densify", geoDens, false);
   geoDens *= M_PI / 180.0;

   getParamValue(pList(), "clip_type", dummy, false);
   dummy = dgg::util::toUpper(dummy);
   if (dummy == "POLY_INTERSECT") {
      doPolyIntersect = true;
      doPointInPoly = false;
   } else {
      doPolyIntersect = false;
      doPointInPoly = true;
   }

#ifdef USE_GDAL
   getParamValue(pList(), "clip_using_holes", useHoles, false);
#endif

   getParamValue(pList(), "clipper_scale_factor", clipperFactor, false);
   invClipperFactor = 1.0L / static_cast<long double>(clipperFactor);

   getParamValue(pList(), "polyclip_algo", dummy, false);
   polyclipAlgo = CLIPPER1;
#ifdef USE_GDAL
   if (dgg::util::toUpper(dummy) == "GDAL") {
      if (OGRGeometryFactory::haveGEOS())
         polyclipAlgo = GDAL_POLYCLIP;
      else if (pList().getParam("polyclip_algo", false)->isUserSet())
         ::report("polyclip_algo GDAL requires a GDAL library built with GEOS",
                  DgBase::Fatal);
      else // GDAL is only the default; fall back to Clipper
         ::report("GDAL library lacks GEOS; using polyclip_algo CLIPPER1",
                  DgBase::Warning);
   }
#endif

   const long long maxClipperScale = dgclip::safeMaxScaledInt(ClipperLib::hiRange);
   if (polyclipAlgo == CLIPPER1 &&
       static_cast<unsigned long long>(clipperFactor) >
             static_cast<unsigned long long>(maxClipperScale)) {
      std::ostringstream message;
      message << "clipper_scale_factor " << clipperFactor
              << " exceeds compiled Clipper integer limit " << maxClipperScale
              << " for polyclip_algo CLIPPER1";
      ::report(message.str(), DgBase::Fatal);
   }

   return 0;

} // SubOpGen::setupOp

////////////////////////////////////////////////////////////////////////////////
int
SubOpGen::cleanupOp (void) {

   return 0;

} // SubOpGen::cleanupOp

////////////////////////////////////////////////////////////////////////////////
// executeOp is defined in SubOpGenHelper.cpp

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
