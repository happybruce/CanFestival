/*
   This file is part of CanFestival, a library implementing CanOpen Stack.

   Copyright (C): Edouard TISSERANT and Francis DUPIN

   See COPYING file for copyrights details.

   This library is free software; you can redistribute it and/or
   modify it under the terms of the GNU Lesser General Public
   License as published by the Free Software Foundation; either
   version 2.1 of the License, or (at your option) any later version.

   This library is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
   Lesser General Public License for more details.

   You should have received a copy of the GNU Lesser General Public
   License along with this library; if not, write to the Free Software
   Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
   */
/*!
 ** @file   sdo.c
 ** @author Edouard TISSERANT and Francis DUPIN
 ** @date   Tue Jun  5 09:32:32 2007
 **
 ** @brief
 **
 **
 */

/* #define DEBUG_WAR_CONSOLE_ON */
/* #define DEBUG_ERR_CONSOLE_ON */


#include <stdint.h>
#include "sdo.h"
#include "applicfg.h"
#include "declaration.h"
#include "def.h"
#include "objdictdef.h"
#include "states.h"
#include "sysdep.h"
#include "canfestival.h"
#include "objaccessinternal.h"


/*Internals prototypes*/

uint8_t getSDOClientFromNodeId( CO_Data *d, uint8_t nodeId );

/*!
 ** Called by writeNetworkDict
 **
 ** @param d
 ** @param nodeId
 ** @param index
 ** @param subIndex
 ** @param count
 ** @param dataType
 ** @param data
 ** @param Callback
 ** @param endianize
 ** @param useBlockMode
 **
 ** @return
 **/
uint8_t _writeNetworkDict (CO_Data *d, uint8_t nodeId, uint16_t index,
        uint8_t subIndex, uint32_t count, uint8_t dataType, void *data, SDOCallback_t Callback, uint8_t endianize, uint8_t useBlockMode);

/*!
 ** Called by readNetworkDict
 **
 ** @param d
 ** @param nodeId
 ** @param index
 ** @param subIndex
 ** @param dataType
 ** @param Callback
 ** @param useBlockMode
 **
 ** @return
 **/
uint8_t _readNetworkDict (CO_Data *d, uint8_t nodeId, uint16_t index, uint8_t subIndex,
        uint8_t dataType, SDOCallback_t Callback, uint8_t useBlockMode);


/***************************************************************************/
/* SDO (un)packing macros */

/** Returns the command specifier (cs, ccs, scs) from the first byte of the SDO
*/
#define getSDOcs(byte) (byte >> 5)

/** Returns the number of bytes without data from the first byte of the SDO. Coded in 2 bits
*/
#define getSDOn2(byte) ((byte >> 2) & 3)

/** Returns the number of bytes without data from the first byte of the SDO. Coded in 3 bits
*/
#define getSDOn3(byte) ((byte >> 1) & 7)

/** Returns the transfer type from the first byte of the SDO
*/
#define getSDOe(byte) ((byte >> 1) & 1)

/** Returns the size indicator from the first byte of the SDO
*/
#define getSDOs(byte) (byte & 1)

/** Returns the indicator of end transmission from the first byte of the SDO
*/
#define getSDOc(byte) (byte & 1)

/** Returns the toggle from the first byte of the SDO
*/
#define getSDOt(byte) ((byte >> 4) & 1)

/** Returns the index from the bytes 1 and 2 of the SDO
*/
#define getSDOindex(byte1, byte2) (((uint16_t)byte2 << 8) | ((uint16_t)byte1))

/** Returns the subIndex from the byte 3 of the SDO
*/
#define getSDOsubIndex(byte3) (byte3)

/** Returns the subcommand in SDO block transfer
*/
#define getSDOblockSC(byte) (byte & 3)


/*!
 **
 **
 ** @param d
 ** @param id
 **/
void SDOTimeoutAlarm(CO_Data *d, uint32_t id)
{
    uint16_t offset;
    uint8_t nodeId;
    uint8_t line = (uint8_t)(id);
    /* Get the client->server cobid.*/
    offset = d->firstIndex->SDO_CLT;
    if ((offset == 0) || ((offset+d->transfers[line].CliServNbr) > d->lastIndex->SDO_CLT))
    {
        return ;
    }
    nodeId = READ_UNS8(d->objdict, offset+d->transfers[line].CliServNbr, 3);
    MSG_ERR(0x1A01, "SDO timeout. SDO response not received.", 0);
    MSG_WAR(0x2A02, "server node id : ", nodeId);
    MSG_WAR(0x2A02, "         index : ", d->transfers[line].index);
    MSG_WAR(0x2A02, "      subIndex : ", d->transfers[line].subIndex);
    /* Reset timer handler */
    d->transfers[line].timer = TIMER_NONE;
    /*Set aborted state*/
    d->transfers[line].state = SDO_ABORTED_INTERNAL;
    /* Sending a SDO abort */
    sendSDOAbort(d, d->transfers[line].whoami, d->transfers[line].CliServNbr,
            d->transfers[line].index, d->transfers[line].subIndex, SDOABT_TIMED_OUT);

    d->transfers[line].abortCode = SDOABT_TIMED_OUT;
    /* Call the user function to inform of the problem.*/
    if(d->transfers[line].Callback)
    {
        /*If ther is a callback, it is responsible to close SDO transfer (client)*/
        (*d->transfers[line].Callback)(d, nodeId);
    }

    /*Reset the line if (whoami == SDO_SERVER) or the callback did not close the line.
      Otherwise this sdo transfer would never be closed. */
    if(d->transfers[line].abortCode == SDOABT_TIMED_OUT)
    {
        resetSDOLine(d, line);
    }
}

void StopSDO_TIMER(CO_Data *d, uint8_t line)
{
    if (d)
    {
        MSG_WAR(0x3A05, "StopSDO_TIMER for line : ", line);
        d->transfers[line].timer = DelAlarm(d->transfers[line].timer);
    }
}


void StartSDO_TIMER(CO_Data *d, uint8_t line)
{
    if (d)
    {
        MSG_WAR(0x3A06, "StartSDO_TIMER for line : ", line);
        d->transfers[line].timer = SetAlarm(d, line, &SDOTimeoutAlarm, (TIMEVAL)MS_TO_TIMEVAL(SDO_TIMEOUT_MS), 0);
    }
}


void RestartSDO_TIMER(CO_Data *d, uint8_t line)
{
    if (d)
    {
        MSG_WAR(0x3A07, "restartSDO_TIMER for line : ", line);
        if(d->transfers[line].timer != TIMER_NONE)
        {
            StopSDO_TIMER(d, line);
            StartSDO_TIMER(d, line);
        }
    }
}


/*!
 ** Reset all sdo buffers
 **
 ** @param d
 **/
void resetSDO (CO_Data *d)
{
    /* transfer structure initialization */
    for (uint8_t j = 0 ; j < SDO_MAX_SIMULTANEOUS_TRANSFERS ; j++)
    {
        resetSDOLine(d, j);
    }
}


uint32_t SDOLineToObjDict (CO_Data *d, uint8_t line)
{
    uint32_t size;
    uint32_t errorCode;
    MSG_WAR(0x3A08, "Enter in SDOLineToObjDict ", line);
    /* if SDO initiated with e=0 and s=0 count is null, offset carry effective size*/
    if( d->transfers[line].count == 0)
    {
        d->transfers[line].count = d->transfers[line].offset;
    }

    size = d->transfers[line].count;

#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
    if (size > SDO_MAX_LENGTH_TRANSFER) // Use dynamic buffer, need to allocate memory
    {
        errorCode = setODentry(d, d->transfers[line].index, d->transfers[line].subIndex,
                (void *) d->transfers[line].dynamicData, &size, 1);
    }
    else // Use stack array, do not need dynamic allocation
    {
        errorCode = setODentry(d, d->transfers[line].index, d->transfers[line].subIndex,
                (void *) d->transfers[line].data, &size, 1);
    }
#else
    errorCode = setODentry(d, d->transfers[line].index, d->transfers[line].subIndex,
            (void *) d->transfers[line].data, &size, 1);
#endif

    if (errorCode != OD_SUCCESSFUL)
    {
        return errorCode;
    }

    MSG_WAR(0x3A08, "exit of SDLineToObjDict ", line);
    return 0;

}


uint32_t objDictToSDOLine(CO_Data *d, uint8_t line)
{
    uint32_t  size = SDO_MAX_LENGTH_TRANSFER;
    uint8_t  dataType;
    uint32_t errorCode;

    MSG_WAR(0x3A05, "objdict->line index : ", d->transfers[line].index);
    MSG_WAR(0x3A06, "  subIndex : ", d->transfers[line].subIndex);

#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
    /* Try to use the static buffer.                                            */
    errorCode = getODentry(d, d->transfers[line].index,
                            d->transfers[line].subIndex,
                            (void *)d->transfers[line].data,
                            &size, &dataType, 1);
    if (errorCode == SDOABT_OUT_OF_MEMORY)
    {
        /* The static buffer is too small, try again using a dynamic buffer.      *
        * 'size' now contains the real size of the requested object.             */
        if (size <= SDO_DYNAMIC_BUFFER_ALLOCATION_SIZE)
        {
            d->transfers[line].dynamicData = (uint8_t *) malloc(size * sizeof(uint8_t));
            if (d->transfers[line].dynamicData != NULL)
            {
                d->transfers[line].dynamicDataSize = size;
                errorCode = getODentry(d,
                    d->transfers[line].index,
                    d->transfers[line].subIndex,
                    (void *) d->transfers[line].dynamicData,
                    &d->transfers[line].dynamicDataSize,
                    &dataType,
                    1);
            }
        }
    }
#else
    errorCode = getODentry(d, d->transfers[line].index,
                            d->transfers[line].subIndex,
                            (void *)d->transfers[line].data,
                            &size, &dataType, 1);
#endif

    if (errorCode != OD_SUCCESSFUL)
    {
        return errorCode;
    }

    d->transfers[line].count = size;
    d->transfers[line].offset = 0;

    return 0;
}

/*!
 **
 **
 ** @param d
 ** @param line
 ** @param nbBytes
 ** @param data
 **
 ** @return
 **/
uint8_t lineToSDO (CO_Data *d, uint8_t line, uint32_t nbBytes, uint8_t *data)
{
    uint32_t i = 0;
    uint32_t offset = 0;

#ifndef SDO_DYNAMIC_BUFFER_ALLOCATION
    if ((d->transfers[line].offset + nbBytes) > SDO_MAX_LENGTH_TRANSFER)
    {
        MSG_ERR(0x1A10,"SDO Size of data too large. Exceed SDO_MAX_LENGTH_TRANSFER", nbBytes);
        return 0xFF;
    }
#endif

    if ((d->transfers[line].offset + nbBytes) > d->transfers[line].count)
    {
        MSG_ERR(0x1A11,"SDO Size of data too large. Exceed count", nbBytes);
        return 0xFF;
    }
    offset = d->transfers[line].offset;

#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
    if (d->transfers[line].count <= SDO_MAX_LENGTH_TRANSFER)
    {
        for (i = 0 ; i < nbBytes ; i++)
        {
            *(data + i) = d->transfers[line].data[offset + i];
        }
    }
    else
    {
        if (d->transfers[line].dynamicData == NULL)
        {
            MSG_ERR(0x1A11,"SDO's dynamic buffer not allocated. Line", line);
            return 0xFF;
        }
        for (i = 0 ; i < nbBytes ; i++)
        {
            *(data + i) = d->transfers[line].dynamicData[offset + i];
        }
    }
#else
    for (i = 0 ; i < nbBytes ; i++)
    {
        *(data + i) = d->transfers[line].data[offset + i];
    }
#endif

    d->transfers[line].offset = d->transfers[line].offset + nbBytes;
    return 0;
}

/*!
 **
 **
 ** @param d
 ** @param line
 ** @param nbBytes
 ** @param data
 **
 ** @return
 **/
uint8_t SDOtoLine(CO_Data *d, uint8_t line, uint32_t nbBytes, uint8_t *data)
{
    uint32_t i = 0;
    uint32_t offset = d->transfers[line].offset;

    if (d->transfers[line].dataType == domain)
    {
        if (d->onWrDomainInd)
        {
            (d->onWrDomainInd)(d, d->transfers[line].index, d->transfers[line].subIndex, offset, nbBytes, data);
        }
        else
        {
            MSG_ERR(0x1A15,"Domain func is invalid", nbBytes);
        }
    }
    else
    {
#ifndef SDO_DYNAMIC_BUFFER_ALLOCATION
        if ((offset + nbBytes) > SDO_MAX_LENGTH_TRANSFER)
        {
            MSG_ERR(0x1A15,"SDO Size of data too large. Exceed SDO_MAX_LENGTH_TRANSFER", nbBytes);
            return 0xFF;
        }
#endif


#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
        uint32_t requiredSize = offset + nbBytes;
        uint8_t* lineData = d->transfers[line].data;
        uint32_t newDynamicDataSize = 0;
        if (requiredSize > SDO_MAX_LENGTH_TRANSFER)
        {
            if (d->transfers[line].dynamicData == NULL)
            {
                newDynamicDataSize = SDO_DYNAMIC_BUFFER_ALLOCATION_SIZE;
                if (newDynamicDataSize < requiredSize)
                {
                    newDynamicDataSize = requiredSize;
                }
                d->transfers[line].dynamicData = (uint8_t*) malloc(newDynamicDataSize);
                d->transfers[line].dynamicDataSize = newDynamicDataSize;

                if (d->transfers[line].dynamicData == NULL)
                {
                    MSG_ERR(0x1A15,"SDO allocating dynamic buffer failed, size", d->transfers[line].dynamicDataSize);
                    return 0xFF;
                }
                /* Copy present data */
                memcpy(d->transfers[line].dynamicData, d->transfers[line].data, offset);
            }
            else if (requiredSize > d->transfers[line].dynamicDataSize)
            {
                uint8_t* newDynamicBuffer = NULL;

                newDynamicDataSize = d->transfers[line].dynamicDataSize+SDO_DYNAMIC_BUFFER_ALLOCATION_SIZE;
                if (newDynamicDataSize < requiredSize)
                {
                    newDynamicDataSize = requiredSize;
                }

                newDynamicBuffer = (uint8_t*) realloc(d->transfers[line].dynamicData, newDynamicDataSize);
                if (newDynamicBuffer == NULL)
                {
                    MSG_ERR(0x1A15,"SDO reallocating dynamic buffer failed, size", newDynamicDataSize);
                    return 0xFF;
                }
                d->transfers[line].dynamicData = newDynamicBuffer;
                d->transfers[line].dynamicDataSize = newDynamicDataSize;
            }
            lineData = d->transfers[line].dynamicData;
        }

        for (i = 0; i < nbBytes; i++)
        {
            lineData[offset + i] = *(data + i);
        }
#else
        for (i = 0; i < nbBytes; i++)
        {
            d->transfers[line].data[offset + i] = *(data + i);
        }
#endif
    }

    // Update offset
    d->transfers[line].offset = d->transfers[line].offset + nbBytes;
    return 0;
}

