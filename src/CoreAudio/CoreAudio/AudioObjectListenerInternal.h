// Internal ownership bridge for the public function/block listener adapters.
// No new public CoreAudio API or C ABI is introduced.
#ifndef DARLING_AUDIO_OBJECT_LISTENER_INTERNAL_H
#define DARLING_AUDIO_OBJECT_LISTENER_INTERNAL_H
#include <CoreAudio/AudioHardware.h>
#include <memory>

__attribute__((visibility("hidden")))
OSStatus AudioObjectAddPropertyListenerOwned(AudioObjectID object,
	const AudioObjectPropertyAddress* address, AudioObjectPropertyListenerProc listener,
	void* context, std::shared_ptr<void> owner);
#endif
