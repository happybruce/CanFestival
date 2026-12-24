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
#include <stdint.h>
#include "pdo.h"
#include "objacces.h"
#include "canfestival.h"
#include "sysdep.h"
#include "objaccessinternal.h"

/*!
** @file   pdo.c
** @author Edouard TISSERANT and Francis DUPIN
** @date   Tue Jun  5 09:32:32 2007
**
** @brief
**
**
*/

/*!
**
**
** @param d
** @param numPdo The PDO index
** @param pdo pointer to can message to be filled
**
** @return
**/

uint8_t buildPDO(CO_Data *d, uint8_t numPdo, Message *pdo)
{
    uint8_t prp_j = 0x00;
    uint32_t offset = 0x00000000;
    uint8_t mappingCount = READ_UNS8(d->objdict, d->firstIndex->PDO_TRS_MAP + numPdo, 0);

    memset(pdo, 0, sizeof(*pdo));

    pdo->cob_id = (uint16_t) UNS16_LE(READ_UNS32(d->objdict, d->firstIndex->PDO_TRS + numPdo, 1) & 0x7FF);
    pdo->rtr = NOT_A_REQUEST;

    MSG_WAR (0x3009, "  PDO CobId is : ",
            READ_UNS32(d->objdict, d->firstIndex->PDO_TRS + numPdo, 1));
    MSG_WAR (0x300D, "  Number of objects mapped : ", mappingCount);

    do
    {
        uint8_t dataType;            /* Unused */
        uint8_t tmp[] = { 0, 0, 0, 0, 0, 0, 0, 0 };  /* temporary space to hold bits */



        /* pointer fo the var which holds the mapping parameter of an mapping entry  */
        uint32_t mappingParameter = READ_UNS32(d->objdict, d->firstIndex->PDO_TRS_MAP + numPdo, prp_j + 1);
        uint16_t index = (uint16_t) (mappingParameter >> 16);
        uint32_t Size = (uint32_t) (mappingParameter & (uint32_t) 0x000000FF);     /* Size in bits */

        /* get variable only if Size != 0 and Size is lower than remaining bits in the PDO */
        if (Size && ((offset + Size) <= 64))
        {
            uint32_t ByteSize = 1 + ((Size - 1) >> 3);        /*1->8 => 1 ; 9->16 => 2, ... */
            uint8_t subIndex =
                (uint8_t) (((mappingParameter) >> (uint8_t) 8) & (uint32_t) 0x000000FF);

            MSG_WAR (0x300F, "  got mapping parameter : ", mappingParameter);
            MSG_WAR (0x3050, "    at index : ", d->objdict[d->firstIndex->PDO_TRS_MAP].index);
            MSG_WAR (0x3051, "    sub-index : ", prp_j + 1);

            if (getODentry (d, index, subIndex, tmp, &ByteSize, &dataType, 0) !=
                OD_SUCCESSFUL)
            {
                MSG_ERR (0x1013,
                        " Couldn't find mapped variable at index-subindex-size : ",
                        (uint32_t) (mappingParameter));
                return 0xFF;
            }
            /* copy bit per bit in little endian */
            CopyBits ((uint8_t) Size, ((uint8_t *) tmp), 0, 0,
                        (uint8_t *) & pdo->data[offset >> 3], (uint8_t)(offset % 8), 0);

            offset += Size;
        }
        prp_j++;
    }
    while (prp_j < mappingCount);

    if (offset == 0)
    {
        pdo->len = 0;
    }
    else
    {
        pdo->len = (uint8_t)(1 + ((offset - 1) >> 3));
    }

    MSG_WAR (0x3015, "  End scan mapped variable", 0);

    return 0;
}