/*!
 **
 **
 ** @param d
 ** @param CliServNbr
 ** @param whoami
 ** @param index
 ** @param subIndex
 ** @param abortCode
 **
 ** @return
 **/
uint8_t failedSDO(CO_Data *d, uint8_t CliServNbr, uint8_t whoami, uint16_t index,
        uint8_t subIndex, uint32_t abortCode)
{
    uint8_t err;
    uint8_t line;
    err = getSDOLineOnUse(d, CliServNbr, whoami, &line);
    if (!err) // If a line on use have been found.
    {
        MSG_WAR(0x3A20, "FailedSDO : line found : ", line);
    }

    if ((!err) && (whoami == SDO_SERVER))
    {
        resetSDOLine( d, line );
        MSG_WAR(0x3A21, "FailedSDO : line released : ", line);
    }

    if ((!err) && (whoami == SDO_CLIENT))
    {
        StopSDO_TIMER(d, line);
        d->transfers[line].state = SDO_ABORTED_INTERNAL;
        d->transfers[line].abortCode = abortCode;
    }
    MSG_WAR(0x3A22, "Sending SDO abort ", 0);
    err = sendSDOAbort(d, whoami, CliServNbr, index, subIndex, abortCode);
    if (err)
    {
        MSG_WAR(0x3A23, "Unable to send the SDO abort", 0);
        return 0xFF;
    }
    return 0;
}

/*!
 **
 **
 ** @param d
 ** @param line
 **/
void resetSDOLine(CO_Data *d, uint8_t line)
{
    MSG_WAR(0x3A25, "reset SDO line nb : ", line);
    initSDOLine(d, line, 0, 0, 0, SDO_RESET);
    for (uint32_t i = 0; i < SDO_MAX_LENGTH_TRANSFER; i++)
    {
        d->transfers[line].data[i] = 0;
    }
    d->transfers[line].whoami = 0;
    d->transfers[line].abortCode = 0;
}

/*!
 **
 **
 ** @param d
 ** @param line
 ** @param CliServNbr
 ** @param index
 ** @param subIndex
 ** @param state
 **
 ** @return
 **/
uint8_t initSDOLine(CO_Data *d, uint8_t line, uint8_t CliServNbr, uint16_t index, uint8_t subIndex, uint8_t state)
{
    MSG_WAR(0x3A25, "init SDO line nb : ", line);
    if (line > SDO_MAX_SIMULTANEOUS_TRANSFERS)
    {
        MSG_ERR(0x3A26, "SDO line is invalid: ", line)
        return 0xFF;
    }

    if (state == SDO_DOWNLOAD_IN_PROGRESS       || state == SDO_UPLOAD_IN_PROGRESS ||
        state == SDO_BLOCK_DOWNLOAD_IN_PROGRESS || state == SDO_BLOCK_UPLOAD_IN_PROGRESS)
    {
        StartSDO_TIMER(d, line);
    }
    else
    {
        StopSDO_TIMER(d, line);
    }
    d->transfers[line].CliServNbr = CliServNbr;
    d->transfers[line].index = index;
    d->transfers[line].subIndex = subIndex;
    d->transfers[line].state = state;
    d->transfers[line].toggle = 0;
    d->transfers[line].count = 0;
    d->transfers[line].offset = 0;
    d->transfers[line].peerCRCsupport = 0;
    d->transfers[line].blksize = 0;
    d->transfers[line].ackseq = 0;
    d->transfers[line].objsize = 0;
    d->transfers[line].lastblockoffset = 0;
    d->transfers[line].seqno = 0;
    d->transfers[line].endfield = 0;
    d->transfers[line].rxstep = RXSTEP_INIT;
    {
        uint32_t errorCode;
        ODCallback_t *Callback;
        const indextable *pTable = (*d->scanIndexOD)(index, &errorCode, &Callback);
        if (errorCode != OD_SUCCESSFUL)
        {
            d->transfers[line].dataType = 0;
        }
        else
        {
            d->transfers[line].dataType = pTable->pSubindex[subIndex].bDataType;
        }
    }

    d->transfers[line].Callback = NULL;
#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
    if (d->transfers[line].dynamicData)
    {
        free(d->transfers[line].dynamicData);
    }
    d->transfers[line].dynamicData = NULL;
    d->transfers[line].dynamicDataSize = 0;
#endif //SDO_DYNAMIC_BUFFER_ALLOCATION
    return 0;
}

/*!
 **
 **
 ** @param d
 ** @param whoami
 ** @param line
 **
 ** @return
 **/
uint8_t getSDOFreeLine(CO_Data *d, uint8_t whoami, uint8_t *line)
{
    for (uint8_t i = 0; i < SDO_MAX_SIMULTANEOUS_TRANSFERS; i++)
    {
        if (d->transfers[i].state == SDO_RESET)
        {
            *line = i;
            d->transfers[i].whoami = whoami;
            return 0;
        }
    }

    MSG_ERR(0x1A25, "Too many SDO in progress. Aborted.", SDO_MAX_SIMULTANEOUS_TRANSFERS);
    return 0xFF;
}

/*!
 **
 **
 ** @param d
 ** @param CliServNbr
 ** @param whoami
 ** @param line
 **
 ** @return
 **/
uint8_t getSDOLineOnUse(CO_Data *d, uint8_t CliServNbr, uint8_t whoami, uint8_t *line)
{
    for (uint8_t i = 0; i < SDO_MAX_SIMULTANEOUS_TRANSFERS; i++)
    {
        if ( (d->transfers[i].state != SDO_RESET) &&
             (d->transfers[i].state != SDO_ABORTED_INTERNAL) &&
             (d->transfers[i].CliServNbr == CliServNbr) &&
             (d->transfers[i].whoami == whoami) )
        {
            if (line)
            {
                *line = i; // assign line value
            }
            return 0;
        }
    }
    return 0xFF;
}

/*!
 **
 **
 ** @param d
 ** @param CliServNbr
 ** @param whoami
 ** @param line
 **
 ** @return
 **/
uint8_t getSDOLineToClose(CO_Data *d, uint8_t CliServNbr, uint8_t whoami, uint8_t *line)
{
    for (uint8_t i = 0; i < SDO_MAX_SIMULTANEOUS_TRANSFERS; i++)
    {
        if ( (d->transfers[i].state != SDO_RESET) &&
             (d->transfers[i].CliServNbr == CliServNbr) &&
             (d->transfers[i].whoami == whoami) )
        {
            if (line)
            {
                *line = i;
            }
            return 0;
        }
    }
    return 0xFF;
}


/*!
 **
 **
 ** @param d
 ** @param nodeId
 ** @param whoami
 **
 ** @return
 **/
uint8_t closeSDOTransfer(CO_Data *d, uint8_t nodeId, uint8_t whoami)
{
    uint8_t err;
    uint8_t line;

    /* First let's find the corresponding SDO client in our OD  */
    uint8_t CliNbr = getSDOClientFromNodeId(d, nodeId);
    if(CliNbr >= 0xFE)
    {
        return SDO_ABORTED_INTERNAL;
    }

    err = getSDOLineToClose(d, CliNbr, whoami, &line);
    if (err)
    {
        MSG_WAR(0x2A30, "No SDO communication to close", 0);
        return 0xFF;
    }
    resetSDOLine(d, line);
    return 0;
}

/*!
 **
 **
 ** @param d
 ** @param line
 ** @param nbBytes
 **
 ** @return
 **/
uint8_t getSDOLineRestBytes(CO_Data *d, uint8_t line, uint32_t *nbBytes)
{
    /* SDO initiated with e=0 and s=0 have count set to null */
    if (d->transfers[line].count == 0)
    {
        *nbBytes = 0;
    }
    else
    {
        *nbBytes = d->transfers[line].count - d->transfers[line].offset;
    }
    return 0;
}

/*!
 **
 **
 ** @param d
 ** @param line
 ** @param nbBytes
 **
 ** @return
 **/
uint8_t setSDOLineRestBytes(CO_Data *d, uint8_t line, uint32_t nbBytes)
{
    if (d->transfers[line].dataType != domain)
    {
#ifndef SDO_DYNAMIC_BUFFER_ALLOCATION
        if (nbBytes > SDO_MAX_LENGTH_TRANSFER)
        {
            MSG_ERR(0x1A35,"SDO Size of data too large. Exceed SDO_MAX_LENGTH_TRANSFER", nbBytes);
            return 0xFF;
        }
#endif
    }

    d->transfers[line].count = nbBytes;
    return 0;
}

/*!
 **
 **
 ** @param d
 ** @param whoami
 ** @param CliServNbr
 ** @param pData
 **
 ** @return
 **/
uint8_t sendSDO(CO_Data *d, uint8_t whoami, uint8_t CliServNbr, uint8_t *pData)
{
    uint16_t offset = 0;
    Message m;

    MSG_WAR(0x3A38, "sendSDO",0);
    if( !((d->nodeState == Operational) ||  (d->nodeState == Pre_operational )))
    {
        MSG_WAR(0x2A39, "unable to send the SDO (not in op or pre-op mode", d->nodeState);
        return 0xFF;
    }

    /*get the server->client cobid*/
    if (whoami == SDO_SERVER)
    {
        offset = d->firstIndex->SDO_SVR;
        if ((offset == 0) || ((offset+CliServNbr) > d->lastIndex->SDO_SVR))
        {
            MSG_ERR(0x1A42, "SendSDO : SDO server not found", 0);
            return 0xFF;
        }
        m.cob_id = UNS16_LE( (uint16_t) READ_UNS32(d->objdict, offset+CliServNbr, 2) );
        MSG_WAR(0x3A41, "I am server Tx cobId : ", m.cob_id);
    }
    else /*case client*/
    {
        /* Get the client->server cobid.*/
        offset = d->firstIndex->SDO_CLT;
        if ((offset == 0) || ((offset+CliServNbr) > d->lastIndex->SDO_CLT))
        {
            MSG_ERR(0x1A42, "SendSDO : SDO client not found", 0);
            return 0xFF;
        }
        m.cob_id = UNS16_LE( (uint16_t) READ_UNS32(d->objdict, offset+CliServNbr, 1) );
        MSG_WAR(0x3A41, "I am client Tx cobId : ", m.cob_id);
    }
    /* message copy for sending */
    m.rtr = NOT_A_REQUEST;
    /* the length of SDO must be 8 */
    m.len = 8;
    for (uint8_t i = 0 ; i < 8 ; i++)
    {
        m.data[i] = pData[i];
    }
    return canSend(d->canHandle, &m);
}

/*!
 **
 **
 ** @param d
 ** @param whoami
 ** @param CliServNbr
 ** @param index
 ** @param subIndex
 ** @param abortCode
 **
 ** @return
 **/
uint8_t sendSDOAbort(CO_Data *d, uint8_t whoami, uint8_t CliServNbr, uint16_t index, uint8_t subIndex, uint32_t abortCode)
{
    uint8_t data[8];
    uint8_t ret;

    MSG_WAR(0x2A50,"Sending SDO abort ", abortCode);
    data[0] = 0x80;
    /* Index */
    data[1] = (uint8_t)(index & 0xFF); /* LSB */
    data[2] = (uint8_t)((index >> 8) & 0xFF); /* MSB */
    /* Subindex */
    data[3] = subIndex;
    /* Data */
    data[4] = (uint8_t)(abortCode & 0xFF);
    data[5] = (uint8_t)((abortCode >> 8) & 0xFF);
    data[6] = (uint8_t)((abortCode >> 16) & 0xFF);
    data[7] = (uint8_t)((abortCode >> 24) & 0xFF);
    ret = sendSDO(d, whoami, CliServNbr, data);

    return ret;
}


