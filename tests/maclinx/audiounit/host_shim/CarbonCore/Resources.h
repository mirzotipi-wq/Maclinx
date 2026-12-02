/* Resource API declarations; these paths are fail-fast in host_platform.cpp. */
#pragma once
#include <MacTypes.h>
typedef SInt16 ResFileRefNum, ResourceCount;
extern "C" {
ResFileRefNum CurResFile(void);
void UseResFile(ResFileRefNum);
ResourceCount Count1Resources(OSType);
Handle Get1IndResource(OSType, SInt16);
}