/*!
**
**
** @param d
** @param RPDOIndex
**
** @return
**/
uint8_t
sendPDOrequest (CO_Data *d, uint16_t RPDOIndex)
{
    uint16_t offset = d->firstIndex->PDO_RCV;
    uint16_t lastIndex = d->lastIndex->PDO_RCV;

    if (!d->CurrentCommunicationState.csPDO)
    {
        return 0;
    }

  /* Sending the request only if the cobid have been found on the PDO
     receive */
  /* part dictionary */

  MSG_WAR (0x3930, "sendPDOrequest RPDO Index : ", RPDOIndex);

    if (offset && RPDOIndex >= 0x1400)
    {
        offset += RPDOIndex - 0x1400;
        if (offset <= lastIndex)
        {
            /* get the CobId */
            unsigned short cobId = (unsigned short)READ_UNS32(d->objdict, offset, 1);

            MSG_WAR (0x3930, "sendPDOrequest cobId is : ", cobId);
            {
                Message pdo;
                pdo.cob_id = UNS16_LE(cobId);
                pdo.rtr = REQUEST;
                pdo.len = 0;
                return canSend (d->canHandle, &pdo);
            }
        }
    }
    MSG_ERR (0x1931, "sendPDOrequest : RPDO Index not found : ", RPDOIndex);
    return 0xFF;
}


