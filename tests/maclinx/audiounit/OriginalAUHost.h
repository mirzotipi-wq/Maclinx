#ifndef MACLINX_ORIGINAL_AU_HOST_H
#define MACLINX_ORIGINAL_AU_HOST_H
#include "OriginalAU.h"
#include <AudioToolbox/MusicDevice.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct MXAUHost MXAUHost;
// Reusable, single-owner host. All rendering goes through public AudioUnit APIs.
// Callers serialize host calls and dispose only after rendering has stopped.
MXAUHost* MXAUHostCreate(double sampleRate, uint32_t maximumFrames, OSStatus* error);
OSStatus MXAUHostDestroy(MXAUHost* host);
AudioUnit MXAUHostUnit(MXAUHost* host, MXOriginalKind kind);
OSStatus MXAUHostSet(MXAUHost* host, MXOriginalKind kind, uint32_t parameter, float value);
OSStatus MXAUHostSchedule(MXAUHost* host, MXOriginalKind kind, uint32_t parameter, float value, uint32_t offset);
OSStatus MXAUHostMIDI(MXAUHost* host, uint32_t status, uint32_t note, uint32_t velocity, uint32_t offset);
OSStatus MXAUHostReset(MXAUHost* host);
OSStatus MXAUHostRender(MXAUHost* host, MXOriginalKind kind, const float* stereoInput,
                        float* stereoOutput, uint32_t frames, uint64_t sampleTime);
OSStatus MXAUHostRenderChain(MXAUHost* host, float* stereoOutput, uint32_t frames, uint64_t sampleTime);
#ifdef __cplusplus
}
#endif
#endif