static uint8_t getWhoAmI(CO_Data *d, uint32_t msgCobId, uint8_t *CliServNbrPtr, uint8_t *nodeIdPtr)
{
    uint8_t whoami = SDO_UNKNOWN;
    uint16_t currentIndex = d->firstIndex->SDO_SVR;
    uint16_t lastIndex = d->lastIndex->SDO_SVR;

    // Search SDO server firstly
    if(currentIndex)
    {
        while (currentIndex <= lastIndex)
        {
            uint16_t numSRV = currentIndex - d->firstIndex->SDO_SVR;
            if (d->objdict[currentIndex].bSubCount <= 1)
            {
                MSG_ERR(0x1A61, "Subindex 1 not found at index ", 0x1200 + numSRV);
                return 0xFF;
            }

            // Looking for the cobid received.
            if (READ_UNS32(d->objdict, currentIndex, 1) == msgCobId)
            {
                whoami = SDO_SERVER;
                MSG_WAR(0x3A62, "proceedSDO. I am server. index : ", 0x1200 + numSRV);
                // Defining Server number = index minus 0x1200 where the cobid received is defined.
                *CliServNbrPtr = numSRV;
                break;
            }

            currentIndex++;
        }
    }

    // Search SDO client if do not find cobid in SDO servers
    if (whoami == SDO_UNKNOWN)
    {
        // Am-I client ?
        currentIndex = d->firstIndex->SDO_CLT;
        lastIndex = d->lastIndex->SDO_CLT;
        if(currentIndex)
        {
            while (currentIndex <= lastIndex)
            {
                uint16_t numCLT = currentIndex - d->firstIndex->SDO_CLT;
                if (d->objdict[currentIndex].bSubCount <= 3)
                {
                    MSG_ERR(0x1A63, "Subindex 3 not found at index ", 0x1280 + numCLT);
                    return 0xFF;
                }

                // Looking for the cobid received.
                if (READ_UNS32(d->objdict, currentIndex, 2) == msgCobId)
                {
                    whoami = SDO_CLIENT;
                    MSG_WAR(0x3A64, "proceedSDO. I am client index : ", 0x1280 + numCLT);
                    // Defining Client number = index minus 0x1280 where the cobid received is defined.
                    *CliServNbrPtr = numCLT;
                    // Reading the server node ID, if client it is mandatory in the OD
                    *nodeIdPtr = READ_UNS8(d->objdict, currentIndex, 3);
                    break;
                }

                currentIndex++;
            }
        }
    }

    return whoami;
}



static uint8_t serverInitDomainDownload(CO_Data *d, uint8_t line, uint8_t CliServNbr, uint8_t *data_field)
{
    uint16_t index = (uint16_t)getSDOindex(data_field[1], data_field[2]);
    uint8_t subIndex = getSDOsubIndex(data_field[3]);
    MSG_WAR(0x3A79, "Received SDO Initiate Download (to store data) defined at index 0x1200 + ", CliServNbr);
    MSG_WAR(0x3A80, "Writing at index : ", index);
    MSG_WAR(0x3A80, "Writing at subIndex : ", subIndex);

    // Check if a SDO transfer has already been initiated
    if (line < SDO_MAX_SIMULTANEOUS_TRANSFERS)
    {
        MSG_ERR(0x1A81, "SDO error : Transmission already started.", 0);
        failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_LOCAL_CTRL_ERROR);
        return 0xFF;
    }

    // No line on use. Great !  Try to open a new line.
    uint8_t ret = getSDOFreeLine(d, SDO_SERVER, &line);
    if (ret)
    {
        MSG_ERR(0x1A82, "SDO error : No line free, too many SDO in progress. Aborted.", 0);
        failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_LOCAL_CTRL_ERROR);
        return 0xFF;
    }

    initSDOLine(d, line, CliServNbr, index, subIndex, SDO_DOWNLOAD_IN_PROGRESS);

    if (getSDOe(data_field[0])) // If SDO expedited, only need trans one time
    {
        /* nb of data to be downloaded */
        uint32_t nbBytes = 4 - getSDOn2(data_field[0]);
        /* Storing the data in the line structure. */
        d->transfers[line].count = nbBytes;
        ret = SDOtoLine(d, line, nbBytes, data_field+4);
        if (ret)
        {
            failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_GENERAL_ERROR);
            return 0xFF;
        }

        /* SDO expedited -> transfer finished. Data can be stored in the dictionary. */
        /*The line will be reseted when it is downloading in the dictionary. */
        MSG_WAR(0x3A83, "SDO Initiate Download is an expedited transfer. Finished. ", 0);
        /* Transfering line data to object dictionary. */
        /* error code while reading or writing in the local object dictionary. */
        uint32_t errorCode = SDOLineToObjDict(d, line);
        if (errorCode)
        {
            MSG_ERR(0x1A84, "SDO error : Unable to copy the data in the object dictionary", 0);
            failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, errorCode);
            return 0xFF;
        }
        /* Release of the line. */
        resetSDOLine(d, line);
    }
    else // It is not an expedited transfer, need trans multi times
    {
        if (getSDOs(data_field[0]))
        {
            uint32_t nbBytes = (data_field[4]) + ((uint32_t)(data_field[5])<<8) + ((uint32_t)(data_field[6])<<16) + ((uint32_t)(data_field[7])<<24);
            ret = setSDOLineRestBytes(d, line, nbBytes);
            if (ret)
            {
                failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_GENERAL_ERROR);
                return 0xFF;
            }
        }
    }

    // Sending a SDO, cs=3
    uint8_t resp_data[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    resp_data[0] = 3 << 5;
    resp_data[1] = (uint8_t)(index & 0xFF);        /* LSB */
    resp_data[2] = (uint8_t)((index >> 8) & 0xFF); /* MSB */
    resp_data[3] = subIndex;
    for (uint8_t i = 4 ; i < 8 ; i++)
        resp_data[i] = 0;
    sendSDO(d, SDO_SERVER, CliServNbr, resp_data);

    return 0;
}

static uint8_t serverDownloadDomainSegment(CO_Data *d, uint8_t line, uint8_t CliServNbr, uint8_t *data_field)
{
    /* Receiving a download segment data : a SDO transfer should have already been initiated. */
    if ( (line >= SDO_MAX_SIMULTANEOUS_TRANSFERS) ||
         (d->transfers[line].state != SDO_DOWNLOAD_IN_PROGRESS) )
    {
        MSG_ERR(0x1A70, "SDO error : Received download segment for unstarted trans. index 0x1200 + ",
                CliServNbr);
        failedSDO(d, CliServNbr, SDO_SERVER, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
        return 0xFF;
    }

    /* Reset the wathdog */
    RestartSDO_TIMER(d, line);
    MSG_WAR(0x3A71, "Received SDO download segment defined at index 0x1200 + ", CliServNbr);
    uint16_t index = d->transfers[line].index;
    uint8_t subIndex = d->transfers[line].subIndex;
    /* Check Toggle bit. */
    if (d->transfers[line].toggle != getSDOt(data_field[0]))
    {
        MSG_ERR(0x1A72, "SDO error : Toggle error : ", getSDOt(data_field[0]));
        failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_TOGGLE_NOT_ALTERNED);
        return 0xFF;
    }
    /* Nb of data to be downloaded */
    uint32_t nbBytes = 7 - getSDOn3(data_field[0]);
    /* Store the data in the transfer structure. */
    uint8_t ret = SDOtoLine(d, line, nbBytes, data_field + 1);
    if (ret)
    {
        failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_GENERAL_ERROR);
        return 0xFF;
    }

    /* Sending the SDO response, CS = 1 */
    uint8_t resp_data[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    resp_data[0] = (uint8_t)((1 << 5) | (d->transfers[line].toggle << 4));
    for (uint8_t i = 1; i < 8; i++)
    {
        resp_data[i] = 0;
    }

    MSG_WAR(0x3A73, "SDO. Send response to download request defined at index 0x1200 + ", CliServNbr);
    sendSDO(d, SDO_SERVER, CliServNbr, resp_data);

    /* Inverting the toggle for the next segment. */
    d->transfers[line].toggle = (uint8_t)(! (d->transfers[line].toggle & 1));

    /* If it was the last segment, */
    if (getSDOc(data_field[0]))
    {
        if (d->transfers[line].dataType != domain)
        {
            /* Transfering line data to object dictionary. */
            /* The code does not use the "d" of initiate frame. So it is safe if e=s=0 */
            /* error code while reading or writing in the local object dictionary. */
            uint32_t errorCode = SDOLineToObjDict(d, line);
            if (errorCode)
            {
                MSG_ERR(0x1A54, "SDO error : Unable to copy the data in the object dictionary", 0);
                failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, errorCode);
                return 0xFF;
            }
        }

        /* Release of the line */
        resetSDOLine(d, line);
        MSG_WAR(0x3A74, "SDO. End of download defined at index 0x1200 + ", CliServNbr);
    }

    return 0;
}


static uint8_t serverInitDomainUpload(CO_Data *d, uint8_t line, uint8_t CliServNbr, uint8_t *data_field)
{
    uint16_t index = (uint16_t)getSDOindex(data_field[1], data_field[2]);
    uint8_t subIndex = getSDOsubIndex(data_field[3]);
    MSG_WAR(0x3A89, "Received SDO Initiate upload (to send data) defined at index 0x1200 + ", CliServNbr);
    MSG_WAR(0x3A90, "Reading at index : ", index);
    MSG_WAR(0x3A91, "Reading at subIndex : ", subIndex);

    // Check if a SDO transfer has already yet initiated
    if (line < SDO_MAX_SIMULTANEOUS_TRANSFERS)
    {
        MSG_ERR(0x1A92, "SDO error : Transmission already started at line : ", line);
        MSG_WAR(0x3A93, "Server Nbr = ", CliServNbr);
        failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_LOCAL_CTRL_ERROR);
        return 0xFF;
    }

    /* No line on use. Great !*/
    /* Try to open a new line.*/
    uint8_t ret = getSDOFreeLine(d, SDO_SERVER, &line);
    if (ret)
    {
        MSG_ERR(0x1A71, "SDO error : No line free, too many SDO in progress. Aborted.", 0);
        failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_LOCAL_CTRL_ERROR);
        return 0xFF;
    }
    initSDOLine(d, line, CliServNbr, index, subIndex, SDO_UPLOAD_IN_PROGRESS);
    /* Transfer data from dictionary to the line structure. */
    /* error code while reading or writing in the local object dictionary. */
    uint32_t errorCode = objDictToSDOLine(d, line);
    if (errorCode)
    {
        MSG_ERR(0x1A94, "SDO error : Unable to copy the data from object dictionary. Err code : ",
                errorCode);
        failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, errorCode);
        return 0xFF;
    }
    /* Preparing the response.*/
    uint8_t resp_data[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    uint32_t nbBytes = 0;
    getSDOLineRestBytes(d, line, &nbBytes);  /* Nb bytes to transfer ? */
    if (nbBytes > 4)
    {
        /* normal transfer. (segmented). */
        /* code to send the initiate upload response. (cs = 2) */
        resp_data[0] = (uint8_t)((2 << 5) | 1);
        resp_data[1] = (uint8_t)(index & 0xFF);        /* LSB */
        resp_data[2] = (uint8_t)((index >> 8) & 0xFF); /* MSB */
        resp_data[3] = subIndex;
        resp_data[4] = (uint8_t) nbBytes;
        resp_data[5] = (uint8_t) (nbBytes >> 8);
        resp_data[6] = (uint8_t) (nbBytes >> 16);
        resp_data[7] = (uint8_t) (nbBytes >> 24);
            MSG_WAR(0x3A95, "SDO. Sending normal upload initiate response defined at index 0x1200 + ", nodeId);
        sendSDO(d, SDO_SERVER, CliServNbr, resp_data);
    }
    else
    {
        /* Expedited upload. (cs = 2 ; e = 1) */
        resp_data[0] = (uint8_t)((2 << 5) | ((4 - nbBytes) << 2) | 3);
        resp_data[1] = (uint8_t)(index & 0xFF);        /* LSB */
        resp_data[2] = (uint8_t)((index >> 8) & 0xFF); /* MSB */
        resp_data[3] = subIndex;
        ret = lineToSDO(d, line, nbBytes, resp_data + 4);
        if (ret)
        {
            failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_GENERAL_ERROR);
            return 0xFF;
        }

        for (uint8_t i = 4 + nbBytes ; i < 8 ; i++)
            resp_data[i] = 0;
        MSG_WAR(0x3A96, "SDO. Sending expedited upload initiate response defined at index 0x1200 + ",
                CliServNbr);
        sendSDO(d, SDO_SERVER, CliServNbr, resp_data);
        // Release the line.
        resetSDOLine(d, line);
    }

    return 0;
}

static uint8_t serverUploadDomainSegment(CO_Data *d, uint8_t line, uint8_t CliServNbr, uint8_t *data_field)
{
    if ( (line >= SDO_MAX_SIMULTANEOUS_TRANSFERS) ||
         (d->transfers[line].state != SDO_UPLOAD_IN_PROGRESS))
    {
        MSG_ERR(0x1AA0, "SDO error : Received upload segment for unstarted trans. index 0x1200 + ", CliServNbr);
        failedSDO(d, CliServNbr, SDO_SERVER, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
        return 0xFF;
    }

    // Reset the wathdog
    RestartSDO_TIMER(d, line);
    MSG_WAR(0x3AA1, "Received SDO upload segment defined at index 0x1200 + ", CliServNbr);
    uint16_t index = d->transfers[line].index;
    uint8_t subIndex = d->transfers[line].subIndex;

    // Toggle test
    if (d->transfers[line].toggle != getSDOt(data_field[0]))
    {
        MSG_ERR(0x1AA2, "SDO error : Toggle error : ", getSDOt(data_field[0]));
        failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_TOGGLE_NOT_ALTERNED);
        return 0xFF;
    }

    /* Uploading next segment. We need to know if it will be the last one. */
    uint8_t resp_data[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    uint32_t nbBytes = 0;
    getSDOLineRestBytes(d, line, &nbBytes);
    if (nbBytes > 7)
    {
        /* The segment to transfer is not the last one.*/
        /* code to send the next segment. (cs = 0; c = 0) */
        resp_data[0] = (uint8_t)(d->transfers[line].toggle << 4);
        uint8_t ret = lineToSDO(d, line, 7, resp_data + 1);
        if (ret)
        {
            failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_GENERAL_ERROR);
            return 0xFF;
        }
        /* Inverting the toggle for the next tranfert. */
        d->transfers[line].toggle = (uint8_t)(! (d->transfers[line].toggle & 1));
        MSG_WAR(0x3AA3, "SDO. Sending upload segment defined at index 0x1200 + ", CliServNbr);
        sendSDO(d, SDO_SERVER, CliServNbr, resp_data);
    }
    else
    {
        /* Last segment. */
        /* code to send the last segment. (cs = 0; c = 1) */
        resp_data[0] = (uint8_t)((d->transfers[line].toggle << 4) | ((7 - nbBytes) << 1) | 1);
        uint8_t ret = lineToSDO(d, line, nbBytes, resp_data + 1);
        if (ret)
        {
            failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_GENERAL_ERROR);
            return 0xFF;
        }
        for (uint8_t i = nbBytes + 1 ; i < 8 ; i++)
            resp_data[i] = 0;
        MSG_WAR(0x3AA4, "SDO. Sending last upload segment defined at index 0x1200 + ", CliServNbr);
        sendSDO(d, SDO_SERVER, CliServNbr, resp_data);
        // Release the line
        resetSDOLine(d, line);
    }

    return 0;
}


