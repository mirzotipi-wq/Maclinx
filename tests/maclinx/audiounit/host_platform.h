#pragma once
#include <CarbonCore/Components.h>
#include <AudioToolbox/AUComponent.h>
struct HostPlatformObservations {
    unsigned scans = 0, carbonEnumerations = 0, listenerDetachments = 0;
    AudioUnit lastDetached = nullptr;
    unsigned legacyCalls = 0;
    SInt16 selector = 0;
    UInt8 flags = 0, paramSize = 0;
    long params[8] = {};
};
HostPlatformObservations& hostPlatform();
