#ifndef OBJCHAIN_SDK_INTERNAL_H
#define OBJCHAIN_SDK_INTERNAL_H
#include "objchain.h"
#include "objchain_sdk.h"
struct ObjChainObject { OcObject object; OcDwarfBuilder dwarf; };
int oc_sdk_result(int, const OcError *, ObjChainError *);
#endif
