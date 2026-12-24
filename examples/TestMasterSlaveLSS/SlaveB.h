#include <stdint.h>
#include "TestSlaveB.h"

void TestSlaveB_heartbeatError(CO_Data* d, uint8_t);

uint8_t TestSlaveB_canSend(Message *);

void TestSlaveB_initialisation(CO_Data* d);
void TestSlaveB_preOperational(CO_Data* d);
void TestSlaveB_operational(CO_Data* d);
void TestSlaveB_stopped(CO_Data* d);

void TestSlaveB_post_sync(CO_Data* d);
void TestSlaveB_post_TPDO(CO_Data* d);
uint32_t TestSlaveB_storeODSubIndex(CO_Data* d, uint16_t wIndex, uint8_t bSubindex);
void TestSlaveB_post_emcy(CO_Data* d, uint8_t nodeID, uint16_t errCode, uint8_t errReg, const uint8_t errSpec[5]);
void TestSlaveB_NMT_Slave_Communications_Reset_Callback(CO_Data* d);
void TestSlaveB_StoreConfiguration(CO_Data* d, uint8_t *error, uint8_t *spec_error);
