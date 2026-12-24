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

#ifndef __CANFESTIVAL_DCF_H__
#define __CANFESTIVAL_DCF_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#include "applicfg.h"
#include "declaration.h"

#define DCF_STATUS_INIT         0
#define DCF_STATUS_READ_CHECK   1
#define DCF_STATUS_WRITE        2
#define DCF_STATUS_SAVED        3
#define DCF_STATUS_VERIF_OK     4


/**
 * @brief Init the consise dcf in CO_Data for nodeId
 *
 * @param d Pointer on a CAN object data structure
 * @param nodeId Id of the slave node
 * @return 1: dcf check started
 *         0: nothing to do
 */
uint8_t init_consise_dcf(CO_Data *d, uint8_t nodeId);

/**
 * @brief Function to be called from post_SlaveBootup
 * for starting the configuration manager
 *
 * @param d Pointer on a CAN object data structure
 * @param nodeId Id of the slave node
 * @return 0: configuration manager busy
 *         1: nothing to check, node started
 *         2: dcf check started
*/
uint8_t check_and_start_node(CO_Data *d, uint8_t nodeId);

#ifdef __cplusplus
}
#endif

#endif /* __CANFESTIVAL_DCF_H__ */

