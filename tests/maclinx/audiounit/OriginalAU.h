#ifndef MACLINX_ORIGINAL_AU_H
#define MACLINX_ORIGINAL_AU_H
#include "OriginalDSP.h"
#include <AudioToolbox/AudioComponent.h>
#include <AudioToolbox/AUComponent.h>

#ifdef __cplusplus
extern "C" {
#endif
OSStatus MXAUOriginalDescription(MXOriginalKind kind, AudioComponentDescription* description);
OSStatus MXAURegisterOriginals(AudioComponent components[MXOriginalCount]);
AudioComponentPlugInInterface* MXSineFactory(const AudioComponentDescription* description);
AudioComponentPlugInInterface* MXGainFactory(const AudioComponentDescription* description);
AudioComponentPlugInInterface* MXPanFactory(const AudioComponentDescription* description);
AudioComponentPlugInInterface* MXDelayFactory(const AudioComponentDescription* description);
AudioComponentPlugInInterface* MXEQFactory(const AudioComponentDescription* description);
AudioComponentPlugInInterface* MXCompressorFactory(const AudioComponentDescription* description);
#ifdef __cplusplus
}
#endif
#endif
