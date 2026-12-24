#include <stdint.h>
#include "TestSlaveA.h"

void TestSlaveA_heartbeatError(CO_Data* d, uint8_t);

uint8_t TestSlaveA_canSend(Message *);

void TestSlaveA_initialisation(CO_Data* d);
void TestSlaveA_preOperational(CO_Data* d);
void TestSlaveA_operational(CO_Data* d);
void TestSlaveA_stopped(CO_Data* d);

void TestSlaveA_post_sync(CO_Data* d);
void TestSlaveA_post_TPDO(CO_Data* d);
uint32_t TestSlaveA_storeODSubIndex(CO_Data* d, uint16_t wIndex, uint8_t bSubindex);
void TestSlaveA_post_emcy(CO_Data* d, uint8_t nodeID, uint16_t errCode, uint8_t errReg, const uint8_t errSpec[5]);
void TestSlaveA_NMT_Slave_Communications_Reset_Callback(CO_Data* d);
void TestSlaveA_StoreConfiguration(CO_Data* d, uint8_t *error, uint8_t *spec_error);
