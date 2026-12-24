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
** @file   emcy.h
** @author Luis Jimenez
** @date   Wed Sep 26 2007
**
** @brief Declarations of the functions that manage EMCY (emergency) messages
**
**
*/

/** @defgroup emcyo Emergency Object
 *  Emergency Object is used to communicate device and application failures.
 *  @ingroup comobj
 */

#ifndef __CANFESTIVAL_EMCY_H__
#define __CANFESTIVAL_EMCY_H__

#include <stdint.h>

#include "applicfg.h"
#include "declaration.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The error states
 * ----------------- */
typedef enum enum_errorState {
    Error_free        = 0x00,
    Error_occurred    = 0x01
} e_errorState;

typedef struct {
    uint16_t errCode;
    uint8_t errRegMask;
    uint8_t active;
} s_errors;

typedef void (*post_emcy_t)(CO_Data *d, uint8_t nodeID, uint16_t errCode, uint8_t errReg, const uint8_t errSpec[5]);
void dummy_post_emcy(CO_Data *d, uint8_t nodeID, uint16_t errCode, uint8_t errReg, const uint8_t errSpec[5]);

/*************************************************************************
 * Functions
 *************************************************************************/

/**
 * @ingroup emcy
 * @brief Sets a new error with code errCode. Also sets corresponding bits in Error register (1001h)
 * @param d Pointer on a CAN object data structure
 * @param errCode The error code
 * @param errRegMask
 * @param addInfo
 * @return
 */
uint8_t EMCY_setError(CO_Data *d, uint16_t errCode, uint8_t errRegMask, uint16_t addInfo);

/**
 * @ingroup emcy
 * @brief Indicates it has recovered from error errCode. Also clears corresponding bits in Error register (1001h)
 * @param d Pointer on a CAN object data structure
 * @param errCode The error code
 */
void EMCY_errorRecovered(CO_Data *d, uint16_t errCode);

/**
 * @ingroup emcy
 * @brief Start EMCY consumer and producer
 * @param d Pointer on a CAN object data structure
 */
void emergencyInit(CO_Data *d);

/**
 * @ingroup emcy
 * @brief Stop EMCY producer and consumer
 * @param d Pointer on a CAN object data structure
 */
void emergencyStop(CO_Data *d);

/**
 * @ingroup emcy
 * @brief This function is responsible to process an EMCY canopen-message
 * @param d Pointer on a CAN object data structure
 * @param m Pointer on the CAN-message which has to be analysed.
 */
void proceedEMCY(CO_Data *d, Message* m);

#ifdef __cplusplus
}
#endif

#endif /*__CANFESTIVAL_EMCY_H__ */
