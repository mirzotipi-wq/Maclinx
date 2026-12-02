#include <stdio.h>
#include <CoreAudio/CoreAudio.h>

int main(void)
{
	AudioObjectID defaultOut = kAudioObjectSystemObject + 1;
	AudioObjectID defaultIn  = kAudioObjectSystemObject + 2;
	AudioObjectID eventOut   = kAudioObjectSystemObject + 3;

	AudioObjectPropertyAddress addr = {
		kAudioDevicePropertyDeviceUID, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMaster
	};

	// All three must independently answer kAudioHardwareNoError, not
	// kAudioHardwareBadObjectError, and defaultOut/eventOut must report
	// *different* UIDs (they are different PulseAudio roles).
	CFStringRef uidOut = NULL, uidEvent = NULL, uidIn = NULL;
	UInt32 outSize = sizeof(CFStringRef), eventSize = sizeof(CFStringRef), inSize = sizeof(CFStringRef);
	int result = 1;

	OSStatus s1 = AudioObjectGetPropertyData(defaultOut, &addr, 0, NULL, &outSize, &uidOut);
	OSStatus s2 = AudioObjectGetPropertyData(eventOut, &addr, 0, NULL, &eventSize, &uidEvent);
	OSStatus s3 = AudioObjectGetPropertyData(defaultIn, &addr, 0, NULL, &inSize, &uidIn);

	if (s1 != noErr || s2 != noErr || s3 != noErr || !uidOut || !uidEvent || !uidIn
		|| outSize != sizeof(CFStringRef) || eventSize != sizeof(CFStringRef) || inSize != sizeof(CFStringRef))
	{
		fprintf(stderr, "FAIL: one of the three fixed objects is not addressable (s1=%d s2=%d s3=%d)\n", (int)s1, (int)s2, (int)s3);
		goto cleanup;
	}

	if (CFEqual(uidOut, uidEvent))
	{
		fprintf(stderr, "FAIL: defaultOut and eventOut report the same UID -- map collision\n");
		goto cleanup;
	}
	result = 0;

cleanup:
	if (uidOut)
		CFRelease(uidOut);
	if (uidEvent)
		CFRelease(uidEvent);
	if (uidIn)
		CFRelease(uidIn);

	if (!result)
		printf("test_object_ids: OK\n");
	return result;
}
