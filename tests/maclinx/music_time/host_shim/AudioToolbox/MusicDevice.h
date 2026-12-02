// Declaration-only dependency of the actual MusicPlayer.h. Note/device calls
// and these note structures are outside this tempo conversion contract target.
#pragma once
#include <CoreFoundation/CoreFoundation.h>
using AudioUnitParameterID = UInt32;
using AudioUnitScope = UInt32;
using AudioUnitElement = UInt32;
using AudioUnitParameterValue = Float32;
using MusicDeviceInstrumentID = UInt32;
using MusicDeviceGroupID = UInt32;
struct NoteParamsControlValue { AudioUnitParameterID mID; AudioUnitParameterValue mValue; };
struct MusicDeviceNoteParams {
    UInt32 argCount;
    Float32 mPitch;
    Float32 mVelocity;
    NoteParamsControlValue mControls[1];
};
