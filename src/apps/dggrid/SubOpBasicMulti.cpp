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
// SubOpBasicMulti.cpp: SubOpBasicMulti class implementation
//
////////////////////////////////////////////////////////////////////////////////

#define __STDC_FORMAT_MACROS
#include <inttypes.h>
#include <cstring>

#include <dglib/DgRandom.h>
#include <dglib/DgBoundedIDGG.h>
#include <dglib/DgDataField.h>
#include <dglib/DgDataList.h>

#include "SubOpBasicMulti.h"
#include "OpBasic.h"

////////////////////////////////////////////////////////////////////////////////
SubOpBasicMulti::SubOpBasicMulti (OpBasic& _op, bool _activate)
   : SubOpBasic (_op, _activate)
{ }

////////////////////////////////////////////////////////////////////////////////
DgLocationData* SubOpBasicMulti::inStrToPointLoc(const std::string& inStr) const {
    DgLocationData* loc = nullptr;
    const char* remainder = nullptr;

    if (op.inOp.inSeqNum) {
        // Parse sequence number
        dgg::util::Tokenizer tok(inStr.c_str(), op.inOp.inputDelimiter);
        unsigned long long int sNum = 0;
        if (!tok.nextULLong(sNum)) {
            if (tok.lastTokenForMsg() == "\"\"")
                ::report("inStrToPointLoc(): missing sequence number", DgBase::Fatal);
            else
                ::report("inStrToPointLoc(): invalid SEQNUM " + tok.lastTokenForMsg(), DgBase::Fatal);
            return nullptr;
        }

        // Retrieve location from sequence number
        const DgIDGGBase& inDgg = static_cast<const DgIDGGBase&>(*op.inOp.pInRF);
        DgLocation* tmpLoc = inDgg.bndRF().locFromSeqNum(sNum);
        if (!inDgg.bndRF().validLocation(*tmpLoc)) {
            delete tmpLoc;
            ::report("inStrToPointLoc(): invalid SEQNUM " + tok.lastTokenForMsg(), DgBase::Fatal);
            return nullptr;
        }
        loc = new DgLocationData(*tmpLoc);
        delete tmpLoc;

        remainder = tok.rest();
    } else {
        // Parse location directly from std::string
        loc = new DgLocationData(*op.inOp.pInRF);
        remainder = loc->fromString(inStr.c_str(), op.inOp.inputDelimiter);
        op.inOp.checkAddress(*loc, inStr);
    }

    // Skip leading whitespace in the remainder
    while (remainder && isspace(static_cast<unsigned char>(*remainder))) {
        remainder++;
    }

    // Parse remainder into a single data field
    DgDataList* data = nullptr;
    if (remainder && *remainder != '\0') {
        data = new DgDataList();
        std::string remStr(remainder);

        // Create and add data field
        DgDataFieldString* field = new DgDataFieldString("data", remStr);
        data->list().push_back(field);
    }

    // Assign the parsed data list to the location
    loc->setDataList(data);

    return loc;
} // DgLocationData* SubOpBasicMulti::inStrToPointLoc

////////////////////////////////////////////////////////////////////////////////
std::string
SubOpBasicMulti::dataToOutStr (DgDataList* data) {

   std::string str;
   if (data) {
      std::ostringstream os;
      for (auto const& field : data->list())
         os << op.outOp.outputDelimiter << field->valString();
      str = os.str();
   }

   return str;

} // std::string SubOpBasicMulti::dataToOutStr

////////////////////////////////////////////////////////////////////////////////
// override the definition in DgApSubOperation to loop over multiple grids
int
SubOpBasicMulti::execute (bool force) {

   if (!active) return 0;

   // don't do if already done
   if (state >= EXECUTED && !force) return 1;

   // this part differs from DgApSubOperation

   int result = 0;

   // process grids until lastGrid
   while (true) {

      // the first dgg and all input/output files were already created when the
      // relevant subops were executed by the main operation

      // keep track of the current random seed so it is output with the plist
      if (op.dggOp.placeRandom && op.outOp.ptsRand != 0)
         pList().setParam("randpts_seed",
           dgg::util::to_string(op.outOp.ptsRand->status()));

      // perform the metafile output if needed; all other output files have been
      // created by the outOp

      if (op.dggOp.numGrids > 1 || op.dggOp.placeRandom) {
         std::ofstream metaOutFile;
         metaOutFile.open(op.outOp.metaOutFileName.c_str());
         pList().writeMetafile(metaOutFile);
         metaOutFile.close();
      }

      // now do the operation using the current grid
      int newResult = executeOp();
      if (newResult) result = newResult;

      // quit if last grid
      if (op.dggOp.lastGrid) break;

      // create the dgg and output files for the next loop
      op.dggOp.execute(true);
      // Refresh the input reference frame for the new grid and rewind all
      // point input files before processing the next placement.
      op.inOp.execute(true);
      op.outOp.nOutputFile = 0; // needs to be in SubOpOut
      op.outOp.execute(true);
   }

   // end of differences from DgApSubOperation

   // update my state
   if (!result) {
     state = EXECUTED;
     numExecutions++;
   }

   return result;

} // SubOpBasicMulti::execute

////////////////////////////////////////////////////////////////////////////////
