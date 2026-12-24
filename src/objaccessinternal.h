#ifndef __objaccessinternal_h__
#define __objaccessinternal_h__

#include <stdint.h>

#include "objdictdef.h"
#include "data.h"

#define READ_UNS32(objDict, index, subIndex)\
    (objDict[index].pSubindex[subIndex].bAccessType != CONST ? *(uint32_t*)objDict[index].pSubindex[subIndex].pObject : *(const uint32_t*)objDict[index].pSubindex[subIndex].pObjectConst)

#define READ_UNS16(objDict, index, subIndex)\
    (objDict[index].pSubindex[subIndex].bAccessType != CONST ? *(uint16_t*)objDict[index].pSubindex[subIndex].pObject : *(const uint16_t*)objDict[index].pSubindex[subIndex].pObjectConst)

#define READ_UNS8(objDict, index, subIndex)\
    (objDict[index].pSubindex[subIndex].bAccessType != CONST ? *(uint8_t*)objDict[index].pSubindex[subIndex].pObject : *(const uint8_t*)objDict[index].pSubindex[subIndex].pObjectConst)

#define IS_NULL(objDict, index, subIndex)\
    (objDict[index].pSubindex[subIndex].bAccessType != CONST ? objDict[index].pSubindex[subIndex].pObject == NULL : objDict[index].pSubindex[subIndex].pObjectConst == NULL)

#define WRITE_UNS32(objDict, index, subIndex, value)\
    (*((uint32_t*)objDict[index].pSubindex[subIndex].pObject) = value)

#define WRITE_UNS16(objDict, index, subIndex, value)\
    (*((uint16_t*)objDict[index].pSubindex[subIndex].pObject) = value)

#define WRITE_UNS8(objDict, index, subIndex, value)\
    (*((uint8_t*)objDict[index].pSubindex[subIndex].pObject) = value)

/**
 * @brief Scan the index of object dictionary. Used only by setODentry and getODentry.
 * @param *d Pointer to a CAN object data structure
 * @param wIndex
 * @param *errorCode :  OD_SUCCESSFUL if index foundor SDO abort code. (See file def.h)
 * @param **Callback
 * @return NULL if index not found. Else : return the table part of the object dictionary.
 */
const indextable* scanIndexOD (CO_Data *d, uint16_t wIndex, uint32_t *errorCode, ODCallback_t **Callback);

#endif /* __objaccessinternal_h__ */