/*!
**
**
** @param d
** @param m
**
** @return
**/
uint8_t
proceedPDO(CO_Data *d, Message *m)
{
    // uint8_t numPdo = 0; /* Number of  */
    // uint8_t numMap = 0; /* Number of the mapped varable */
    /* pointer to the var which is mapped to a pdo... */
    /* pointer fo the var which holds the mapping parameter of an
        mapping entry */
    // uint8_t offset = 0;
    // uint32_t objDict = 0;

    MSG_WAR (0x3935, "proceedPDO, cobID : ", (UNS16_LE(m->cob_id) & 0x7ff));

    if (m->rtr == NOT_A_REQUEST) // Get a RPDO
    {
        uint8_t numRPDO = 0; // Number of the RPDO currently processed
        uint16_t currentCommIdx = d->firstIndex->PDO_RCV;
        uint16_t lastCommIndex = d->lastIndex->PDO_RCV;

        if (currentCommIdx)
        {
            while (currentCommIdx <= lastCommIndex) // Populate of all RPDOs stored in the objects dictionary
            {
                if (READ_UNS32(d->objdict, currentCommIdx, 1) == UNS16_LE(m->cob_id)) // received cobId match
                {
                    /* The cobId is recognized */
                    MSG_WAR (0x3936, "cobId found at index ", currentCommIdx);

                    numRPDO = currentCommIdx - d->firstIndex->PDO_RCV;

                    /* The cobId of the message received has been found in the dictionnary. */
                    uint16_t currentMapIdx = d->firstIndex->PDO_RCV_MAP + numRPDO;

                    uint8_t offset = 0;
                    uint8_t numMap = 0;
                    while (numMap < READ_UNS8(d->objdict, currentMapIdx, 0))
                    {
                        // Return an error if the mapping parameter is invalid
                        if (IS_NULL(d->objdict, currentMapIdx, numMap + 1))
                        {
                            MSG_ERR (0x1937, "Couldn't get RPDO mapping parameter : ", numMap + 1);
                            return 0xFF;
                        }

                        uint32_t mappingParameter = READ_UNS32(d->objdict, currentMapIdx, numMap + 1);
                        /* Get the addresse of the mapped variable. */
                        /* detail of *pMappingParameter : */
                        /* The 16 hight bits contains the index, the medium 8 bits
                        contains the subindex, */
                        /* and the lower 8 bits contains the size of the mapped
                        variable. */

                        uint8_t bitSize = (uint8_t) (mappingParameter & (uint32_t) 0x000000FF);

                        /* set variable only if bitSize != 0 and
                        * bitSize is lower than remaining bits in the PDO */
                        if (bitSize && ((offset + bitSize) <= (m->len << 3)))
                        {
                            uint8_t tmp[] = { 0, 0, 0, 0, 0, 0, 0, 0 };
                            /* copy bit per bit in little endian */
                            CopyBits (bitSize, (uint8_t *) & m->data[offset >> 3],
                                    offset % 8, 0, ((uint8_t *) tmp), 0, 0);
                            /*1->8 => 1 ; 9->16 =>2, ... */
                            uint32_t ByteSize = (uint32_t)(1 + ((bitSize - 1) >> 3));

                            uint32_t ret = setODentry (d, (uint16_t) (mappingParameter >> 16),
                                                        (uint8_t) ((mappingParameter >> 8) & 0xFF),
                                                        tmp, &ByteSize, 0);

                            if (ret != OD_SUCCESSFUL)
                            {
                                MSG_ERR (0x1938, "error accessing to the mapped var : ", numMap + 1);
                                MSG_WAR (0x2939, "         Mapped at index : ", mappingParameter >> 16);
                                MSG_WAR (0x2940, "                subindex : ", (mappingParameter >> 8) & 0xFF);
                                return 0xFF;
                            }

                            MSG_WAR (0x3942, "Variable updated by PDO cobid : ", UNS16_LE(m->cob_id));
                            MSG_WAR (0x3943, "         Mapped at index : ", mappingParameter >> 16);
                            MSG_WAR (0x3944, "                subindex : ", (mappingParameter >> 8) & 0xFF);

                            offset += bitSize;
                        }

                        numMap++;
                    }  /* end loop while on mapped variables */

                    if (d->RxPDO_EventTimers)
                    {
                        TIMEVAL EventTimerDuration = READ_UNS16(d->objdict, currentCommIdx, 5);
                        if(EventTimerDuration)
                        {
                            DelAlarm (d->RxPDO_EventTimers[numRPDO]);
                            d->RxPDO_EventTimers[numRPDO] = SetAlarm (d, numRPDO, d->RxPDO_EventTimers_Handler,
                            MS_TO_TIMEVAL (EventTimerDuration), 0);
                        }
                    }

                    return 0; // End of processing, return success
                }
                else // received cobId does not match, check next PDO
                {
                    currentCommIdx++;
                }
            }

        }
    }
    else if (m->rtr == REQUEST) // Send a TPDO
    {
        MSG_WAR (0x3946, "Receive a PDO request cobId : ", UNS16_LE(m->cob_id));
        uint16_t currentCommIdx = d->firstIndex->PDO_TRS;
        uint16_t lastCommIndex = d->lastIndex->PDO_TRS;
        uint8_t numTPDO = 0; // Number of the TPDO currently processed

        if (currentCommIdx)
        {
            /* populate of all PDO stored in the objects dictionary */
            while (currentCommIdx <= lastCommIndex)
            {
                if (READ_UNS32(d->objdict, currentCommIdx, 1) == UNS16_LE(m->cob_id))
                {
                    numTPDO = currentCommIdx - d->firstIndex->PDO_TRS;

                    uint8_t transmissionType = READ_UNS8(d->objdict, currentCommIdx, 2);
                    /* If PDO is to be sampled and send on RTR, do it */
                    if (transmissionType == TRANS_RTR)
                    {
                        Message pdo;
                        if (buildPDO(d, numTPDO, &pdo))
                        {
                            MSG_ERR(0x1948, " Couldn't build TPDO number : ", numTPDO);
                            return 0xFF;
                        }
                        canSend(d->canHandle, &pdo);
                        return 0;
                    }
                    /* RTR_SYNC means data prepared at SYNC, transmitted on RTR */
                    else if (transmissionType == TRANS_RTR_SYNC)
                    {
                        if (d->PDO_status[numTPDO].
                            transmit_type_parameter & PDO_RTR_SYNC_READY)
                        {
                            /* Data ready, just send */
                            canSend(d->canHandle, &(d->PDO_status[numTPDO].last_message));
                            return 0;
                        }
                        else
                        {
                            /* if SYNC did never occur, transmit current data */
                            /* DS301 do not tell what to do in such a case... */
                            MSG_ERR (0x1947, "Not ready RTR_SYNC TPDO send current data : ", UNS16_LE(m->cob_id));
                            // status = state5;
                            Message pdo;
                            if (buildPDO(d, numTPDO, &pdo))
                            {
                                MSG_ERR(0x1948, " Couldn't build TPDO number : ", numTPDO);
                                return 0xFF;
                            }
                            canSend(d->canHandle, &pdo);
                            return 0;
                        }
                    }
                    else if (transmissionType == TRANS_EVENT_PROFILE ||
                             transmissionType == TRANS_EVENT_SPECIFIC)
                    {
                        /* Zap all timers and inhibit flag */
                        d->PDO_status[numTPDO].event_timer =
                            DelAlarm (d->PDO_status[numTPDO].event_timer);
                        d->PDO_status[numTPDO].inhibit_timer =
                            DelAlarm (d->PDO_status[numTPDO].inhibit_timer);
                        d->PDO_status[numTPDO].transmit_type_parameter &=
                            ~PDO_INHIBITED;

                        /* Call  PDOEventTimerAlarm for this TPDO,
                            * this will trigger emission et reset timers */
                        PDOEventTimerAlarm (d, numTPDO);
                        return 0;
                    }
                    else
                    {
                        /* The requested PDO is not to send on request. So, does nothing. */
                        MSG_WAR (0x2947, "PDO is not to send on request : ", UNS16_LE(m->cob_id));
                        return 0xFF;
                    }
                }
                else
                {
                    currentCommIdx++;
                }
            }
        }
    } /* end if Requete */

    return 0;
}

