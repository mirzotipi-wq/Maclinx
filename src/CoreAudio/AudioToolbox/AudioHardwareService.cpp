#include <AudioToolbox/AudioHardwareService.h>

namespace {
bool isUnsupportedVirtualControl(const AudioObjectPropertyAddress* address)
{
    // These service-only controls require device-dependent channel selection
    // and relative gain preservation. A HAL property alias cannot implement
    // that contract. Keep them absent until those operations are implemented.
    // https://developer.apple.com/documentation/audiotoolbox/kaudiohardwareservicedeviceproperty_virtualmastervolume
    // https://developer.apple.com/documentation/audiotoolbox/kaudiohardwareservicedeviceproperty_virtualmasterbalance
    return address && (address->mSelector == kAudioHardwareServiceDeviceProperty_VirtualMainVolume
        || address->mSelector == kAudioHardwareServiceDeviceProperty_VirtualMainBalance);
}
}

OSStatus AudioHardwareServiceGetPropertyDataSize(AudioObjectID inObjectID, const AudioObjectPropertyAddress *inAddress, UInt32 inQualifierDataSize, const void *inQualifierData, UInt32 *outDataSize)
{
    if (isUnsupportedVirtualControl(inAddress))
        return kAudioHardwareUnknownPropertyError;
    return AudioObjectGetPropertyDataSize(inObjectID, inAddress, inQualifierDataSize, inQualifierData, outDataSize);
}

OSStatus AudioHardwareServiceGetPropertyData(AudioObjectID inObjectID, const AudioObjectPropertyAddress *inAddress, UInt32 inQualifierDataSize, const void *inQualifierData, UInt32 *ioDataSize, void *outData)
{
    if (isUnsupportedVirtualControl(inAddress))
        return kAudioHardwareUnknownPropertyError;
    return AudioObjectGetPropertyData(inObjectID, inAddress, inQualifierDataSize, inQualifierData, ioDataSize, outData);
}

Boolean AudioHardwareServiceHasProperty(AudioObjectID inObjectID, const AudioObjectPropertyAddress *inAddress)
{
    if (isUnsupportedVirtualControl(inAddress))
        return false;
    return AudioObjectHasProperty(inObjectID, inAddress);
}

OSStatus AudioHardwareServiceIsPropertySettable(AudioObjectID inObjectID, const AudioObjectPropertyAddress *inAddress, Boolean *outIsSettable)
{
    if (isUnsupportedVirtualControl(inAddress))
        return kAudioHardwareUnknownPropertyError;
    return AudioObjectIsPropertySettable(inObjectID, inAddress, outIsSettable);
}

OSStatus AudioHardwareServiceSetPropertyData(AudioObjectID inObjectID, const AudioObjectPropertyAddress *inAddress, UInt32 inQualifierDataSize, const void *inQualifierData, UInt32 inDataSize, const void *inData)
{
    if (isUnsupportedVirtualControl(inAddress))
        return kAudioHardwareUnknownPropertyError;
    return AudioObjectSetPropertyData(inObjectID, inAddress, inQualifierDataSize, inQualifierData, inDataSize, inData);
}

OSStatus AudioHardwareServiceAddPropertyListener(AudioObjectID inObjectID, const AudioObjectPropertyAddress *inAddress, AudioObjectPropertyListenerProc inListener, void *inClientData)
{
    if (isUnsupportedVirtualControl(inAddress))
        return kAudioHardwareUnknownPropertyError;
    return AudioObjectAddPropertyListener(inObjectID, inAddress, inListener, inClientData);
}

OSStatus AudioHardwareServiceRemovePropertyListener(AudioObjectID inObjectID, const AudioObjectPropertyAddress *inAddress, AudioObjectPropertyListenerProc inListener, void *inClientData)
{
    if (isUnsupportedVirtualControl(inAddress))
        return kAudioHardwareUnknownPropertyError;
    return AudioObjectRemovePropertyListener(inObjectID, inAddress, inListener, inClientData);
}