static uint8_t serverBlockUpload(CO_Data *d, uint8_t line, uint8_t CliServNbr, uint8_t *data_field)
{
    uint8_t data[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    uint8_t SubCommand = getSDOblockSC(data_field[0]);
    if (SubCommand == SDO_BCS_INITIATE_UPLOAD_REQUEST)
    {
        uint16_t index = (uint16_t)getSDOindex(data_field[1], data_field[2]);
        uint8_t subIndex = getSDOsubIndex(data_field[3]);
        MSG_WAR(0x3AB2, "Received SDO Initiate block upload defined at index 0x1200 + ",
            CliServNbr);
        MSG_WAR(0x3AB3, "Reading at index : ", index);
        MSG_WAR(0x3AB4, "Reading at subIndex : ", subIndex);

        // Check if a SDO transfer have already been initiated
        if (line < SDO_MAX_SIMULTANEOUS_TRANSFERS)
        {
            MSG_ERR(0x1A93, "SDO error : Transmission yet started at line : ", line);
            MSG_WAR(0x3AB5, "Server Nbr = ", CliServNbr);
            failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_LOCAL_CTRL_ERROR);
            return 0xFF;
        }

        // Check block size
        if(data_field[4] > 127)
        {
            MSG_ERR(0x1A96, "SDO error : invalid block size", 0);
            failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_INVALID_BLOCK_SIZE);
            return 0xFF;
        }

        // No line on use. Great ! Try to open a new line.
        uint8_t ret = getSDOFreeLine(d, SDO_SERVER, &line);
        if (ret)
        {
            MSG_ERR(0x1A73, "SDO error : No line free, too many SDO in progress. Aborted.", 0);
            failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_LOCAL_CTRL_ERROR);
            return 0xFF;
        }
        initSDOLine(d, line, CliServNbr, index, subIndex, SDO_BLOCK_UPLOAD_IN_PROGRESS);
        d->transfers[line].peerCRCsupport = (uint8_t)(((data_field[0])>>2) & 1);
        d->transfers[line].blksize = data_field[4];
        /* Transfer data from dictionary to the line structure. */
        /* error code while reading or writing in the local object dictionary. */
        uint32_t errorCode = objDictToSDOLine(d, line);
        if (errorCode)
        {
            MSG_ERR(0x1A95, "SDO error : Unable to copy the data from object dictionary. Err code : ",
                errorCode);
            failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, errorCode);
            return 0xFF;
        }
        // Preparing the response.
        uint32_t nbBytes = 0;
        getSDOLineRestBytes(d, line, &nbBytes);    /* get Nb bytes to transfer */
        d->transfers[line].objsize = nbBytes;
        data[0] = (6 << 5) | (1 << 1) | SDO_BSS_INITIATE_UPLOAD_RESPONSE;
        data[1] = (uint8_t)(index & 0xFF);        /* LSB */
        data[2] = (uint8_t)((index >> 8) & 0xFF); /* MSB */
        data[3] = subIndex;
        data[4] = (uint8_t) nbBytes;
        data[5] = (uint8_t) (nbBytes >> 8);
        data[6] = (uint8_t) (nbBytes >> 16);
        data[7] = (uint8_t) (nbBytes >> 24);
        MSG_WAR(0x3A9A, "SDO. Sending normal block upload initiate response defined at index 0x1200 + ", nodeId);
        sendSDO(d, SDO_SERVER, CliServNbr, data);
    }
    else if (SubCommand == SDO_BCS_END_UPLOAD_REQUEST)
    {
        MSG_WAR(0x3AA2, "Received SDO block END upload request defined at index 0x1200 + ", CliServNbr);
        // A SDO transfer should have already been initiated.
        if ( (line >= SDO_MAX_SIMULTANEOUS_TRANSFERS) ||
             (d->transfers[line].state != SDO_BLOCK_UPLOAD_IN_PROGRESS) )
        {
            MSG_ERR(0x1AA1, "SDO error : Received block upload request for unstarted trans. index 0x1200 + ",
                    CliServNbr);
            failedSDO(d, CliServNbr, SDO_SERVER, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
            return 0xFF;
        }
        // Release the line
        resetSDOLine(d, line);
    }
    else if ((SubCommand == SDO_BCS_UPLOAD_RESPONSE) || (SubCommand == SDO_BCS_START_UPLOAD))
    {
        // A SDO transfer should have already been initiated.
        if ( (line >= SDO_MAX_SIMULTANEOUS_TRANSFERS) ||
             (d->transfers[line].state != SDO_BLOCK_UPLOAD_IN_PROGRESS) )
        {
            MSG_ERR(0x1AA1, "SDO error : Received block upload response for unstarted trans. index 0x1200 + ",
                    CliServNbr);
            failedSDO(d, CliServNbr, SDO_SERVER, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
            return 0xFF;
        }
        // Reset the wathdog
        RestartSDO_TIMER(d, line);
        // Uploading first or next block
        uint16_t index = d->transfers[line].index;
        uint8_t subIndex = d->transfers[line].subIndex;
        if (SubCommand == SDO_BCS_UPLOAD_RESPONSE)
        {
            MSG_WAR(0x3AA2, "Received SDO block upload response defined at index 0x1200 + ", CliServNbr);
            d->transfers[line].blksize = data_field[2];
            // Sequence number of last segment that was received successfully
            uint8_t AckSeq = (data_field[1]) & 0x7f;
            uint32_t nbBytes = 0;
            getSDOLineRestBytes(d, line, &nbBytes);
            // If everything have been sent and aknowledged we send a block end upload
            if((nbBytes == 0) && (AckSeq == d->transfers[line].seqno))
            {
                data[0] = (uint8_t)((6 << 5) | ((d->transfers[line].endfield) << 2) | SDO_BSS_END_UPLOAD_RESPONSE);
                for (uint8_t i = 1; i < 8; i++)
                    data[i] = 0;
                MSG_WAR(0x3AA5, "SDO. Sending block END upload response defined at index 0x1200 + ", CliServNbr);
                sendSDO(d, SDO_SERVER, CliServNbr, data);
                return 0;
            }
            else
            {
                d->transfers[line].offset = d->transfers[line].lastblockoffset + (7 * AckSeq);
            }

            if(d->transfers[line].offset > d->transfers[line].count) /* Bad AckSeq reveived (too high) */
            {
                MSG_ERR(0x1AA1, "SDO error : Received upload response with bad ackseq index 0x1200 + ",
                    CliServNbr);
                failedSDO(d, CliServNbr, SDO_SERVER, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
                return 0xFF;
            }
        }
        else
        {
            MSG_WAR(0x3AA2, "Received SDO block START upload defined at index 0x1200 + ", CliServNbr);
        }

        d->transfers[line].lastblockoffset = d->transfers[line].offset;
        for(uint8_t SeqNo = 1; SeqNo <= d->transfers[line].blksize; SeqNo++)
        {
            d->transfers[line].seqno = SeqNo;
            uint32_t nbBytes = 0;
            getSDOLineRestBytes(d, line, &nbBytes);
            if (nbBytes > 7)
            {
                // The segment to transfer is not the last one
                data[0] = SeqNo;
                uint8_t ret = lineToSDO(d, line, 7, data + 1);
                if (ret)
                {
                    failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_GENERAL_ERROR);
                    return 0xFF;
                }
                MSG_WAR(0x3AA5, "SDO. Sending upload segment defined at index 0x1200 + ", CliServNbr);
                sendSDO(d, SDO_SERVER, CliServNbr, data);
            }
            else
            {
                // Last segment is in this block
                data[0] = 0x80 | SeqNo;
                uint8_t ret = lineToSDO(d, line, nbBytes, data + 1);
                if (ret)
                {
                    failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_GENERAL_ERROR);
                    return 0xFF;
                }
                for (uint8_t i = nbBytes + 1; i < 8; i++)
                    data[i] = 0;
                MSG_WAR(0x3AA5, "SDO. Sending last upload segment defined at index 0x1200 + ", CliServNbr);
                sendSDO(d, SDO_SERVER, CliServNbr, data);
                d->transfers[line].endfield = (uint8_t) (7 - nbBytes);
                break;
            }
        }
    }

    return 0;
}