/*!
**
**
** @param NbBits
** @param SrcByteIndex
** @param SrcBitIndex
** @param SrcBigEndian
** @param DestByteIndex
** @param DestBitIndex
** @param DestBigEndian
**/
void
CopyBits (uint8_t NbBits, uint8_t *SrcByteIndex, uint8_t SrcBitIndex,
          uint8_t SrcBigEndian, uint8_t *DestByteIndex, uint8_t DestBitIndex,
          uint8_t DestBigEndian)
{
    /* This loop copy as many bits that it can each time, crossing */
    /* successively bytes */
    // boundaries from LSB to MSB.
    while (NbBits > 0)
    {
        /* Bit missalignement between src and dest */
        int8_t Vect = DestBitIndex - SrcBitIndex;

        /* We can now get src and align it to dest */
        uint8_t Aligned =
            (uint8_t)(Vect > 0 ? *SrcByteIndex << Vect : *SrcByteIndex >> -Vect);

        /* Compute the nb of bit we will be able to copy */
        uint8_t BoudaryLimit = (Vect > 0 ? 8 - DestBitIndex : 8 - SrcBitIndex);
        uint8_t BitsToCopy = BoudaryLimit > NbBits ? NbBits : BoudaryLimit;

        /* Create a mask that will serve in: */
        uint8_t Mask = (uint8_t)
            ((0xff << (DestBitIndex + BitsToCopy)) |
            (0xff >> (8 - DestBitIndex)));

        /* - Filtering src */
        uint8_t Filtered = (uint8_t)(Aligned & ~Mask);

        /* - and erase bits where we write, preserve where we don't */
        *DestByteIndex &= Mask;

        /* Then write. */
        *DestByteIndex |= Filtered;

        /*Compute next time cursors for src */
        if ((SrcBitIndex += BitsToCopy) > 7)      /* cross boundary ? */
        {
            SrcBitIndex = 0;      /* First bit */
            SrcByteIndex += (SrcBigEndian ? -1 : 1);      /* Next byte */
        }


        /*Compute next time cursors for dest */
        if ((DestBitIndex += BitsToCopy) > 7)
        {
            DestBitIndex = 0;     /* First bit */
            DestByteIndex += (DestBigEndian ? -1 : 1);    /* Next byte */
        }

        /*And decrement counter. */
        NbBits -= BitsToCopy;
    }

}

static void sendPdo(CO_Data *d, uint32_t pdoNum, Message *pdo)
{
    /*store_as_last_message */
    d->PDO_status[pdoNum].last_message = *pdo;
    MSG_WAR (0x396D, "sendPDO cobId :", UNS16_LE(pdo->cob_id));
    MSG_WAR (0x396E, "     Nb octets  : ", pdo->len);

    canSend (d->canHandle, pdo);
}


/*!
**
**
** @param d
**
** @return
**/

uint8_t
sendPDOevent (CO_Data *d)
{
    /* Calls _sendPDOevent specifying it is not a sync event */
    return _sendPDOevent (d, 0);
}

