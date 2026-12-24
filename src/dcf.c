/*
  This file is part of CanFestival, a library implementing CanOpen
  Stack.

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
  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307
  USA
*/


/**
** @file   dcf.c
** @author Edouard TISSERANT and Francis DUPIN
** @date   Mon Jun  4 17:06:12 2007
**
** @brief Concise DCF processing helpers.
**
**
*/

#include <stdint.h>
#include "dcf.h"
#include "nmtMaster.h"
#include "sysdep.h"
#include "objaccessinternal.h"

typedef struct {
    uint16_t Index;
    uint8_t Subindex;
    uint32_t Size;
    uint8_t *Data;
} dcf_entry_t;

void SaveNode(CO_Data *d, uint8_t nodeId);
static uint8_t read_consise_dcf_next_entry(CO_Data *d, uint8_t nodeId);
static uint8_t write_consise_dcf_next_entry(CO_Data *d, uint8_t nodeId);
uint8_t init_consise_dcf(CO_Data *d, uint8_t nodeId);




void start_node(CO_Data *d, uint8_t nodeId)
{
    /* Ask slave node to go in operational mode */
    masterSendNMTstateChange(d, nodeId, NMT_Start_Node);
    d->NMTable[nodeId] = Connecting;
}

/**
** @brief Function to be called from post_SlaveBootup
**
** @param d
** @param nodeId
*/
uint8_t check_and_start_node(CO_Data *d, uint8_t nodeId)
{
    if(d->dcf_status != DCF_STATUS_INIT)
    {
        return 0;
    }

    /* Search whether nodeId is already in a valid SDO client range */
    uint16_t offset = d->firstIndex->SDO_CLT;
    uint16_t lastIndex = d->lastIndex->SDO_CLT;
    uint8_t CliNbr = 0;
    uint8_t SDOfound = 0;
    while (offset <= lastIndex)
    {
        if (d->objdict[offset].bSubCount <= 3)
        {
            MSG_ERR(0x1A00, "Subindex 3 not found at index ", 0x1280 + CliNbr);
            return 3;
        }
        /* looking for the server nodeId */
        uint8_t nodeIdServer = READ_UNS8(d->objdict, offset, 3);

        if(nodeIdServer == nodeId)
        {
            SDOfound = 1;
            break;
        }
        offset++;
        CliNbr++;
    } /* end while */

    if (SDOfound == 0) // Not found, set the first SDO client as available
    {
        if(d->firstIndex->SDO_CLT)
        {
            WRITE_UNS32(d->objdict, d->firstIndex->SDO_CLT, 1, 0x600 + nodeId);
            WRITE_UNS32(d->objdict, d->firstIndex->SDO_CLT, 2, 0x580 + nodeId);
            WRITE_UNS8(d->objdict, d->firstIndex->SDO_CLT, 3, nodeId);
        }
        else
        {
            return 3;
        }
    }

    if((init_consise_dcf(d, nodeId) == 0) || (read_consise_dcf_next_entry(d, nodeId) == 0))
    {
        start_node(d, nodeId);
        return 1;
    }

    d->dcf_status = DCF_STATUS_READ_CHECK;
    return 2;
}

/**
** @brief Start the nodeId slave and look for other nodes waiting to be started
**        If nodeId is 0 the start node is not done
** @param d
** @param nodeId
*/
void start_and_seek_node(CO_Data *d, uint8_t nodeId)
{
    uint8_t node;
    if(nodeId)
    {
        start_node(d,nodeId);
    }

    for(node = 0 ; node < NMT_MAX_NODE_ID ; node++)
    {
        if(d->NMTable[node] != Initialisation)
        {
            continue;
        }

        if(check_and_start_node(d, node) == 2)
        {
            return;
        }
    }
    d->dcf_status = DCF_STATUS_INIT;
}

