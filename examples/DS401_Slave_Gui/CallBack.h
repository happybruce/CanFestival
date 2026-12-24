#ifndef CALLBACK_H_
#define CALLBACK_H_

#include <stdint.h>

extern "C"
{
#include "ObjDict.h"
}

void Call_heartbeatError (CO_Data * d, uint8_t);

uint8_t Call_canSend (Message *);

void Call_initialisation (CO_Data * d);
void Call_preOperational (CO_Data * d);
void Call_operational (CO_Data * d);
void Call_stopped (CO_Data * d);

void Call_post_sync (CO_Data * d);
void Call_post_TPDO (CO_Data * d);
unsigned Call_storeODSubIndex (CO_Data * d, uint16_t wIndex, uint8_t bSubindex);

#endif /*CALLBACK_H_ */
