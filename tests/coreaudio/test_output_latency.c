/*
This file is part of Darling.

Copyright (C) 2026 Lubos Dolezel

Darling is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Darling is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Darling.  If not, see <http://www.gnu.org/licenses/>.
*/

// While a device plays, the output latency it reports must match how far ahead of playback its
// IOProc runs: inOutputTime is when the first frame an IOProc renders will be played, inNow is the present.
// Needs an installed build and a PulseAudio sink: run it inside Darling. Exits non-zero on failure.
// This compares backend timestamps with backend properties. It does not measure physical or
// round-trip latency, and the buffer property is not an observed callback frame count.
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <CoreAudio/CoreAudio.h>

static _Atomic double g_leadFrames = -1;
static _Atomic unsigned g_cycles, g_validCycles, g_invalidCycles;

static OSStatus ioProc(AudioObjectID device, const AudioTimeStamp* now, const AudioBufferList* inputData,
	const AudioTimeStamp* inputTime, AudioBufferList* outputData, const AudioTimeStamp* outputTime, void* context)
{
	(void)device; (void)inputData; (void)inputTime; (void)context;
	for (UInt32 i = 0; i < outputData->mNumberBuffers; i++)
		if (outputData->mBuffers[i].mDataByteSize)
			memset(outputData->mBuffers[i].mData, 0, outputData->mBuffers[i].mDataByteSize);

	double lead = NAN;
	if ((now->mFlags & kAudioTimeStampSampleTimeValid) && (outputTime->mFlags & kAudioTimeStampSampleTimeValid)
		&& isfinite(now->mSampleTime) && isfinite(outputTime->mSampleTime))
		lead = outputTime->mSampleTime - now->mSampleTime;
	if (isfinite(lead) && lead >= 0)
	{
		atomic_store_explicit(&g_leadFrames, lead, memory_order_relaxed);
		atomic_fetch_add_explicit(&g_validCycles, 1, memory_order_release);
	}
	else
		atomic_fetch_add_explicit(&g_invalidCycles, 1, memory_order_relaxed);
	atomic_fetch_add_explicit(&g_cycles, 1, memory_order_release);
	return noErr;
}

static UInt32 getFrames(AudioObjectID device, AudioObjectPropertySelector selector, AudioObjectPropertyScope scope, OSStatus* status)
{
	AudioObjectPropertyAddress addr = { selector, scope, kAudioObjectPropertyElementMaster };
	UInt32 value = 0, size = sizeof(value);
	*status = AudioObjectGetPropertyData(device, &addr, 0, NULL, &size, &value);
	if (*status == noErr && size != sizeof(value))
		*status = kAudioHardwareBadPropertySizeError;
	return value;
}

int main(void)
{
	if (setvbuf(stdout, NULL, _IONBF, 0) != 0)
		return 1;
	if (!atomic_is_lock_free(&g_leadFrames) || !atomic_is_lock_free(&g_cycles)
		|| !atomic_is_lock_free(&g_validCycles) || !atomic_is_lock_free(&g_invalidCycles))
	{
		fprintf(stderr, "FAIL: callback observation atomics are not lock-free on this target\n");
		return 1;
	}
	AudioObjectID device = kAudioObjectUnknown;
	AudioObjectPropertyAddress defaultAddr = { kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMaster };
	UInt32 size = sizeof(device);
	if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &defaultAddr, 0, NULL, &size, &device) != noErr
		|| size != sizeof(device) || device == kAudioObjectUnknown)
	{
		fprintf(stderr, "FAIL: no default output device\n");
		return 1;
	}

	OSStatus s1, s2, s3, s4;
	getFrames(device, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeOutput, &s1);
	getFrames(device, kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeOutput, &s2);
	UInt32 bufferFrames = getFrames(device, kAudioDevicePropertyBufferFrameSize, kAudioObjectPropertyScopeOutput, &s3);
	const UInt32 inputLatency = getFrames(device, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeInput, &s4);
	if (s1 != noErr || s2 != noErr || s3 != noErr || s4 != noErr)
	{
		fprintf(stderr, "FAIL: latency properties not readable (%d %d %d %d)\n", (int)s1, (int)s2, (int)s3, (int)s4);
		return 1;
	}
	if (!bufferFrames)
	{
		fprintf(stderr, "FAIL: device reports a zero-sized IO buffer\n");
		return 1;
	}
	if (inputLatency != 0)
	{
		fprintf(stderr, "FAIL: an output device reports %u frames of input latency\n", (unsigned)inputLatency);
		return 1;
	}

	AudioDeviceIOProcID procID = NULL;
	OSStatus created = AudioDeviceCreateIOProcID(device, ioProc, NULL, &procID);
	if (created != noErr || procID == NULL)
	{
		fprintf(stderr, "FAIL: could not create the IOProc (%d)\n", (int)created);
		return 1;
	}
	OSStatus started = AudioDeviceStart(device, procID);
	if (started != noErr)
	{
		OSStatus destroyed = AudioDeviceDestroyIOProcID(device, procID);
		fprintf(stderr, "FAIL: could not start the device (%d); IOProc cleanup %d\n", (int)started, (int)destroyed);
		return 1;
	}
	// Collect enough valid observations; every invalid callback remains a failure.
	for (int i = 0; i < 200 && atomic_load_explicit(&g_validCycles, memory_order_acquire) < 30; i++)
		usleep(10000);
	// The server decides the latency once the stream is connected.
	const UInt32 latency = getFrames(device, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeOutput, &s1);
	const UInt32 safety = getFrames(device, kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeOutput, &s2);
	bufferFrames = getFrames(device, kAudioDevicePropertyBufferFrameSize, kAudioObjectPropertyScopeOutput, &s3);
	OSStatus stopped = AudioDeviceStop(device, procID);
	OSStatus destroyed = AudioDeviceDestroyIOProcID(device, procID);
	if (stopped != noErr || destroyed != noErr)
	{
		fprintf(stderr, "FAIL: device/IOProc cleanup failed (%d %d)\n", (int)stopped, (int)destroyed);
		return 1;
	}

	if (s1 != noErr || s2 != noErr || s3 != noErr || !bufferFrames)
	{
		fprintf(stderr, "FAIL: latency/buffer properties invalid while running (%d %d %d, frames %u)\n",
			(int)s1, (int)s2, (int)s3, (unsigned)bufferFrames);
		return 1;
	}
	const unsigned cycles = atomic_load_explicit(&g_cycles, memory_order_acquire);
	const unsigned valid = atomic_load_explicit(&g_validCycles, memory_order_acquire);
	const unsigned invalid = atomic_load_explicit(&g_invalidCycles, memory_order_acquire);
	const double leadFrames = atomic_load_explicit(&g_leadFrames, memory_order_acquire);
	if (valid < 30 || invalid || !isfinite(leadFrames) || leadFrames < 0)
	{
		fprintf(stderr, "FAIL: timestamp observations: %u callbacks, %u valid, %u invalid\n", cycles, valid, invalid);
		return 1;
	}

	// The server only approximates the latency asked of it, so allow two IO buffers either way.
	const double reported = (double)latency + (double)safety;
	if (leadFrames < reported - 2.0 * bufferFrames || leadFrames > reported + 2.0 * bufferFrames)
	{
		fprintf(stderr, "FAIL: the device reports %.0f frames of latency, but its IOProc runs %.0f frames ahead\n",
			reported, leadFrames);
		return 1;
	}

	printf("test_output_latency: OK (reported %.0f frames, IOProc %.0f frames ahead, buffer %u)\n",
		reported, leadFrames, (unsigned)bufferFrames);
	return 0;
}
