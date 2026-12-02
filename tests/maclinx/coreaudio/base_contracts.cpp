// Original regression driver for the actual backend-independent HAL sources.
// Linking these sources into a guest probe does not test a live audio backend.
#include "../../../src/CoreAudio/CoreAudio/AudioHardwareImpl.h"
#include <CarbonCore/MacErrors.h>
#include <cstdio>
#include <cstring>
#include <unistd.h>

static int checks, failures, stopped, destroyed, notifications;
static void check(bool value, const char* name)
{
	++checks;
	if (!value) { ++failures; std::printf("FAIL coreaudio-base.%s\n", name); }
}

class TestStream final : public AudioHardwareStream
{
public:
	explicit TestStream(AudioHardwareImpl* device) : AudioHardwareStream(device)
	{
		m_buffer[0] = 0x5a;
		m_buffer[m_bufferSize - 1] = 0xa5;
	}
	~TestStream() override { ++destroyed; }
	void stop() override
	{
		++stopped;
		// stop may reenter listener bookkeeping after stream ownership detaches.
		m_hw->notifyPropertyChanged(kAudioDevicePropertyDeviceIsRunning);
	}
};

class TestDevice final : public AudioHardwareImpl
{
public:
	TestDevice() : AudioHardwareImpl(100) {}
	bool rejectStream = false;
protected:
	AudioHardwareStream* createStream(AudioDeviceIOProc, void*) override
	{
		return rejectStream ? nullptr : new TestStream(this);
	}
};

static OSStatus callback(AudioObjectID, const AudioTimeStamp*, const AudioBufferList*,
	const AudioTimeStamp*, AudioBufferList*, const AudioTimeStamp*, void*) { return noErr; }
static OSStatus listener(AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void* context)
{
	auto* device = static_cast<TestDevice*>(context);
	AudioDeviceIOProcID temporary = nullptr;
	check(device->createIOProcID(callback, nullptr, &temporary) == noErr, "stop-listener-reenters-proc-registry");
	check(device->destroyIOProcID(temporary) == noErr, "stop-listener-releases-temporary-proc");
	++notifications;
	return noErr;
}

int main()
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	alarm(30);
	TestDevice device;
	AudioTimeStamp stamp = {}, before = {};
	stamp.mSampleTime = 17; stamp.mHostTime = 23;
	stamp.mFlags = kAudioTimeStampSampleTimeValid;
	before = stamp;
	check(device.getCurrentTime(&stamp) == kAudioHardwareUnsupportedOperationError, "no-invented-clock");
	check(std::memcmp(&stamp, &before, sizeof(stamp)) == 0, "clock-error-preserves-output");
	check(device.translateTime(&before, &stamp) == kAudioHardwareUnsupportedOperationError, "no-invented-correlation");
	check(device.getNearestStartTime(&stamp, 0) == kAudioHardwareUnsupportedOperationError, "no-invented-start-time");
	check(device.getCurrentTime(nullptr) == paramErr, "null-time");

	AudioObjectPropertyAddress address = {kAudioDevicePropertyStreamFormat,
		kAudioObjectPropertyScopeOutput, kAudioObjectPropertyElementMaster};
	auto format = device.asbd();
	format.mBitsPerChannel = 24; format.mChannelsPerFrame = 2;
	format.mFormatFlags = kAudioFormatFlagIsSignedInteger;
	format.mBytesPerFrame = format.mBytesPerPacket = 8;
	check(device.setPropertyData(&address, 0, nullptr, sizeof(format), &format) == noErr, "validated-format");
	check(device.asbd().mBytesPerFrame == 8 && device.asbd().mBytesPerPacket == 8, "preserved-24-in-32-stride");
	check(device.setPropertyData(&address, 0, nullptr, sizeof(format), nullptr) == kAudioHardwareBadPropertySizeError, "null-format");
	check(device.addPropertyListener(nullptr, listener, &device) == kAudioHardwareIllegalOperationError, "null-listener-address");
	check(device.addPropertyListener(&address, nullptr, &device) == kAudioHardwareIllegalOperationError, "null-listener");

	AudioDeviceIOProcID proc = nullptr;
	check(device.createIOProcID(callback, nullptr, &proc) == noErr && proc, "create-io-proc");
	device.rejectStream = true;
	check(device.start(proc, nullptr, 0) == kAudioHardwareBadStreamError, "propagate-stream-failure");
	device.rejectStream = false;
	check(device.start(proc, &stamp, 0) == kAudioHardwareUnsupportedOperationError, "reject-unimplemented-scheduling");
	const AudioObjectPropertyAddress running = {kAudioDevicePropertyDeviceIsRunning,
		kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMaster};
	check(device.addPropertyListener(&running, listener, &device) == noErr, "register-stop-listener");
	check(device.start(proc, nullptr, 0) == noErr, "start-owned-stream");
	check(device.stop(proc) == noErr && stopped == 1 && destroyed == 1 && notifications == 1, "stop-and-release-buffer");
	check(device.removePropertyListener(&running, listener, &device) == noErr, "remove-stop-listener");
	check(device.stop(proc) == kAudioHardwareNotRunningError, "stop-idle");
	check(device.destroyIOProcID(proc) == noErr, "destroy-io-proc");
	std::printf("%s coreaudio-base assertions=%d failures=%d\n", failures ? "FAIL" : "PASS", checks, failures);
	return failures ? 1 : 0;
}
