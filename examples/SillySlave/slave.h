/*
Copyright (C): Giuseppe Massimo BERTANI
gmbertani@users.sourceforge.net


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

/**
 * @file slave.h
 * @author GMB
 * @date 17/1/08
 *
 * This file is part of SillySlave demo for CANfestival
 * open source CANopen stack.
 */



#include <stdint.h>
#include "data.h"

int8_t InitCANdevice( uint8_t bus, uint32_t baudrate, uint8_t node );

void SillySlave_heartbeatError(CO_Data* d, uint8_t);

uint8_t SillySlave_canSend(Message *);

void SillySlave_initialisation(CO_Data* d);
void SillySlave_preOperational(CO_Data* d);
void SillySlave_operational(CO_Data* d);
void SillySlave_stopped(CO_Data* d);

void SillySlave_post_sync(CO_Data* d);
void SillySlave_post_TPDO(CO_Data* d);
uint32_t SillySlave_storeODSubIndex(CO_Data* d, uint16_t wIndex, uint8_t bSubindex);
void SillySlave_post_emcy(CO_Data* d, uint8_t nodeID, uint16_t errCode, uint8_t errReg, const uint8_t errSpec[5]);