/**
**
**
** @param d
** @param nodeId
*/
static void CheckSDOAndContinue(CO_Data *d, uint8_t nodeId)
{
    uint32_t abortCode = 0;
    uint8_t buf[4], match = 0;
    uint32_t size=4;
    if(d->dcf_status == DCF_STATUS_READ_CHECK)
    {
        if(getReadResultNetworkDict(d, nodeId, buf, &size, &abortCode) != SDO_FINISHED)
            goto dcferror;

        /* Check if data received match the DCF */
        if(size == d->dcf_size)
        {
            match = 1;
            while(size--)
            {
                if(buf[size] != d->dcf_data[size])
                {
                    match = 0;
                }
            }
        }

        if(match)
        {
            if(read_consise_dcf_next_entry(d, nodeId) == 0)
            {
                start_and_seek_node(d, nodeId);
            }
        }
        else
        { /* Data received does not match : start rewriting all */
            if((init_consise_dcf(d, nodeId) == 0) || (write_consise_dcf_next_entry(d, nodeId) == 0))
                goto dcferror;

            d->dcf_status = DCF_STATUS_WRITE;
        }
    }
    else if(d->dcf_status == DCF_STATUS_WRITE)
    {
        if(getWriteResultNetworkDict(d, nodeId, &abortCode) != SDO_FINISHED)
            goto dcferror;

        if(write_consise_dcf_next_entry(d, nodeId) == 0)
        {
#ifdef DCF_SAVE_NODE
            SaveNode(d, nodeId);
            d->dcf_status = DCF_STATUS_SAVED;
#else //DCF_SAVE_NODE
            d->dcf_status = DCF_STATUS_INIT;
           start_and_seek_node(d,nodeId);
#endif //DCF_SAVE_NODE
        }
    }
    else if(d->dcf_status == DCF_STATUS_SAVED)
    {
        if(getWriteResultNetworkDict(d, nodeId, &abortCode) != SDO_FINISHED)
            goto dcferror;

        masterSendNMTstateChange(d, nodeId, NMT_Reset_Node);
        d->dcf_status = DCF_STATUS_INIT;
        d->NMTable[nodeId] = Unknown_state;
    }
    return;

dcferror:
    MSG_ERR(0x1A01, "SDO error in consise DCF", abortCode);
    MSG_WAR(0x2A02, "slave node : ", nodeId);
    resetClientSDOLineFromNodeId(d, nodeId);
    d->NMTable[nodeId] = Unknown_state;
    d->dcf_status = DCF_STATUS_INIT;
    start_and_seek_node(d,0);
}

/**
**
**
** @param d
** @param nodeId
**
** @return
*/
uint8_t init_consise_dcf(CO_Data *d, uint8_t nodeId)
{
    /* Fetch DCF OD entry */
    uint32_t errorCode;
    ODCallback_t *Callback;
    d->dcf_odentry = (*d->scanIndexOD)(0x1F22, &errorCode, &Callback);

    /* If DCF entry do not exist... Nothing to do.*/
    if (errorCode != OD_SUCCESSFUL) goto DCF_finish;
    /* Fix DCF table overflow */
    if(nodeId > d->dcf_odentry->bSubCount) goto DCF_finish;
    /* If DCF empty... Nothing to do */
    if(! d->dcf_odentry->pSubindex[nodeId].size) goto DCF_finish;

    d->dcf_cursor = ((uint8_t*)d->dcf_odentry->pSubindex[nodeId].pObject) + 4;
    d->dcf_entries_count = 0;
    d->dcf_status = DCF_STATUS_INIT;
    return 1;

DCF_finish:
    return 0;
}