static uint8_t serverBlockDownload(CO_Data *d, uint8_t line, uint8_t CliServNbr, uint8_t *data_field, uint8_t nodeId)
{
    uint8_t data[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    if (line >= SDO_MAX_SIMULTANEOUS_TRANSFERS)
    {
        // Nothing already started, no SDO trans initiated
        uint8_t SubCommand = (data_field[0]) & 1;
        if (SubCommand != SDO_BCS_INITIATE_DOWNLOAD_REQUEST)
        {
            MSG_ERR(0x1AAC, "SDO error block download : Received wrong subcommand from node id", nodeId);
            failedSDO(d, CliServNbr, SDO_SERVER, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
            return 0xFF;
        }
        uint16_t index = getSDOindex(data_field[1], data_field[2]);
        uint8_t subIndex = getSDOsubIndex(data_field[3]);
        MSG_WAR(0x3A9B, "Received SDO block download initiate defined at index 0x1200 + ", CliServNbr);
        MSG_WAR(0x3A9B, "Writing at index : ", index);
        MSG_WAR(0x3A9B, "Writing at subIndex : ", subIndex);
        /* Try to open a new line. */
        uint8_t ret = getSDOFreeLine( d, SDO_SERVER, &line );
        if (ret)
        {
            MSG_ERR(0x1A89, "SDO error : No line free, too many SDO in progress. Aborted.", 0);
            failedSDO(d, CliServNbr, SDO_SERVER, index, subIndex, SDOABT_LOCAL_CTRL_ERROR);
            return 0xFF;
        }
        initSDOLine(d, line, CliServNbr, index, subIndex, SDO_BLOCK_DOWNLOAD_IN_PROGRESS);
        d->transfers[line].rxstep = RXSTEP_STARTED;
        d->transfers[line].peerCRCsupport = (uint8_t)(((data_field[0])>>2) & 1);
        if (data_field[0] & 2)    /* if data set size is indicated */
            d->transfers[line].objsize = (uint32_t)data_field[4] + (uint32_t)data_field[5]*256 + (uint32_t)data_field[6]*256*256 + (uint32_t)data_field[7]*256*256*256;
        data[0] = (5 << 5) | SDO_BSS_INITIATE_DOWNLOAD_RESPONSE;
        data[1] = (uint8_t) index;        /* LSB */
        data[2] = (uint8_t) (index >> 8); /* MSB */
        data[3] = subIndex;
        data[4] = SDO_BLOCK_SIZE;
        data[5] = data[6] = data[7] = 0;
        MSG_WAR(0x3AAD, "SDO. Sending block download initiate response - index 0x1200 + ", CliServNbr);
        sendSDO(d, SDO_SERVER, CliServNbr, data);
    }
    else if (d->transfers[line].rxstep == RXSTEP_STARTED)
    {
        MSG_WAR(0x3A9B, "Received SDO block download data segment - index 0x1200 + ", CliServNbr);
        RestartSDO_TIMER(d, line);
        uint8_t SeqNo = data_field[0] & 0x7F;
        if (data_field[0] & 0x80) /* Last segment ? */
        {
            if(SeqNo == (d->transfers[line].seqno + 1))
            {
                d->transfers[line].rxstep = RXSTEP_END;
                d->transfers[line].seqno = SeqNo;
                /* Store the data temporary because we don't know yet how many bytes do not contain data */
                memcpy(d->transfers[line].tmpData, data_field, 8);
            }
            data[0] = (5 << 5) | SDO_BSS_DOWNLOAD_RESPONSE;
            data[1] = d->transfers[line].seqno;
            data[2] = SDO_BLOCK_SIZE;
            data[3] = data[4] = data[5] = data[6] = data[7] = 0;
            MSG_WAR(0x3AAE, "SDO. Sending block download response - index 0x1200 + ", CliServNbr);
            sendSDO(d, SDO_SERVER, CliServNbr, data);
            d->transfers[line].seqno = 0;
        }
        else
        {
            if (SeqNo == (d->transfers[line].seqno + 1))
            {
                d->transfers[line].seqno = SeqNo;
                /* Store the data in the transfer structure. */
                uint8_t ret = SDOtoLine(d, line, 7, data_field + 1);
                if (ret)
                {
                    failedSDO(d, CliServNbr, SDO_SERVER, d->transfers[line].index,  d->transfers[line].subIndex, SDOABT_GENERAL_ERROR);
                    return 0xFF;
                }
            }

            if (SeqNo == SDO_BLOCK_SIZE)
            {
                data[0] = (5 << 5) | SDO_BSS_DOWNLOAD_RESPONSE;
                data[1] = d->transfers[line].seqno;
                data[2] = SDO_BLOCK_SIZE;
                data[3] = data[4] = data[5] = data[6] = data[7] = 0;
                MSG_WAR(0x3AAE, "SDO. Sending block download response - index 0x1200 + ", CliServNbr);
                sendSDO(d, SDO_SERVER, CliServNbr, data);
                d->transfers[line].seqno = 0;
            }
        }
    }
    else if (d->transfers[line].rxstep == RXSTEP_END) /* endphase */
    {
        MSG_WAR(0x3A9B, "Received SDO block download end request - index 0x1200 + ", CliServNbr);
        /* here store remaining bytes in tmpData to line, check size and confirm or abort */
        if ((data_field[0] & 1) != SDO_BCS_END_DOWNLOAD_REQUEST)
        {
            MSG_ERR(0x1AAD, "SDO error block download : Received wrong subcommand - index 0x1200 + ", CliServNbr);
            failedSDO(d, CliServNbr, SDO_SERVER, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
            return 0xFF;
        }

        RestartSDO_TIMER(d, line);
        /* Number of bytes that do not contain data in last segment of block transfer */
        uint8_t NbBytesNoData = (uint8_t)((data_field[0]>>2) & 0x07);
        /* Store the data in the transfer structure. */
        uint8_t ret = SDOtoLine(d, line, 7-NbBytesNoData, d->transfers[line].tmpData + 1);
        if (ret)
        {
            failedSDO(d, CliServNbr, SDO_SERVER, d->transfers[line].index,  d->transfers[line].subIndex, SDOABT_GENERAL_ERROR);
            return 0xFF;
        }

        if(d->transfers[line].objsize) /* If size was indicated in the initiate request */
        {
            if (d->transfers[line].objsize != d->transfers[line].offset)
            {
                MSG_ERR(0x1AAE, "SDO error block download : sizes do not match - index 0x1200 + ", CliServNbr);
                failedSDO(d, CliServNbr, SDO_SERVER, d->transfers[line].index, d->transfers[line].subIndex, SDOABT_LOCAL_CTRL_ERROR);
                return 0xFF;
            }
        }

        data[0] = (5 << 5) | SDO_BSS_END_DOWNLOAD_RESPONSE;
        for (uint8_t i = 1; i < 8; i++)
            data[i] = 0;
        MSG_WAR(0x3AAF, "SDO. Sending block download end response - index 0x1200 + ", CliServNbr);
        sendSDO(d, SDO_SERVER, CliServNbr, data);

        if (d->transfers[line].dataType != domain)
        {
            /* Transfering line data to object dictionary. */
            /* error code while reading or writing in the local object dictionary. */
            uint32_t errorCode = SDOLineToObjDict(d, line);
            if (errorCode)
            {
                MSG_ERR(0x1AAF, "SDO error : Unable to copy the data in the object dictionary", 0);
                failedSDO(d, CliServNbr, SDO_SERVER, d->transfers[line].index, d->transfers[line].subIndex, errorCode);
                return 0xFF;
            }
        }

        /* Release of the line */
        resetSDOLine(d, line);
        MSG_WAR(0x3AAF, "SDO. End of block download defined at index 0x1200 + ", CliServNbr);
    }

    return 0;
}


static uint8_t clientUploadDomainSegment(CO_Data *d, uint8_t line, uint8_t CliServNbr, uint8_t *data_field, uint8_t nodeId)
{
    if ( (line >= SDO_MAX_SIMULTANEOUS_TRANSFERS) ||
         (d->transfers[line].state != SDO_UPLOAD_IN_PROGRESS) )
    {
        MSG_ERR(0x1A75, "SDO error : Received segment response for unknown trans. from nodeId", nodeId);
        failedSDO(d, CliServNbr, SDO_CLIENT, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
        return 0xFF;
    }

    // Reset the wathdog
    RestartSDO_TIMER(d, line);
    uint16_t index = d->transfers[line].index;
    uint8_t subIndex = d->transfers[line].subIndex;
    // test of the toggle
    if (d->transfers[line].toggle != getSDOt(data_field[0]))
    {
        MSG_ERR(0x1A76, "SDO error : Received segment response Toggle error. from nodeId", nodeId);
        failedSDO(d, CliServNbr, SDO_CLIENT, index, subIndex, SDOABT_TOGGLE_NOT_ALTERNED);
        return 0xFF;
    }

    // nb of data to be uploaded
    uint32_t nbBytes = 7 - getSDOn3(data_field[0]);
    // Storing the data in the line structure.
    uint8_t ret = SDOtoLine(d, line, nbBytes, data_field + 1);
    if (ret)
    {
        failedSDO(d, CliServNbr, SDO_CLIENT, index, subIndex, SDOABT_GENERAL_ERROR);
        return 0xFF;
    }

    // Inverting the toggle for the next segment.
    d->transfers[line].toggle = (uint8_t)(! (d->transfers[line].toggle & 1));
    // If it was the last segment
    if (getSDOc(data_field[0]))
    {
        /* Put in state finished */
        /* The code is safe for the case e=s=0 in initiate frame. */
        StopSDO_TIMER(d, line);
        d->transfers[line].state = SDO_FINISHED;
        if(d->transfers[line].Callback)
        {
            (*d->transfers[line].Callback)(d, nodeId);
        }

        MSG_WAR(0x3A77, "SDO. End of upload from node : ", nodeId);
    }
    else // more segments to receive
    {
        // Sending the request for the next segment.
        uint8_t data[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        data[0] = (uint8_t)((3 << 5) | (d->transfers[line].toggle << 4));
        for (uint8_t i = 1; i < 8; i++)
            data[i] = 0;
        sendSDO(d, SDO_CLIENT, CliServNbr, data);
        MSG_WAR(0x3A78, "SDO send upload segment request to nodeId", nodeId);
    }

    return 0;
}

static uint8_t clientDownloadDomainSegment(CO_Data *d, uint8_t line, uint8_t CliServNbr, uint8_t *data_field, uint8_t nodeId)
{
    if ( (line >= SDO_MAX_SIMULTANEOUS_TRANSFERS) ||
         (d->transfers[line].state != SDO_DOWNLOAD_IN_PROGRESS))
    {
        MSG_ERR(0x1A85, "SDO error : Received segment response for unknown trans. from nodeId", nodeId);
        failedSDO(d, CliServNbr, SDO_CLIENT, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
        return 0xFF;
    }
    /* Reset the wathdog */
    RestartSDO_TIMER(d, line);
    uint16_t index = d->transfers[line].index;
    uint8_t subIndex = d->transfers[line].subIndex;
    /* test of the toggle; */
    if (d->transfers[line].toggle != getSDOt(data_field[0]))
    {
        MSG_ERR(0x1A86, "SDO error : Received segment response Toggle error. from nodeId", nodeId);
        failedSDO(d, CliServNbr, SDO_CLIENT, index, subIndex, SDOABT_TOGGLE_NOT_ALTERNED);
        return 0xFF;
    }

    /* End transmission or downloading next segment. We need to know if it will be the last one. */
    uint32_t nbBytes = 0;
    getSDOLineRestBytes(d, line, &nbBytes);
    if (nbBytes == 0)
    {
        MSG_WAR(0x3A87, "SDO End download. segment response received. OK. from nodeId", nodeId);
        StopSDO_TIMER(d, line);
        d->transfers[line].state = SDO_FINISHED;
        if(d->transfers[line].Callback) (*d->transfers[line].Callback)(d, nodeId);
        return 0x00;
    }

    uint8_t data[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    /* At least one transfer to send. */
    if (nbBytes > 7)
    {
        /* several segments to download.*/
        /* code to send the next segment. (cs = 0; c = 0) */
        d->transfers[line].toggle = (uint8_t)(! (d->transfers[line].toggle & 1));
        data[0] = (uint8_t)(d->transfers[line].toggle << 4);
        uint8_t ret = lineToSDO(d, line, 7, data + 1);
        if (ret)
        {
            failedSDO(d, CliServNbr, SDO_CLIENT, index, subIndex, SDOABT_GENERAL_ERROR);
            return 0xFF;
        }
    }
    else
    {
        /* Last segment. */
        /* code to send the last segment. (cs = 0; c = 1)*/
        d->transfers[line].toggle = (uint8_t)(! (d->transfers[line].toggle & 1));
        data[0] = (uint8_t)((d->transfers[line].toggle << 4) | ((7 - nbBytes) << 1) | 1);
        uint8_t ret = lineToSDO(d, line, nbBytes, data + 1);
        if (ret)
        {
            failedSDO(d, CliServNbr, SDO_CLIENT, index, subIndex, SDOABT_GENERAL_ERROR);
            return 0xFF;
        }
        for (uint8_t i = nbBytes + 1; i < 8; i++)
            data[i] = 0;
    }
    MSG_WAR(0x3A88, "SDO sending download segment to nodeId", nodeId);
    sendSDO(d, SDO_CLIENT, CliServNbr, data);

    return 0;
}


static uint8_t clientInitiateDomainUpload(CO_Data *d, uint8_t line, uint8_t CliServNbr, uint8_t *data_field, uint8_t nodeId)
{
    if ( (line >= SDO_MAX_SIMULTANEOUS_TRANSFERS) ||
         (d->transfers[line].state != SDO_UPLOAD_IN_PROGRESS) )
    {
        MSG_ERR(0x1A97, "SDO error : Received response for unknown upload request from nodeId", nodeId);
        failedSDO(d, CliServNbr, SDO_CLIENT, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
        return 0xFF;
    }
    /* Reset the wathdog */
    RestartSDO_TIMER(d, line);
    uint16_t index = d->transfers[line].index;
    uint8_t subIndex = d->transfers[line].subIndex;

    if (getSDOe(data_field[0])) /* If SDO expedited */
    {
        /* nb of data to be uploaded */
        uint32_t nbBytes = 4 - getSDOn2(data_field[0]);
        /* Storing the data in the line structure. */
        uint8_t ret = SDOtoLine(d, line, nbBytes, data_field + 4);
        if (ret)
        {
            failedSDO(d, CliServNbr, SDO_CLIENT, index, subIndex, SDOABT_GENERAL_ERROR);
            return 0xFF;
        }
        /* SDO expedited -> transfer finished. data are available via  getReadResultNetworkDict(). */
        MSG_WAR(0x3A98, "SDO expedited upload finished. Response received from node : ", nodeId);
        StopSDO_TIMER(d, line);
        d->transfers[line].count = nbBytes;
        d->transfers[line].state = SDO_FINISHED;
        if(d->transfers[line].Callback)
        {
            (*d->transfers[line].Callback)(d,nodeId);
        }

        return 0;
    }
    else /* So, if it is not an expedited transfer */
    {
        /* Storing the nb of data to receive. */
        if (getSDOs(data_field[0]))
        {
            uint32_t nbBytes = data_field[4] + ((uint32_t)(data_field[5])<<8) + ((uint32_t)(data_field[6])<<16) + ((uint32_t)(data_field[7])<<24);
            uint8_t ret = setSDOLineRestBytes(d, line, nbBytes);
            if (ret)
            {
                failedSDO(d, CliServNbr, SDO_CLIENT, index, subIndex, SDOABT_GENERAL_ERROR);
                return 0xFF;
            }
        }
        uint8_t data[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        /* Requesting next segment. (cs = 3) */
        data[0] = 3 << 5;
        for (uint8_t i = 1; i < 8; i++)
            data[i] = 0;
        MSG_WAR(0x3A99, "SDO. Sending upload segment request to node : ", nodeId);
        sendSDO(d, SDO_CLIENT, CliServNbr, data);
    }

    return 0;
}

static uint8_t clientInitiateDomainDownload(CO_Data *d, uint8_t line, uint8_t CliServNbr, uint8_t *data_field, uint8_t nodeId)
{
    if ( (line >= SDO_MAX_SIMULTANEOUS_TRANSFERS) ||
         (d->transfers[line].state != SDO_DOWNLOAD_IN_PROGRESS) )
    {
        MSG_ERR(0x1AA5, "SDO error : Received response for unknown download request from nodeId", nodeId);
        failedSDO(d, CliServNbr, SDO_CLIENT, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
        return 0xFF;
    }

    /* Reset the watchdog */
    RestartSDO_TIMER(d, line);

    /* End transmission or requesting  next segment. */
    uint32_t nbBytes = 0;
    getSDOLineRestBytes(d, line, &nbBytes);
    if (nbBytes == 0)
    {
        MSG_WAR(0x3AA6, "SDO End download expedited. Response received. from nodeId", nodeId);
        StopSDO_TIMER(d, line);
        d->transfers[line].state = SDO_FINISHED;
        if(d->transfers[line].Callback)
        {
            (*d->transfers[line].Callback)(d,nodeId);
        }
        return 0x00;
    }

    uint8_t data[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    uint16_t index = d->transfers[line].index;
    uint8_t subIndex = d->transfers[line].subIndex;
    if (nbBytes > 7)
    {
        /* more than one request to send */
        /* code to send the next segment. (cs = 0; c = 0)    */
        data[0] = (uint8_t)(d->transfers[line].toggle << 4);
        uint8_t ret = lineToSDO(d, line, 7, data + 1);
        if (ret)
        {
            failedSDO(d, CliServNbr, SDO_CLIENT, index, subIndex, SDOABT_GENERAL_ERROR);
            return 0xFF;
        }
    }
    else
    {
        /* Last segment.*/
        /* code to send the last segment. (cs = 0; c = 1)    */
        data[0] = (uint8_t)((d->transfers[line].toggle << 4) | ((7 - nbBytes) << 1) | 1);
        uint8_t ret = lineToSDO(d, line, nbBytes, data + 1);
        if (ret)
        {
            failedSDO(d, CliServNbr, SDO_CLIENT, index, subIndex, SDOABT_GENERAL_ERROR);
            return 0xFF;
        }
        for (uint8_t i = nbBytes + 1 ; i < 8 ; i++)
            data[i] = 0;
    }
    MSG_WAR(0x3AA7, "SDO sending download segment to nodeId", nodeId);
    sendSDO(d, SDO_CLIENT, CliServNbr, data);

    return 0;
}


static uint8_t clientBlockDownload(CO_Data *d, uint8_t line, uint8_t CliServNbr, uint8_t *data_field, uint8_t nodeId)
{
    uint8_t SubCommand = getSDOblockSC(data_field[0]);
    if ((SubCommand == SDO_BSS_INITIATE_DOWNLOAD_RESPONSE) || (SubCommand == SDO_BSS_DOWNLOAD_RESPONSE))
    {
        // We should find a line opened for this
        if ( (line >= SDO_MAX_SIMULTANEOUS_TRANSFERS) ||
             (d->transfers[line].state != SDO_BLOCK_DOWNLOAD_IN_PROGRESS))
        {
            MSG_ERR(0x1AAA, "SDO error : Received response for unknown block download request from node id", nodeId);
            failedSDO(d, CliServNbr, SDO_CLIENT, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
            return 0xFF;
        }
        uint16_t index = d->transfers[line].index;
        uint8_t subIndex = d->transfers[line].subIndex;
        // Reset the watchdog
        RestartSDO_TIMER(d, line);
        if (SubCommand == SDO_BSS_INITIATE_DOWNLOAD_RESPONSE)
        {
            if(data_field[4] > 127)
            {
                MSG_ERR(0x1A98, "SDO error : invalid block size", 0);
                failedSDO(d, CliServNbr, SDO_CLIENT, index, subIndex, SDOABT_INVALID_BLOCK_SIZE);
                return 0xFF;
            }
            d->transfers[line].peerCRCsupport = ((data_field[0])>>2) & 1;
            d->transfers[line].blksize = data_field[4];
        }
        else
        {
            if(data_field[2] > 127)
            {
                MSG_ERR(0x1A99, "SDO error : invalid block size", 0);
                failedSDO(d, CliServNbr, SDO_CLIENT, index, subIndex, SDOABT_INVALID_BLOCK_SIZE);
                return 0xFF;
            }
            d->transfers[line].blksize = data_field[2];
            /* Sequence number of last segment that was received successfully */
            uint8_t AckSeq = (data_field[1]) & 0x7f;
            uint32_t nbBytes = 0;
            getSDOLineRestBytes(d, line, &nbBytes);
            /* If everything have been sent and aknowledged we send a block end upload */
            if((nbBytes == 0) && (AckSeq == d->transfers[line].seqno))
            {
                uint8_t data[8] = {0, 0, 0, 0, 0, 0, 0, 0};
                data[0] = (uint8_t)((6 << 5) | ((d->transfers[line].endfield) << 2) | SDO_BCS_END_DOWNLOAD_REQUEST);
                for (uint8_t i = 1 ; i < 8 ; i++)
                    data[i] = 0;
                MSG_WAR(0x3AA5, "SDO. Sending block END download request defined at index 0x1200 + ", CliServNbr);
                sendSDO(d, SDO_CLIENT, CliServNbr, data);
                return 0;
            }
            else
                d->transfers[line].offset = d->transfers[line].lastblockoffset + (7 * AckSeq);

            if(d->transfers[line].offset > d->transfers[line].count) /* Bad AckSeq reveived (too high) */
            {
                MSG_ERR(0x1AA1, "SDO error : Received upload segment with bad ackseq index 0x1200 + ",
                    CliServNbr);
                failedSDO(d, CliServNbr, SDO_CLIENT, index, subIndex, SDOABT_LOCAL_CTRL_ERROR);
                return 0xFF;
            }
        }

        d->transfers[line].lastblockoffset = d->transfers[line].offset;
        for(uint8_t SeqNo = 1; SeqNo <= d->transfers[line].blksize; SeqNo++)
        {
            d->transfers[line].seqno = SeqNo;
            uint8_t data[8] = {0, 0, 0, 0, 0, 0, 0, 0};
            uint32_t nbBytes = 0;
            getSDOLineRestBytes(d, line, &nbBytes);
            if (nbBytes > 7)
            {
                /* The segment to transfer is not the last one.*/
                data[0] = SeqNo;
                uint8_t ret = lineToSDO(d, line, 7, data + 1);
                if (ret)
                {
                    failedSDO(d, CliServNbr, SDO_CLIENT, index, subIndex, SDOABT_GENERAL_ERROR);
                    return 0xFF;
                }
                MSG_WAR(0x3AAB, "SDO. Sending download segment to node id ", nodeId);
                sendSDO(d, SDO_CLIENT, CliServNbr, data);
            }
            else
            {
                /* Last segment is in this block */
                data[0] = 0x80 | SeqNo;
                uint8_t ret = lineToSDO(d, line, nbBytes, data + 1);
                if (ret)
                {
                    failedSDO(d, CliServNbr, SDO_CLIENT, index, subIndex, SDOABT_GENERAL_ERROR);
                    return 0xFF;
                }
                for (uint8_t i = nbBytes + 1 ; i < 8 ; i++)
                    data[i] = 0;
                MSG_WAR(0x3AAB, "SDO. Sending last download segment to node id ", nodeId);
                sendSDO(d, SDO_CLIENT, CliServNbr, data);
                d->transfers[line].endfield = (uint8_t) (7 - nbBytes);
                return 0;
            }
        }
    }
    else if (SubCommand == SDO_BSS_END_DOWNLOAD_RESPONSE)
    {
        MSG_WAR(0x3AAC, "SDO End block download response from nodeId", nodeId);
        StopSDO_TIMER(d, line);
        d->transfers[line].state = SDO_FINISHED;
        if(d->transfers[line].Callback)
        {
            (*d->transfers[line].Callback)(d, nodeId);
        }
    }
    else
    {
        MSG_ERR(0x1AAB, "SDO error block download : Received wrong subcommand from nodeId", nodeId);
        failedSDO(d, CliServNbr, SDO_CLIENT, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
        return 0xFF;
    }

    return 0;
}


static uint8_t clientBlockUpload(CO_Data *d, uint8_t line, uint8_t CliServNbr, uint8_t *data_field, uint8_t nodeId)
{
    if (line >= SDO_MAX_SIMULTANEOUS_TRANSFERS)
    {
        // Nothing already started
        MSG_ERR(0x1AAD, "SDO error block upload : no transmission started", nodeId);
        failedSDO(d, CliServNbr, SDO_CLIENT, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
        return 0xFF;
    }

    uint8_t data[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    RestartSDO_TIMER(d, line);
    if (d->transfers[line].rxstep == RXSTEP_INIT)
    {
        if ((data_field[0] & 1) == SDO_BSS_INITIATE_UPLOAD_RESPONSE)
        {
            MSG_WAR(0x3A9C, "Received SDO block upload response from node id ", nodeId);
            d->transfers[line].rxstep = RXSTEP_STARTED;
            d->transfers[line].peerCRCsupport = (uint8_t)(((data_field[0])>>2) & 1);
            if ((data_field[0]) & 2)    // if data set size is indicated
                d->transfers[line].objsize = (uint32_t)data_field[4] + (uint32_t)data_field[5]*256 + (uint32_t)data_field[6]*256*256 + (uint32_t)data_field[7]*256*256*256;

            data[0] = (5 << 5) | SDO_BCS_START_UPLOAD;
            for (uint8_t i = 1 ; i < 8 ; i++)
                data[i] = 0;
            MSG_WAR(0x3AB6, "SDO. Sending block upload start to node id ", nodeId);
            sendSDO(d, SDO_CLIENT, CliServNbr, data);
        }
    }
    else if (d->transfers[line].rxstep == RXSTEP_STARTED)
    {
        uint8_t SeqNo = data_field[0] & 0x7F;
        if (data_field[0] & 0x80) // Last segment ?
        {
            if(SeqNo == (d->transfers[line].seqno + 1))
            {
                d->transfers[line].rxstep = RXSTEP_END;
                d->transfers[line].seqno = SeqNo;
                // Store the data temporary because we don't know yet how many bytes do not contain data
                memcpy(d->transfers[line].tmpData, data_field, 8);
            }
            data[0] = (5 << 5) | SDO_BCS_UPLOAD_RESPONSE;
            data[1] = d->transfers[line].seqno;
            data[2] = SDO_BLOCK_SIZE;
            data[3] = data[4] = data[5] = data[6] = data[7] = 0;
            MSG_WAR(0x3AB7, "SDO. Sending block upload response to node id ", nodeId);
            sendSDO(d, SDO_CLIENT, CliServNbr, data);
            d->transfers[line].seqno = 0;
        }
        else
        {
            if (SeqNo == (d->transfers[line].seqno + 1))
            {
                d->transfers[line].seqno = SeqNo;
                // Store the data in the transfer structure.
                uint8_t ret = SDOtoLine(d, line, 7, data_field + 1);
                if (ret)
                {
                    failedSDO(d, CliServNbr, SDO_CLIENT, d->transfers[line].index,  d->transfers[line].subIndex, SDOABT_GENERAL_ERROR);
                    return 0xFF;
                }
            }
            if (SeqNo == SDO_BLOCK_SIZE)
            {
                data[0] = (5 << 5) | SDO_BCS_UPLOAD_RESPONSE;
                data[1] = d->transfers[line].seqno;
                data[2] = SDO_BLOCK_SIZE;
                data[3] = data[4] = data[5] = data[6] = data[7] = 0;
                MSG_WAR(0x3AAE, "SDO. Sending block upload response to node id ", nodeId);
                sendSDO(d, SDO_CLIENT, CliServNbr, data);
                d->transfers[line].seqno = 0;
            }
        }
    }
    else if (d->transfers[line].rxstep == RXSTEP_END) /* endphase */
    {
        // here store remaining bytes in tmpData to line, check size and confirm or abort
        if ((data_field[0] & 1) != SDO_BSS_END_UPLOAD_RESPONSE)
        {
            MSG_ERR(0x1AAD, "SDO error block upload : Received wrong subcommand from node id ", nodeId);
            failedSDO(d, CliServNbr, SDO_CLIENT, 0, 0, SDOABT_LOCAL_CTRL_ERROR);
            return 0xFF;
        }
        // Number of bytes that do not contain data in last segment of block transfer
        uint8_t NbBytesNoData = (uint8_t)((data_field[0]>>2) & 0x07);
        // Store the data in the transfer structure.
        uint8_t ret = SDOtoLine(d, line, 7-NbBytesNoData, d->transfers[line].tmpData + 1);
        if (ret)
        {
            failedSDO(d, CliServNbr, SDO_CLIENT, d->transfers[line].index, d->transfers[line].subIndex, SDOABT_GENERAL_ERROR);
            return 0xFF;
        }

        if(d->transfers[line].objsize) // If size was indicated in the initiate request
        {
            if (d->transfers[line].objsize != d->transfers[line].offset)
            {
                MSG_ERR(0x1AAE, "SDO error block download : sizes do not match - from node id ", nodeId);
                failedSDO(d, CliServNbr, SDO_CLIENT, d->transfers[line].index, d->transfers[line].subIndex, SDOABT_LOCAL_CTRL_ERROR);
                return 0xFF;
            }
        }

        data[0] = (5 << 5) | SDO_BCS_END_UPLOAD_REQUEST;
        for (uint8_t i = 1; i < 8; i++)
            data[i] = 0;
        MSG_WAR(0x3AAF, "SDO. Sending block upload end request to node id ", nodeId);
        sendSDO(d, SDO_CLIENT, CliServNbr, data);
        MSG_WAR(0x3AAF, "SDO. End of block upload request", 0);
        StopSDO_TIMER(d, line);
        d->transfers[line].state = SDO_FINISHED;
        if(d->transfers[line].Callback)
        {
            (*d->transfers[line].Callback)(d,nodeId);
        }
    }

    return 0;
}


uint8_t proceedSDO(CO_Data *d, Message *m)
{
    uint8_t ret = 0;
    uint8_t cs = 0xFF; // Command Specifier
    uint8_t line = 0;
    uint8_t nodeId = 0;      /* The node Id of the server if client otherwise unused */
    uint8_t CliServNbr = 0;
    uint8_t whoami = SDO_UNKNOWN;  /* SDO_SERVER or SDO_CLIENT.*/

    uint32_t msgCobId = UNS16_LE(m->cob_id);
    uint8_t commandByte = m->data[0];
    MSG_WAR(0x3A60, "proceedSDO ", 0);

    /* Looking for the cobId in the object dictionary. */
    /* Am-I a server ? */
    whoami = getWhoAmI(d, msgCobId, &CliServNbr, &nodeId);
    if (whoami == SDO_CLIENT)
    {
        MSG_WAR(0x3A68, "I am CLIENT number ", CliServNbr);
    }
    else if (whoami == SDO_SERVER)
    {
        MSG_WAR(0x3A69, "I am SERVER number ", CliServNbr);
    }
    else
    {
        MSG_ERR(0x3A70, "Unknown SERVER/CLIENT", 0);
        return 0xFF; // This SDO was not for us !
    }

    /* Test if the size of the SDO is ok */
    if (m->len != 8)
    {
        MSG_ERR(0x1A67, "Error size SDO", 0);
        failedSDO(d, CliServNbr, whoami, 0, 0, SDOABT_GENERAL_ERROR);
        return 0xFF;
    }

    /* Look for an SDO transfer already initiated. */
    ret = getSDOLineOnUse(d, CliServNbr, whoami, &line);

    /* Let's find cs value, first it is set as "not valid" */
    cs = 0xFF;
    /* Special cases for block transfer : in frames with segment data cs is not spécified */
    if (!ret) // line on use
    {
        if (((whoami == SDO_SERVER) && (d->transfers[line].state == SDO_BLOCK_DOWNLOAD_IN_PROGRESS)) ||
            ((whoami == SDO_CLIENT) && (d->transfers[line].state == SDO_BLOCK_UPLOAD_IN_PROGRESS)))
        {
            if(commandByte == 0x80)    /* If first byte is 0x80 it is an abort frame (seqno = 0 not allowed) */
                cs = 4;
            else
                cs = 6;
        }
    }
    else
    {
        line = SDO_MAX_SIMULTANEOUS_TRANSFERS; // assign invalid value, means line not used
    }

    /* Other cases : cs is specified */
    if (cs == 0xFF)
    {
        cs = getSDOcs(commandByte);
    }


    /* Testing the command specifier */
    /* Allowed : cs = 0, 1, 2, 3, 4, 5, 6 */
    /* cs = other : Not allowed -> abort. */
    if (whoami == SDO_SERVER)
    {
        if (cs == 0)
        {
            /* Receiving a download segment data : an SDO transfer should have already been initiated. */
            ret = serverDownloadDomainSegment(d, line, CliServNbr, m->data);
        }
        else if (cs == 1)
        {
            /* Receive of an initiate download */
            ret = serverInitDomainDownload(d, line, CliServNbr, m->data);
        }
        else if (cs == 2)
        {
            /* Receive of an initiate upload.*/
            ret = serverInitDomainUpload(d, line, CliServNbr, m->data);
        }
        else if (cs == 3)
        {
            /* Receiving a upload segment. */
            /* A SDO transfer should have been yet initiated. */
            ret = serverUploadDomainSegment(d, line, CliServNbr, m->data);
        }
        else if (cs == 4)
        {
            /* Received SDO abort. */
            uint32_t abortCode = (uint32_t)m->data[4] | ((uint32_t)m->data[5] << 8) | ((uint32_t)m->data[6] << 16) | ((uint32_t)m->data[7] << 24);
            (void)abortCode;
            if (line < SDO_MAX_SIMULTANEOUS_TRANSFERS)
            {
                resetSDOLine(d, line);
                MSG_WAR(0x3AA8, "SD0. Received SDO abort. Line released. Code : ", abortCode);
            }
            else
            {
                MSG_WAR(0x3AA9, "SD0. Received SDO abort. No line found. Code : ", abortCode);
            }
            /* Tips : The end user has no way to know that the server node has received an abort SDO. */
            /* Its is ok, I think.*/
        }
        else if (cs == 5)
        {
            ret = serverBlockUpload(d, line, CliServNbr, m->data);
        }
        else if (cs == 6)
        {
            ret = serverBlockDownload(d, line, CliServNbr, m->data, nodeId);
        }
    }
    else // Client
    {
        if (cs == 0)
        {
            /* It is a request for a previous upload segment. We should find a line opened for this.*/
            ret = clientUploadDomainSegment(d, line, CliServNbr, m->data, nodeId);
        }
        else if (cs == 1)
        {
            /* It is a response for a previous download segment. We should find a line opened for this. */
            ret = clientDownloadDomainSegment(d, line, CliServNbr, m->data, nodeId);
        }
        else if (cs == 2)
        {
            /* It is the response for the previous initiate upload request.*/
            /* We should find a line opened for this. */
            ret = clientInitiateDomainUpload(d, line, CliServNbr, m->data, nodeId);
        }
        else if (cs == 3)
        {
            /* It is the response for the previous initiate download request. */
            /* We should find a line opened for this. */
            ret = clientInitiateDomainDownload(d, line, CliServNbr, m->data, nodeId);
        }
        else if (cs == 4)
        {
            /* Received SDO abort. */
            uint32_t abortCode = (uint32_t)m->data[4] | ((uint32_t)m->data[5] << 8) | ((uint32_t)m->data[6] << 16) | ((uint32_t)m->data[7] << 24);
            if (line < SDO_MAX_SIMULTANEOUS_TRANSFERS)
            {
                /* The line *must* be released by the core program. */
                StopSDO_TIMER(d, line);
                d->transfers[line].state = SDO_ABORTED_RCV;
                d->transfers[line].abortCode = abortCode;
                MSG_WAR(0x3AB0, "SD0. Received SDO abort. Line state ABORTED. Code : ", abortCode);
                if(d->transfers[line].Callback) (*d->transfers[line].Callback)(d,nodeId);
            }
            else
            {
                MSG_WAR(0x3AB1, "SD0. Received SDO abort. No line found. Code : ", abortCode);
            }
        }
        else if (cs == 5)
        {
            ret = clientBlockDownload(d, line, CliServNbr, m->data, nodeId);
        }
        else if (cs == 6)
        {
            ret = clientBlockUpload(d, line, CliServNbr, m->data, nodeId);
        }
    }

    if (cs > 6) // Error : Unknown cs
    {
        if (line < SDO_MAX_SIMULTANEOUS_TRANSFERS)
            failedSDO(d, CliServNbr, whoami, d->transfers[line].index,  d->transfers[line].subIndex, SDOABT_CS_NOT_VALID);
        else
            failedSDO(d, CliServNbr, whoami, 0,  0, SDOABT_CS_NOT_VALID);
        MSG_ERR(0x1AB2, "SDO. Received unknown command specifier : ", cs);
        ret = 0xFF;
    }

    return ret;
}


/*!
 **
 **
 ** @param d
 ** @param nodeId
 **
 ** @return
 **     0xFF : No SDO client available
 **     0xFE : Not found
 **     otherwise : SDO client number
 **/
uint8_t getSDOClientFromNodeId( CO_Data *d, uint8_t nodeId )
{
    uint8_t SDOfound = 0;
    uint8_t CliNbr;
    uint16_t lastIndex;
    uint16_t offset;
    uint8_t nodeIdServer;

    offset = d->firstIndex->SDO_CLT;
    lastIndex = d->lastIndex->SDO_CLT;
    if (offset == 0)
    {
        MSG_ERR(0x1AC6, "No SDO client index found for nodeId ", nodeId);
        return 0xFF;
    }

    CliNbr = 0;
    while (offset <= lastIndex)
    {
        if (d->objdict[offset].bSubCount <= 3)
        {
            MSG_ERR(0x1AC8, "Subindex 3  not found at index ", 0x1280 + CliNbr);
            return 0xFF;
        }
        /* looking for the server nodeId */
        nodeIdServer = READ_UNS8(d->objdict, offset, 3);
        MSG_WAR(0x1AD2, "index : ", 0x1280 + CliNbr);
        MSG_WAR(0x1AD3, "nodeIdServer : ", nodeIdServer);

        if(nodeIdServer == nodeId)
        {
            SDOfound = 1;
            break;
        }
        offset++;
        CliNbr++;
    } /* end while */
    if (!SDOfound)
    {
        MSG_WAR(0x1AC9, "SDO No preset client found to communicate with node : ", nodeId);
        return 0xFE;
    }
    MSG_WAR(0x3AD0,"        SDO client defined at index  : ", 0x1280 + CliNbr);

    return CliNbr;
}

/*!
 **
 ** @param d
 ** @param nodeId
 **/
void resetClientSDOLineFromNodeId(CO_Data *d, uint8_t nodeId)
{
    uint8_t line;
    uint8_t CliNbr;
    /* First let's find the corresponding SDO client in our OD  */
    CliNbr = getSDOClientFromNodeId( d, nodeId);
    if(CliNbr >= 0xFE)
        return;
    /* Get the line */
    if(getSDOLineOnUse(d, CliNbr, SDO_CLIENT, &line))
        return;    // no client line in use for this nodeId
    /* Reset the line */
    resetSDOLine(d, line);
}

/*!
 **
 **
 ** @param d
 ** @param nodeId
 ** @param index
 ** @param subIndex
 ** @param count
 ** @param dataType
 ** @param data
 ** @param Callback
 ** @param endianize
 **
 ** @return
 **/
uint8_t _writeNetworkDict (CO_Data *d, uint8_t nodeId, uint16_t index,
        uint8_t subIndex, uint32_t count, uint8_t dataType, void *data, SDOCallback_t Callback, uint8_t endianize, uint8_t useBlockMode)
{
    (void)endianize;
    uint8_t err;
    uint8_t line;
    uint8_t CliNbr;
    uint32_t j;
    uint8_t i;
    uint8_t buf[8];

    MSG_WAR(0x3AC0, "Send SDO to write in the dictionary of node : ", nodeId);
    MSG_WAR(0x3AC1, "                                   At index : ", index);
    MSG_WAR(0x3AC2, "                                   subIndex : ", subIndex);
    MSG_WAR(0x3AC3, "                                   nb bytes : ", count);

    /* Check that the data can fit in the transfer buffer */
#ifndef SDO_DYNAMIC_BUFFER_ALLOCATION
    if(count > SDO_MAX_LENGTH_TRANSFER)
    {
        MSG_ERR(0x1AC3, "SDO error : request for more than SDO_MAX_LENGTH_TRANSFER bytes to transfer to node : ", nodeId);
        return 0xFF;
    }
#endif

    /* First let's find the corresponding SDO client in our OD  */
    CliNbr = getSDOClientFromNodeId( d, nodeId);
    if(CliNbr >= 0xFE)
    {
        return CliNbr;
    }

    /* Verify that there is no SDO communication yet. */
    err = getSDOLineOnUse(d, CliNbr, SDO_CLIENT, &line);
    if (!err)
    {
        MSG_ERR(0x1AC4, "SDO error : Communication yet established. with node : ", nodeId);
        return 0xFF;
    }
    /* Taking the line ... */
    err = getSDOFreeLine( d, SDO_CLIENT, &line );
    if (err)
    {
        MSG_ERR(0x1AC5, "SDO error : No line free, too many SDO in progress. Aborted for node : ", nodeId);
        return (0xFF);
    }
    else
    {
        MSG_WAR(0x3AE1, "Transmission on line : ", line);
    }

    if(useBlockMode)
    {
        initSDOLine(d, line, CliNbr, index, subIndex, SDO_BLOCK_DOWNLOAD_IN_PROGRESS);
        d->transfers[line].objsize = count;
    }
    else
    {
        initSDOLine(d, line, CliNbr, index, subIndex, SDO_DOWNLOAD_IN_PROGRESS);
    }

    d->transfers[line].count = count;
    d->transfers[line].dataType = dataType;
#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
    {
        uint8_t* lineData = d->transfers[line].data;
        if (count > SDO_MAX_LENGTH_TRANSFER)
        {
            d->transfers[line].dynamicData = (uint8_t*) malloc(count);
            d->transfers[line].dynamicDataSize = count;
            if (d->transfers[line].dynamicData == NULL)
            {
                MSG_ERR(0x1AC9, "SDO. Error. Could not allocate enough bytes : ", count);
                resetSDOLine(d, line);
                return 0xFE;
            }
            lineData = d->transfers[line].dynamicData;
        }
#endif //SDO_DYNAMIC_BUFFER_ALLOCATION

        /* Copy data to transfers structure. */
        for (j = 0 ; j < count ; j++)
        {
#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
# ifdef CANOPEN_BIG_ENDIAN
            if (dataType == 0 && endianize)
                lineData[count - 1 - j] = ((char *)data)[j];
            else /* String of bytes. */
                lineData[j] = ((char *)data)[j];
#  else
            lineData[j] = ((char *)data)[j];
#  endif
        }
#else //SDO_DYNAMIC_BUFFER_ALLOCATION
# ifdef CANOPEN_BIG_ENDIAN
        if (dataType == 0 && endianize)
            d->transfers[line].data[count - 1 - j] = ((char *)data)[j];
        else /* String of bytes. */
            d->transfers[line].data[j] = ((char *)data)[j];
#  else
        d->transfers[line].data[j] = ((char *)data)[j];
#  endif
#endif //SDO_DYNAMIC_BUFFER_ALLOCATION
    }
    if(useBlockMode)
    {
        buf[0] = (6 << 5) | (1 << 1 );   /* CCS = 6 , CC = 0 , S = 1 , CS = 0 */
        for (i = 0 ; i < 4 ; i++)
        {
            buf[i+4] = (uint8_t)((count >> (i<<3))); /* i*8 */
        }
    }
    else
    {
        /* Send the SDO to the server. Initiate download, cs=1. */
        if (count <= 4) /* Expedited transfer */
        {
            buf[0] = (uint8_t)((1 << 5) | ((4 - count) << 2) | 3);
            for (i = 4 ; i < 8 ; i++)
                buf[i] = d->transfers[line].data[i - 4];
            d->transfers[line].offset = count;
        }
        else /** Normal transfer */
        {
            buf[0] = (1 << 5) | 1;
            for (i = 0 ; i < 4 ; i++)
                buf[i+4] = (uint8_t)((count >> (i<<3))); /* i*8 */
        }
    }
    buf[1] = (uint8_t)(index & 0xFF);        /* LSB */
    buf[2] = (uint8_t)((index >> 8) & 0xFF); /* MSB */
    buf[3] = subIndex;

    d->transfers[line].Callback = Callback;

    err = sendSDO(d, SDO_CLIENT, CliNbr, buf);
    if (err)
    {
        MSG_ERR(0x1AD1, "SDO. Error while sending SDO to node : ", nodeId);
        /* release the line */
        resetSDOLine(d, line);
        return 0xFF;
    }


    return 0;
}

/*!
 **
 **
 ** @param d
 ** @param nodeId
 ** @param index
 ** @param subIndex
 ** @param count
 ** @param dataType
 ** @param data
 ** @param useBlockMode
 **
 ** @return
 **/
uint8_t writeNetworkDict (CO_Data *d, uint8_t nodeId, uint16_t index,
        uint8_t subIndex, uint32_t count, uint8_t dataType, void *data, uint8_t useBlockMode)
{
    return _writeNetworkDict (d, nodeId, index, subIndex, count, dataType, data, NULL, 1, useBlockMode);
}

/*!
 **
 **
 ** @param d
 ** @param nodeId
 ** @param index
 ** @param subIndex
 ** @param count
 ** @param dataType
 ** @param data
 ** @param Callback
 ** @param useBlockMode
 **
 ** @return
 **/
uint8_t writeNetworkDictCallBack (CO_Data *d, uint8_t nodeId, uint16_t index,
        uint8_t subIndex, uint32_t count, uint8_t dataType, void *data, SDOCallback_t Callback, uint8_t useBlockMode)
{
    return _writeNetworkDict (d, nodeId, index, subIndex, count, dataType, data, Callback, 1, useBlockMode);
}

uint8_t writeNetworkDictCallBackAI (CO_Data *d, uint8_t nodeId, uint16_t index,
        uint8_t subIndex, uint32_t count, uint8_t dataType, void *data, SDOCallback_t Callback, uint8_t endianize, uint8_t useBlockMode)
{
    uint8_t ret;
    uint16_t lastIndex;
    uint16_t offset;
    uint8_t nodeIdServer;
    uint8_t i;

    ret = _writeNetworkDict (d, nodeId, index, subIndex, count, dataType, data, Callback, endianize, useBlockMode);
    if(ret == 0xFE)
    {
        offset = d->firstIndex->SDO_CLT;
        lastIndex = d->lastIndex->SDO_CLT;
        if (offset == 0)
        {
            MSG_ERR(0x1AC6, "writeNetworkDict : No SDO client index found", 0);
            return 0xFF;
        }
        i = 0;
        while (offset <= lastIndex)
        {
            if (d->objdict[offset].bSubCount <= 3)
            {
                MSG_ERR(0x1AC8, "Subindex 3 not found at index ", 0x1280 + i);
                return 0xFF;
            }
            nodeIdServer = READ_UNS8(d->objdict, offset, 3);
            if(nodeIdServer == 0)
            {
                WRITE_UNS32(d->objdict, offset, 1, (uint32_t)(0x600 + nodeId));
                WRITE_UNS32(d->objdict, offset, 2, (uint32_t)(0x580 + nodeId));
                WRITE_UNS8(d->objdict, offset, 3, nodeId);
                return _writeNetworkDict (d, nodeId, index, subIndex, count, dataType, data, Callback, endianize, useBlockMode);
            }
            offset++;
            i++;
        }
        return 0xFF;
    }
    else if(ret == 0)
    {
        return 0;
    }
    else
    {
        return 0xFF;
    }
}

/*!
 **
 **
 ** @param d
 ** @param nodeId
 ** @param index
 ** @param subIndex
 ** @param dataType
 ** @param Callback
 ** @param useBlockMode
 **
 ** @return
 **/
uint8_t _readNetworkDict (CO_Data *d, uint8_t nodeId, uint16_t index, uint8_t subIndex, uint8_t dataType, SDOCallback_t Callback, uint8_t useBlockMode)
{
    uint8_t err;
    uint8_t i;
    uint8_t CliNbr;
    uint8_t line;
    uint8_t data[8];

    MSG_WAR(0x3AD5, "Send SDO to read in the dictionary of node : ", nodeId);
    MSG_WAR(0x3AD6, "                                  At index : ", index);
    MSG_WAR(0x3AD7, "                                  subIndex : ", subIndex);

    /* First let's find the corresponding SDO client in our OD  */
    CliNbr = getSDOClientFromNodeId(d, nodeId);
    if(CliNbr >= 0xFE)
    {
        return CliNbr;
    }


    /* Verify that there is no SDO communication yet. */
    err = getSDOLineOnUse(d, CliNbr, SDO_CLIENT, &line);
    if (!err)
    {
        MSG_ERR(0x1AD8, "SDO error : Communication yet established. with node : ", nodeId);
        return 0xFF;
    }
    /* Taking the line ... */
    err = getSDOFreeLine(d, SDO_CLIENT, &line);
    if (err)
    {
        MSG_ERR(0x1AD9, "SDO error : No line free, too many SDO in progress. Aborted for node : ", nodeId);
        return (0xFF);
    }
    else
    {
        MSG_WAR(0x3AE0, "Transmission on line : ", line);
    }

    if(useBlockMode)
    {
        initSDOLine(d, line, CliNbr, index, subIndex, SDO_BLOCK_UPLOAD_IN_PROGRESS);
        /* Send the SDO to the server. Initiate block upload, cs=0. */
        d->transfers[line].dataType = dataType;
        data[0] = (5 << 5) | SDO_BCS_INITIATE_UPLOAD_REQUEST;
        data[1] = (uint8_t)(index & 0xFF);        /* LSB */
        data[2] = (uint8_t)((index >> 8) & 0xFF); /* MSB */
        data[3] = subIndex;
        data[4] = SDO_BLOCK_SIZE;
        for (i = 5 ; i < 8 ; i++)
            data[i] = 0;
    }
    else
    {
        initSDOLine(d, line, CliNbr, index, subIndex, SDO_UPLOAD_IN_PROGRESS);
        /* Send the SDO to the server. Initiate upload, cs=2. */
        d->transfers[line].dataType = dataType;
        data[0] = (2 << 5);
        data[1] = (uint8_t)(index & 0xFF);        /* LSB */
        data[2] = (uint8_t)((index >> 8) & 0xFF); /* MSB */
        data[3] = subIndex;
        for (i = 4 ; i < 8 ; i++)
            data[i] = 0;
    }
    d->transfers[line].Callback = Callback;
    err = sendSDO(d, SDO_CLIENT, CliNbr, data);
    if(err)
    {
        MSG_ERR(0x1AE5, "SDO. Error while sending SDO to node : ", nodeId);
        /* release the line */
        resetSDOLine(d, line);
        return 0xFF;
    }
    return 0;
}

/*!
 **
 **
 ** @param d
 ** @param nodeId
 ** @param index
 ** @param subIndex
 ** @param dataType
 ** @param useBlockMode
 **
 ** @return
 **/
uint8_t readNetworkDict (CO_Data *d, uint8_t nodeId, uint16_t index, uint8_t subIndex, uint8_t dataType, uint8_t useBlockMode)
{
    return _readNetworkDict (d, nodeId, index, subIndex, dataType, NULL, useBlockMode);
}

/*!
 **
 **
 ** @param d
 ** @param nodeId
 ** @param index
 ** @param subIndex
 ** @param dataType
 ** @param Callback
 ** @param useBlockMode
 **
 ** @return
 **/
uint8_t readNetworkDictCallback (CO_Data *d, uint8_t nodeId, uint16_t index, uint8_t subIndex, uint8_t dataType, SDOCallback_t Callback, uint8_t useBlockMode)
{
    return _readNetworkDict (d, nodeId, index, subIndex, dataType, Callback, useBlockMode);
}

uint8_t readNetworkDictCallbackAI (CO_Data *d, uint8_t nodeId, uint16_t index, uint8_t subIndex, uint8_t dataType, SDOCallback_t Callback, uint8_t useBlockMode)
{
    uint8_t ret;
    uint16_t lastIndex;
    uint16_t offset;
    uint8_t nodeIdServer;
    uint8_t i;

    ret = _readNetworkDict (d, nodeId, index, subIndex, dataType, Callback, useBlockMode);
    if(ret == 0xFE)
    {
        offset = d->firstIndex->SDO_CLT;
        lastIndex = d->lastIndex->SDO_CLT;
        if(offset == 0)
        {
            MSG_ERR(0x1AC6, "writeNetworkDict : No SDO client index found", 0);
            return 0xFF;
        }
        i = 0;
        while(offset <= lastIndex)
        {
            if (d->objdict[offset].bSubCount <= 3)
            {
                MSG_ERR(0x1AC8, "Subindex 3  not found at index ", 0x1280 + i);
                return 0xFF;
            }
            nodeIdServer = READ_UNS8(d->objdict, offset, 3);
            if(nodeIdServer == 0)
            {
                WRITE_UNS32(d->objdict, offset, 1, (uint32_t)(0x600 + nodeId));
                WRITE_UNS32(d->objdict, offset, 2, (uint32_t)(0x580 + nodeId));
                WRITE_UNS8(d->objdict, offset, 3, nodeId);
                return _readNetworkDict (d, nodeId, index, subIndex, dataType, Callback, useBlockMode);
            }
            offset++;
            i++;
        }
        return 0xFF;
    }
    else if(ret == 0)
    {
        return 0;
    }
    else
    {
        return 0xFF;
    }
}

/*!
 **
 **
 ** @param d
 ** @param nodeId
 ** @param data
 ** @param size : *size MUST contain the size of *data buffer before calling
 **                     The function set it to the actual number of written bytes
 ** @param abortCode
 **
 ** @return
 **    SDO_PROVIDED_BUFFER_TOO_SMALL if *data is not big enough
 **    or any transmission status value.
 **/
uint8_t getReadResultNetworkDict (CO_Data *d, uint8_t nodeId, void *data, uint32_t *size,
        uint32_t *abortCode)
{
    uint32_t i;
    uint8_t err;
    uint8_t CliNbr;
    uint8_t line;
    * abortCode = 0;

    /* First let's find the corresponding SDO client in our OD  */
    CliNbr = getSDOClientFromNodeId(d, nodeId);
    if(CliNbr >= 0xFE)
    {
        *size = 0;
        return SDO_ABORTED_INTERNAL;
    }

    /* Looking for the line tranfert. */
    err = getSDOLineOnUse(d, CliNbr, SDO_CLIENT, &line);
    if (err)
    {
        MSG_ERR(0x1AF0, "SDO error : No line found for communication with node : ", nodeId);
        *size = 0;
        return SDO_ABORTED_INTERNAL;
    }

    /* If transfer not finished just return, but if aborted set abort code and size to 0 */
    if (d->transfers[line].state != SDO_FINISHED)
    {
        if((d->transfers[line].state == SDO_ABORTED_RCV) || (d->transfers[line].state == SDO_ABORTED_INTERNAL))
        {
            *abortCode = d->transfers[line].abortCode;
            *size = 0;
        }
        return d->transfers[line].state;
    }

    /* if SDO initiated with e=0 and s=0 count is null, offset carry effective size*/
    if( d->transfers[line].count == 0)
    {
        d->transfers[line].count = d->transfers[line].offset;
    }

    /* Check if the provided buffer is big enough */
    if(*size < d->transfers[line].count)
    {
        *size = 0;
        return SDO_PROVIDED_BUFFER_TOO_SMALL;
    }

    /* Give back actual size */
    *size = d->transfers[line].count;

    /* Copy payload to data pointer */
#ifdef SDO_DYNAMIC_BUFFER_ALLOCATION
    {
        uint8_t *lineData = d->transfers[line].data;

        if (d->transfers[line].dynamicData && d->transfers[line].dynamicDataSize)
        {
            lineData = d->transfers[line].dynamicData;
        }
        for  ( i = 0 ; i < *size ; i++)
        {
# ifdef CANOPEN_BIG_ENDIAN
            if (d->transfers[line].dataType != visible_string)
                ( (char *) data)[*size - 1 - i] = lineData[i];
            else /* String of bytes. */
                ( (char *) data)[i] = lineData[i];
# else
            ( (char *) data)[i] = lineData[i];
# endif
        }
    }
#else //SDO_DYNAMIC_BUFFER_ALLOCATION
    for  ( i = 0 ; i < *size ; i++)
    {
# ifdef CANOPEN_BIG_ENDIAN
        if (d->transfers[line].dataType != visible_string)
            ( (char *) data)[*size - 1 - i] = d->transfers[line].data[i];
        else /* String of bytes. */
            ( (char *) data)[i] = d->transfers[line].data[i];
# else
        ( (char *) data)[i] = d->transfers[line].data[i];
# endif
    }
#endif //SDO_DYNAMIC_BUFFER_ALLOCATION
    resetSDOLine(d, line);
    return SDO_FINISHED;
}

/*!
 **
 **
 ** @param d
 ** @param nodeId
 ** @param abortCode
 **
 ** @return
 **/
uint8_t getWriteResultNetworkDict(CO_Data *d, uint8_t nodeId, uint32_t *abortCode)
{
    uint8_t line = 0;
    uint8_t err;
    uint8_t CliNbr;
    *abortCode = 0;

    /* First let's find the corresponding SDO client in our OD  */
    CliNbr = getSDOClientFromNodeId(d, nodeId);
    if(CliNbr >= 0xFE)
    {
        return SDO_ABORTED_INTERNAL;
    }

    /* Looking for the line tranfert. */
    err = getSDOLineOnUse(d, CliNbr, SDO_CLIENT, &line);
    if (err)
    {
        MSG_ERR(0x1AF1, "SDO error : No line found for communication with node : ", nodeId);
        return SDO_ABORTED_INTERNAL;
    }
    *abortCode = d->transfers[line].abortCode;
    if (d->transfers[line].state != SDO_FINISHED)
    {
        return d->transfers[line].state;
    }

    resetSDOLine(d, line);
    return SDO_FINISHED;
}
