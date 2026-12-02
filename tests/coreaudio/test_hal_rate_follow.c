// Copyright (C) 2026 Lubos Dolezel
//
// Plays a 1000 Hz tone through an AudioQueue made at the given sample rate, to the default output device, whose
// own rate may be another one. Prints the nominal rate of the device and "PLAYED <seconds>" when the queue has
// played everything. test_hal_rate_follow.sh records what the device is sent and checks that the pitch and the
// duration are those of the tone, whatever the rates of the queue and the device are.
//
//   test_hal_rate_follow <queue rate> [seconds]
#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double rate, seconds, phase;
static _Atomic UInt64 framesLeft;
static _Atomic int stopped, drained;
static _Atomic OSStatus callbackError;

static void recordError(OSStatus status)
{
	if (status == noErr)
		return;
	OSStatus expected = noErr;
	atomic_compare_exchange_strong(&callbackError, &expected, status);
	CFRunLoopStop(CFRunLoopGetMain());
}

static void fill(void* user, AudioQueueRef queue, AudioQueueBufferRef buffer)
{
	(void)user;
	const UInt32 capacity = buffer->mAudioDataBytesCapacity / 8;
	Float32* out = buffer->mAudioData;
	const UInt64 remaining = atomic_load(&framesLeft);
	UInt32 frames = remaining < capacity ? (UInt32) remaining : capacity;
	for (UInt32 i = 0; i < frames; i++)
	{
		Float32 sample = 0.5f * sinf((float) phase);
		phase += 2 * M_PI * 1000.0 / rate;
		if (phase > 2 * M_PI)
			phase -= 2 * M_PI;
		out[2 * i] = out[2 * i + 1] = sample;
	}
	atomic_fetch_sub(&framesLeft, frames);
	buffer->mAudioDataByteSize = frames * 8;
	if (frames)
		recordError(AudioQueueEnqueueBuffer(queue, buffer, 0, NULL));
	else if (!atomic_exchange(&stopped, 1))
	{
		recordError(AudioQueueStop(queue, false));
	}
}

static void running(void* user, AudioQueueRef queue, AudioQueuePropertyID property)
{
	(void)user; (void)property;
	UInt32 value = 1, size = sizeof(value);
	OSStatus status = AudioQueueGetProperty(queue, kAudioQueueProperty_IsRunning, &value, &size);
	if (status != noErr || size != sizeof(value))
	{
		recordError(status != noErr ? status : kAudio_ParamError);
		return;
	}
	if (!value && atomic_load(&stopped))
	{
		atomic_store(&drained, 1);
		CFRunLoopStop(CFRunLoopGetMain());
	}
}

int main(int argc, char** argv)
{
	if (argc > 3 || setvbuf(stdout, NULL, _IONBF, 0) != 0)
		return 64;
	char *end = NULL;
	rate = argc > 1 ? strtod(argv[1], &end) : 44100;
	if ((argc > 1 && (end == argv[1] || *end)) || !isfinite(rate) || rate < 8000 || rate > 192000)
		return 64;
	seconds = argc > 2 ? strtod(argv[2], &end) : 2;
	if ((argc > 2 && (end == argv[2] || *end)) || !isfinite(seconds) || seconds < 0.5 || seconds > 60)
		return 64;
	atomic_store(&framesLeft, (UInt64)(rate * seconds));

	AudioObjectPropertyAddress defaultOutput = { kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMaster };
	AudioObjectID device = 0;
	UInt32 size = sizeof(device);
	if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &defaultOutput, 0, NULL, &size, &device) != noErr
		|| size != sizeof(device) || device == kAudioObjectUnknown)
	{
		fprintf(stderr, "FAIL: no default output device\n");
		return 1;
	}
	AudioObjectPropertyAddress rateAddress = { kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMaster };
	Float64 deviceRate = 0;
	size = sizeof(deviceRate);
	if (AudioObjectGetPropertyData(device, &rateAddress, 0, NULL, &size, &deviceRate) != noErr
		|| size != sizeof(deviceRate) || !isfinite(deviceRate) || deviceRate <= 0)
	{
		fprintf(stderr, "FAIL: invalid nominal device rate\n");
		return 1;
	}
	printf("DEVICE_RATE %g\n", deviceRate);

	AudioStreamBasicDescription format = {};
	format.mSampleRate = rate;
	format.mFormatID = kAudioFormatLinearPCM;
	format.mFormatFlags = kAudioFormatFlagsNativeFloatPacked;
	format.mChannelsPerFrame = 2;
	format.mBitsPerChannel = 32;
	format.mFramesPerPacket = 1;
	format.mBytesPerFrame = format.mBytesPerPacket = 8;

	AudioQueueRef queue = NULL;
	int result = 1;
	if (AudioQueueNewOutput(&format, fill, NULL, NULL, NULL, 0, &queue) != noErr)
	{
		printf("FAIL: no queue\n");
		return 1;
	}
	if (!queue || AudioQueueAddPropertyListener(queue, kAudioQueueProperty_IsRunning, running, NULL) != noErr)
	{
		printf("FAIL: could not register the queue state listener\n");
		goto cleanup;
	}
	for (int i = 0; i < 3; i++)
	{
		AudioQueueBufferRef buffer = NULL;
		if (AudioQueueAllocateBuffer(queue, (UInt32)(rate / 10) * 8, &buffer) != noErr || !buffer)
		{
			printf("FAIL: could not allocate a queue buffer\n");
			goto cleanup;
		}
		fill(NULL, queue, buffer);
	}
	if (atomic_load(&callbackError) != noErr)
	{
		printf("FAIL: could not enqueue the initial buffers\n");
		goto cleanup;
	}
	if (AudioQueueStart(queue, NULL) != noErr)
	{
		printf("FAIL: no start\n");
		goto cleanup;
	}
	printf("STARTED\n");
	fflush(stdout);
	CFRunLoopRunInMode(kCFRunLoopDefaultMode, seconds + 6, false);
	if (!atomic_load(&drained) || atomic_load(&framesLeft) != 0 || atomic_load(&callbackError) != noErr)
	{
		printf("FAIL: queue did not drain successfully (drained=%d, error=%d)\n",
			atomic_load(&drained), (int)atomic_load(&callbackError));
		goto cleanup;
	}
	result = 0;
cleanup:
	if (queue && AudioQueueDispose(queue, true) != noErr)
	{
		printf("FAIL: queue disposal failed\n");
		result = 1;
	}
	if (atomic_load(&callbackError) != noErr)
		result = 1;
	if (!result)
		printf("PLAYED\ntest_hal_rate_follow: OK\n");
	return result;
}