uint8_t
sendOnePDOevent (CO_Data *d, uint8_t pdoNum)
{
    uint16_t offsetObjdict;
    Message pdo;
    if (!d->CurrentCommunicationState.csPDO ||
        (d->PDO_status[pdoNum].transmit_type_parameter & PDO_INHIBITED))
    {
        return 0;
    }

    offsetObjdict = (uint16_t) (d->firstIndex->PDO_TRS + pdoNum);

    if (READ_UNS32(d->objdict, offsetObjdict, 1) & 0x80000000)
    {
        return 0;
    }

    MSG_WAR (0x3968, "  PDO is on EVENT. Trans type : ", READ_UNS8(d->objdict, offsetObjdict, 2));

    memset(&pdo, 0, sizeof(pdo));
    if (buildPDO (d, pdoNum, &pdo))
    {
        MSG_ERR (0x3907, " Couldn't build TPDO number : ",
                pdoNum);
        return 0;
    }

    /*Compare new and old PDO */
    if (d->PDO_status[pdoNum].last_message.cob_id == pdo.cob_id
        && d->PDO_status[pdoNum].last_message.len == pdo.len
        && memcmp(d->PDO_status[pdoNum].last_message.data,
					pdo.data, 8) == 0
    )
    {
        /* No changes -> go to next pdo */
        return 0;
    }
    else
    {

        TIMEVAL EventTimerDuration;
        TIMEVAL InhibitTimerDuration;

        MSG_WAR (0x306A, "Changes TPDO number : ", pdoNum);
        /* Changes detected -> transmit message */
        EventTimerDuration = READ_UNS16(d->objdict, offsetObjdict, 5);
        InhibitTimerDuration = READ_UNS16(d->objdict, offsetObjdict, 3);

        /* Start both event_timer and inhibit_timer */
        if (EventTimerDuration)
        {
            DelAlarm (d->PDO_status[pdoNum].event_timer);
            d->PDO_status[pdoNum].event_timer =
                SetAlarm (d, pdoNum, &PDOEventTimerAlarm,
                        MS_TO_TIMEVAL (EventTimerDuration), 0);
        }

        if (InhibitTimerDuration)
        {
            DelAlarm (d->PDO_status[pdoNum].inhibit_timer);
            d->PDO_status[pdoNum].inhibit_timer =
                SetAlarm (d, pdoNum, &PDOInhibitTimerAlarm,
                        US_TO_TIMEVAL (InhibitTimerDuration *
                                        100), 0);
            /* and inhibit TPDO */
            d->PDO_status[pdoNum].transmit_type_parameter |=
                PDO_INHIBITED;
        }

        sendPdo(d, pdoNum, &pdo);
    }
    return 1;
}

void
PDOEventTimerAlarm (CO_Data *d, uint32_t pdoNum)
{
    /* This is needed to avoid deletion of re-attribuated timer */
    d->PDO_status[pdoNum].event_timer = TIMER_NONE;
    /* force emission of PDO by artificially changing last emitted */
    d->PDO_status[pdoNum].last_message.cob_id = 0;
    sendOnePDOevent (d, (uint8_t) pdoNum);
}

void
PDOInhibitTimerAlarm (CO_Data *d, uint32_t pdoNum)
{
    /* This is needed to avoid deletion of re-attribuated timer */
    d->PDO_status[pdoNum].inhibit_timer = TIMER_NONE;
    /* Remove inhibit flag */
    d->PDO_status[pdoNum].transmit_type_parameter &= ~PDO_INHIBITED;
    sendOnePDOevent (d, (uint8_t) pdoNum);
}

void
_RxPDO_EventTimers_Handler(CO_Data *d, uint32_t pdoNum)
{
	(void)d;
	(void)pdoNum;
}

/*!
**
**
** @param d
** @param isSyncEvent
**
** @return
**/

