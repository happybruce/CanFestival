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

/** @defgroup pdo Process Data Object (PDO)
 *  PDO is a communication object defined by the PDO communication parameter and PDO mapping parameter objects.
 *  It is an unconfirmed communication service without protocol overhead.
 *  @ingroup comobj
 */

#ifndef __CANFESTIVAL_PDO_H__
#define __CANFESTIVAL_PDO_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#include "applicfg.h"
#include "def.h"

#include "can.h"
#include "timer.h"

#include "declaration.h"


typedef struct struct_s_PDO_status s_PDO_status;


/* Handler for RxPDO event timers : empty function that user can overload */
void _RxPDO_EventTimers_Handler(CO_Data *d, uint32_t pdoNum);

/* Status of the TPDO */
#define PDO_INHIBITED 0x01
#define PDO_RTR_SYNC_READY 0x01

/* The PDO structure */
struct struct_s_PDO_status {
    uint8_t transmit_type_parameter;
    TIMER_HANDLE event_timer;
    TIMER_HANDLE inhibit_timer;
    Message last_message;
};

#define s_PDO_status_Initializer {0, TIMER_NONE, TIMER_NONE, Message_Initializer}

/** definitions of the different types of PDOs' transmission
 *
 * SYNCHRO(n) means that the PDO will be transmitted every n SYNC signals.
 */
#define TRANS_EVERY_N_SYNC(n) (n) /*n = 1 to 240 */
#define TRANS_SYNC_ACYCLIC    0    /* Trans after reception of n SYNC. n = 1 to 240 */
#define TRANS_SYNC_MIN        1    /* Trans after reception of n SYNC. n = 1 to 240 */
#define TRANS_SYNC_MAX        240  /* Trans after reception of n SYNC. n = 1 to 240 */
#define TRANS_RTR_SYNC        252  /* Transmission on request */
#define TRANS_RTR             253  /* Transmission on request */
#define TRANS_EVENT_SPECIFIC  254  /* Transmission on event */
#define TRANS_EVENT_PROFILE   255  /* Transmission on event */

/**
 * @brief Copy all the data to transmit in process_var
 * Prepare the PDO defined at index to be sent
 * *pwCobId: returns the value of the COB-ID (subindex 1)
 * @param d Pointer on a CAN object data structure
 * @param numPdo The PDO number
 * @param pdo Pointer on a CAN message structure
 * @return 0 or 0xFF if error.
 */
uint8_t buildPDO(CO_Data *d, uint8_t numPdo, Message *pdo);

/**
 * @ingroup pdo
 * @brief Transmit a PDO request frame on the network to the slave.
 * @param d Pointer on a CAN object data structure
 * @param RPDOIndex Index of the receive PDO
 * @return
 *       - CanFestival file descriptor is returned upon success.
 *       - 0xFF is returned if RPDO Index is not found.

 * @return 0xFF if error, other in success.
 */
uint8_t sendPDOrequest(CO_Data *d, uint16_t RPDOIndex);

/**
 * @brief Compute a PDO frame reception
 * bus_id is hardware dependant
 * @param d Pointer on a CAN object data structure
 * @param m Pointer on a CAN message structure
 * @return 0xFF if error, else return 0
 */
uint8_t proceedPDO(CO_Data *d, Message *m);

/**
 * @brief Used by the application to signal changes in process data
 * that could be mapped to some TPDO.
 * This does not necessarily imply PDO emission.
 * The function iterates over all TPDOs and checks TPDO transmit
 * type and content changes before sending them.
 * @param d Pointer on a CAN object data structure
 */
uint8_t sendPDOevent(CO_Data *d);
uint8_t sendOnePDOevent(CO_Data *d, uint8_t pdoNum);

/**
 * @brief Enable a PDO by setting to 0 the bit 32 of the COB-ID parameter
 * @param d Pointer on a CAN object data structure
 * @param pdoNum The PDO number
 */
void PDOEnable(CO_Data *d, uint8_t pdoNum);

/**
 * @brief Disable a PDO by setting to 1 the bit 32 of the COB-ID parameter
 * @param d Pointer on a CAN object data structure
 * @param pdoNum The PDO number
 */
void PDODisable(CO_Data *d, uint8_t pdoNum);

/**
 * @ingroup pdo
 * @brief Iterate over all TPDOs and check transmit type and content changes before sending them.
 * @param d Pointer on a CAN object data structure
 * @param isSyncEvent Indicates if the PDO event is triggered by a SYNC message
 */
uint8_t _sendPDOevent(CO_Data *d, uint8_t isSyncEvent);

/**
 * @brief Initialize PDO feature
 * @param d Pointer on a CAN object data structure
 */
void PDOInit(CO_Data *d);

/**
 * @brief Stop PDO feature
 * @param d Pointer on a CAN object data structure
 */
void PDOStop(CO_Data *d);

/**
 * @ingroup pdo
 * @brief Set timer for PDO event
 * @param d Pointer on a CAN object data structure
 * @param pdoNum The PDO number
 */
void PDOEventTimerAlarm(CO_Data *d, uint32_t pdoNum);

/**
 * @ingroup pdo
 * @brief Inhibit timer for PDO event
 * @param d Pointer on a CAN object data structure
 * @param pdoNum The PDO number
 */
void PDOInhibitTimerAlarm(CO_Data *d, uint32_t pdoNum);

/* Copy bits in little-endian order */
void CopyBits(uint8_t NbBits, uint8_t* SrcByteIndex, uint8_t SrcBitIndex, uint8_t SrcBigEndian, uint8_t* DestByteIndex, uint8_t DestBitIndex, uint8_t DestBigEndian);

#ifdef __cplusplus
}
#endif

#endif /* __CANFESTIVAL_PDO_H__ */