uint8_t get_next_DCF_data(CO_Data *d, dcf_entry_t *dcf_entry, uint8_t nodeId)
{
    uint8_t* dcfend;
    uint32_t dcf_header;
    uint32_t nb_entries;
    uint32_t szData;
    uint8_t* dcf;

    if(!d->dcf_odentry)
    {
        return 0;
    }

    if(nodeId > d->dcf_odentry->bSubCount)
    {
        return 0;
    }

    szData = d->dcf_odentry->pSubindex[nodeId].size;
    if (szData < sizeof(uint32_t))
    {
        return 0;
    }

    dcf = (uint8_t*)d->dcf_odentry->pSubindex[nodeId].pObject;
    memcpy(&dcf_header, dcf, sizeof(uint32_t));
    nb_entries = UNS32_LE(dcf_header);
    dcfend = dcf + szData;
    if((uint8_t*)d->dcf_cursor + 7 < (uint8_t*)dcfend && d->dcf_entries_count < nb_entries)
    {
    /* DCF data may not be 32/16b aligned,
    * we cannot directly dereference d->dcf_cursor
    * as uint16_t or uint32_t
    * Do it byte per byte taking care on endianess*/
#ifdef CANOPEN_BIG_ENDIAN
        dcf_entry->Index = *(d->dcf_cursor++) << 8 |
	                   *(d->dcf_cursor++);
#else
        memcpy(&dcf_entry->Index, d->dcf_cursor,2);
            d->dcf_cursor+=2;
#endif

        dcf_entry->Subindex = *(d->dcf_cursor++);

#ifdef CANOPEN_BIG_ENDIAN
        dcf_entry->Size = *(d->dcf_cursor++) << 24 |
                          *(d->dcf_cursor++) << 16 |
                          *(d->dcf_cursor++) << 8 |
                          *(d->dcf_cursor++);
#else
        memcpy(&dcf_entry->Size, d->dcf_cursor,4);
        d->dcf_cursor+=4;
#endif

    // if ((uint32_t)(dcfend - d->dcf_cursor) < dcf_entry->Size)
    // {
    //     return 0;
    // }

        d->dcf_data = dcf_entry->Data = d->dcf_cursor;
        d->dcf_size = dcf_entry->Size;
        d->dcf_cursor += dcf_entry->Size;
        d->dcf_entries_count++;
        return 1;
    }
    return 0;
}

static uint8_t write_consise_dcf_next_entry(CO_Data *d, uint8_t nodeId)
{
    uint8_t Ret;
    dcf_entry_t dcf_entry;
    if(!get_next_DCF_data(d, &dcf_entry, nodeId))
    {
        return 0;
    }

    Ret = writeNetworkDictCallBackAI(d, /* CO_Data *d*/
                    nodeId, /* uint8_t nodeId*/
                    dcf_entry.Index, /* uint16_t index*/
                    dcf_entry.Subindex, /* uint8_t subindex*/
                    dcf_entry.Size, /* uint32_t count*/
                    0, /* uint8_t dataType*/
                    dcf_entry.Data,/* void *data*/
                    CheckSDOAndContinue,/* Callback*/
                    0,   /* no endianize*/
                    0); /* no block mode */
    if(Ret)
    {
        MSG_ERR(0x1A02, "Error writeNetworkDictCallBackAI", Ret);
    }
    return 1;
}

static uint8_t read_consise_dcf_next_entry(CO_Data *d, uint8_t nodeId)
{
    uint8_t Ret;
    dcf_entry_t dcf_entry;
    if(!get_next_DCF_data(d, &dcf_entry, nodeId))
        return 0;
    Ret = readNetworkDictCallbackAI(d, /* CO_Data *d*/
                   nodeId, /* uint8_t nodeId*/
                   dcf_entry.Index, /* uint16_t index*/
                   dcf_entry.Subindex, /* uint8_t subindex*/
                   0, /* uint8_t dataType*/
                   CheckSDOAndContinue,/* Callback*/
                   0); /* no block mode */
    if(Ret)
    {
        MSG_ERR(0x1A03,"Error readNetworkDictCallbackAI",Ret);
    }
    return 1;
}

void SaveNode(CO_Data *d, uint8_t nodeId)
{
    uint8_t Ret;
    uint32_t data=0x65766173;
    Ret = writeNetworkDictCallBackAI(d, /* CO_Data *d*/
                    nodeId, /* uint8_t nodeId*/
                    0x1010, /* uint16_t index*/
                    1, /* uint8_t subindex*/
                    4, /* uint8_t count*/
                    0, /* uint8_t dataType*/
                    (void *)&data,/* void *data*/
                    CheckSDOAndContinue,/* Callback*/
                    0,   /* no endianize*/
                    0); /* no block mode */
    if(Ret)
    {
        MSG_ERR(0x1A04,"Error writeNetworkDictCallBackAI",Ret);
    }
}