uint8_t
_sendPDOevent (CO_Data *d, uint8_t isSyncEvent)
{
    uint8_t pdoNum = 0x00;           /* number of the actual processed pdo-nr. */
    uint8_t status = state3;
    uint16_t offsetObjdict = d->firstIndex->PDO_TRS;
    uint16_t offsetObjdictMap = d->firstIndex->PDO_TRS_MAP;
    uint16_t lastIndex = d->lastIndex->PDO_TRS;

    if (!d->CurrentCommunicationState.csPDO)
    {
        return 0;
    }


    /* study all PDO stored in the objects dictionary */
    if (offsetObjdict)
    {
        Message pdo;/* = Message_Initializer;*/
        memset(&pdo, 0, sizeof(pdo));
        while (offsetObjdict <= lastIndex)
        {
            switch (status)
            {
            case state3:
                if ( /* bSubCount always 5 with objdictedit -> check disabled */
                     /*d->objdict[offsetObjdict].bSubCount < 5 ||*/
                     /* check if TPDO is not valid */
                    READ_UNS32(d->objdict, offsetObjdict, 1) & 0x80000000)
                {
                    MSG_WAR (0x3960, "Not a valid PDO ", 0x1800 + pdoNum);
                    /*Go next TPDO */
                    status = state11;
                    break;
                }

                /* get the PDO transmission type */
                uint8_t transmissionType = READ_UNS8(d->objdict, offsetObjdict, 2);
                MSG_WAR (0x3962, "Reading PDO at index : ", 0x1800 + pdoNum);

                /* check if transmission type is SYNCRONOUS */
                /* message transmited every n SYNC with n=TransmissionType */
                if (isSyncEvent &&
                    transmissionType >= TRANS_SYNC_MIN &&
                    transmissionType <= TRANS_SYNC_MAX &&
                    (++d->PDO_status[pdoNum].transmit_type_parameter ==
                    transmissionType))
                {
                    /*Reset count of SYNC */
                    d->PDO_status[pdoNum].transmit_type_parameter = 0;
                    MSG_WAR (0x3964, "  PDO is on SYNCHRO. Trans type : ",
                            transmissionType);
                    memset(&pdo, 0, sizeof(pdo));
                    /*{
                        Message msg_init = Message_Initializer;
                        pdo = msg_init;
                    }*/
                    if (buildPDO (d, pdoNum, &pdo))
                    {
                        MSG_ERR (0x1906, " Couldn't build TPDO number : ",
                                pdoNum);
                        status = state11;
                        break;
                    }
                    status = state5;
                    /* If transmission RTR, with data sampled on SYNC */
                }
                else if (isSyncEvent && transmissionType == TRANS_RTR_SYNC)
                {
                    if (buildPDO(d, pdoNum, &d->PDO_status[pdoNum].last_message))
                    {
                        MSG_ERR (0x1966, " Couldn't build TPDO number : ",
                                pdoNum);
                        d->PDO_status[pdoNum].transmit_type_parameter &= (~PDO_RTR_SYNC_READY);
                    }
                    else
                    {
                        d->PDO_status[pdoNum].transmit_type_parameter |= PDO_RTR_SYNC_READY;
                    }
                    status = state11;
                    break;
                    /* If transmission on Event and not inhibited, check for changes */
                }
                else if ( (isSyncEvent && transmissionType == TRANS_SYNC_ACYCLIC)
                     ||
                     (!isSyncEvent && (transmissionType == TRANS_EVENT_PROFILE || transmissionType == TRANS_EVENT_SPECIFIC)
                       && !(d->PDO_status[pdoNum].transmit_type_parameter & PDO_INHIBITED)))
                {
                    sendOnePDOevent(d, pdoNum);
                    status = state11;
                }
                else
                {
                    MSG_WAR (0x306C,
                            "  PDO is not on EVENT or synchro or not at this SYNC. Trans type : ",
                            transmissionType);
                    status = state11;
                }
                break;

            case state5:       /*Send the pdo */
                sendPdo(d, pdoNum, &pdo);
                status = state11;
                break;

            case state11:      /*Go to next TPDO */
                pdoNum++;
                offsetObjdict++;
                offsetObjdictMap++;
                MSG_WAR (0x3970, "next pdo index : ", pdoNum);
                status = state3;
                break;

            default:
                MSG_ERR (0x1972, "Unknown state has been reached :", status);
                return 0xFF;
            }                   /* end switch case */

        }                       /* end while */
    }
    return 0;
}

/*!
**
**
** @param d
** @param OD_entry
** @param bSubindex
** @return always 0
**/

uint32_t
TPDO_Communication_Parameter_Callback (CO_Data *d,
                                       uint16_t wIndex,
                                       uint8_t bSubindex)
{
    /* If PDO are actives */
    if (d->CurrentCommunicationState.csPDO)
    {
        switch (bSubindex)
        {
        case 2:                  /* Changed transmition type */
        case 3:                  /* Changed inhibit time */
        case 5:                  /* Changed event time */
        {
            const indextable *TPDO_com = d->objdict + d->firstIndex->PDO_TRS;

            uint32_t errorCode;
            ODCallback_t* callback;
            const indextable *OD_entry = scanIndexOD (d, wIndex, &errorCode, &callback);
            uint8_t numPdo = (uint8_t) (OD_entry - TPDO_com);    /* number of the actual processed pdo-nr. */

            /* Zap all timers and inhibit flag */
            d->PDO_status[numPdo].event_timer =
                DelAlarm (d->PDO_status[numPdo].event_timer);
            d->PDO_status[numPdo].inhibit_timer =
                DelAlarm (d->PDO_status[numPdo].inhibit_timer);
            d->PDO_status[numPdo].transmit_type_parameter = 0;
            /* Call  PDOEventTimerAlarm for this TPDO, this will trigger emission et reset timers */
            PDOEventTimerAlarm (d, numPdo);
            return 0;
        }

        default:                 /* other subindex are ignored */
            break;
        }
    }

    return 0;
}

void
PDOInit (CO_Data *d)
{
    /* For each TPDO mapping parameters */
    uint16_t pdoIndex = 0x1800;      /* OD index of TDPO */

    uint16_t offsetObjdict = d->firstIndex->PDO_TRS;
    uint16_t lastIndex = d->lastIndex->PDO_TRS;
    if (offsetObjdict)
    {
        while (offsetObjdict <= lastIndex)
        {
            /* Assign callbacks to sensible TPDO mapping subindexes */
            uint32_t errorCode;
            ODCallback_t *CallbackList;
            /* Find callback list */
            scanIndexOD (d, pdoIndex, &errorCode, &CallbackList);
            if (errorCode == OD_SUCCESSFUL && CallbackList)
            {
                /*Assign callbacks to corresponding subindex */
                /* Transmission type */
                CallbackList[2] = &TPDO_Communication_Parameter_Callback;
                /* Inhibit time */
                CallbackList[3] = &TPDO_Communication_Parameter_Callback;
                /* Event timer */
                CallbackList[5] = &TPDO_Communication_Parameter_Callback;
            }
            pdoIndex++;
            offsetObjdict++;
        }
    }

    /* Trigger a non-sync event */
    _sendPDOevent (d, 0);
}

void
PDOStop (CO_Data *d)
{
    /* For each TPDO mapping parameters */
    uint8_t pdoNum = 0x00;           /* number of the actual processed pdo-nr. */
    uint16_t offsetObjdict = d->firstIndex->PDO_TRS;
    uint16_t lastIndex = d->lastIndex->PDO_TRS;
    if (offsetObjdict)
    {
        while (offsetObjdict <= lastIndex)
        {
            /* Delete TPDO timers */
            d->PDO_status[pdoNum].event_timer =
            DelAlarm (d->PDO_status[pdoNum].event_timer);
            d->PDO_status[pdoNum].inhibit_timer =
            DelAlarm (d->PDO_status[pdoNum].inhibit_timer);
            /* Reset transmit type parameter */
            d->PDO_status[pdoNum].transmit_type_parameter = 0;
            d->PDO_status[pdoNum].last_message.cob_id = 0;
            pdoNum++;
            offsetObjdict++;
        }
    }
}

void
PDOEnable (CO_Data *d, uint8_t pdoNum)
{
    uint16_t offsetObjdict;
    if(!d->firstIndex->PDO_TRS)
        return;
    offsetObjdict = (uint16_t) (d->firstIndex->PDO_TRS + pdoNum);
    WRITE_UNS32(d->objdict, offsetObjdict, 1, READ_UNS32(d->objdict, offsetObjdict, 1) & ~0x80000000);
}

void
PDODisable (CO_Data *d, uint8_t pdoNum)
{
    uint16_t offsetObjdict;
    if(!d->firstIndex->PDO_TRS)
        return;
    offsetObjdict = (uint16_t) (d->firstIndex->PDO_TRS + pdoNum);
    WRITE_UNS32(d->objdict, offsetObjdict, 1, READ_UNS32(d->objdict, offsetObjdict, 1) | 0x80000000);
}

