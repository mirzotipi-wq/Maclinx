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

// Block based property listeners, built on the function pointer listeners of AudioObject.
//
// A registration keeps its own copy of the block and, if there is one, a reference to the queue.
// With a queue the block is dispatched asynchronously; without one it is called directly.

#include <CoreAudio/AudioHardware.h>
#include "AudioObjectListenerInternal.h"
#include <dispatch/dispatch.h>
#include <Block.h>
#include <stdlib.h>
#include <string.h>
#include <mutex>
#include <atomic>
#include <algorithm>
#include <memory>
#include <vector>

namespace
{

struct BlockRegistration
{
	AudioObjectID object;
	AudioObjectPropertyAddress address;
	dispatch_queue_t queue;
	AudioObjectPropertyListenerBlock block; // the copy this registration owns
	AudioObjectPropertyListenerBlock given; // the pointer the caller passed, only compared, never called
	std::atomic<bool> removed{false};

	BlockRegistration(AudioObjectID obj, const AudioObjectPropertyAddress& addr,
		dispatch_queue_t target, AudioObjectPropertyListenerBlock listener)
		: object(obj), address(addr), queue(target), block(Block_copy(listener)), given(listener)
	{
		if (queue)
			dispatch_retain(queue);
	}
	~BlockRegistration()
	{
		if (queue)
			dispatch_release(queue);
		if (block)
			Block_release(block);
	}
};

std::mutex g_registrationsLock;
std::vector<std::shared_ptr<BlockRegistration>> g_registrations;

bool sameAddress(const AudioObjectPropertyAddress& a, const AudioObjectPropertyAddress& b)
{
	return a.mSelector == b.mSelector && a.mScope == b.mScope && a.mElement == b.mElement;
}

OSStatus deliverToBlock(AudioObjectID, UInt32 count, const AudioObjectPropertyAddress* addresses, void* clientData)
{
	BlockRegistration* registration = static_cast<BlockRegistration*>(clientData);
	// The function-listener snapshot owns registration throughout this callback.
	// Removal cancels deliveries that have not entered the user's block yet;
	// a delivery already executing or submitted to a queue may still finish.
	if (registration->removed.load(std::memory_order_acquire))
		return noErr;
	AudioObjectPropertyListenerBlock block = registration->block;

	if (registration->queue == nullptr)
	{
		block(count, addresses);
		return noErr;
	}

	// The addresses are only valid during this call, but the block runs later.
	size_t size;
	if ((count && !addresses) || __builtin_mul_overflow(size_t(count), sizeof(AudioObjectPropertyAddress), &size))
		return kAudioHardwareIllegalOperationError;
	AudioObjectPropertyAddress* copy = static_cast<AudioObjectPropertyAddress*>(malloc(size ? size : 1));
	if (copy == nullptr)
		return kAudioHardwareUnspecifiedError;
	if (size)
		memcpy(copy, addresses, size);

	// The dispatched block retains the listener block, so removing the registration while a
	// delivery is queued is safe.
	dispatch_async(registration->queue, ^{
		block(count, copy);
		free(copy);
	});
	return noErr;
}

}

OSStatus AudioObjectAddPropertyListenerBlock(AudioObjectID inObjectID, const AudioObjectPropertyAddress* inAddress,
		dispatch_queue_t inDispatchQueue, AudioObjectPropertyListenerBlock inListener)
{
	if (inAddress == nullptr || inListener == nullptr)
		return kAudioHardwareIllegalOperationError;

	std::shared_ptr<BlockRegistration> registration;
	try
	{
		registration = std::make_shared<BlockRegistration>(inObjectID, *inAddress, inDispatchQueue, inListener);
		if (!registration->block)
			return kAudioHardwareUnspecifiedError;
		// Publish before registering: a synchronous/reentrant removal can then
		// identify this exact registration, including while add is still pending.
		std::lock_guard<std::mutex> guard(g_registrationsLock);
		g_registrations.push_back(registration);
	}
	catch (const std::bad_alloc&) { return kAudioHardwareUnspecifiedError; }

	OSStatus status;
	try
	{
		status = AudioObjectAddPropertyListenerOwned(inObjectID, inAddress, deliverToBlock,
			registration.get(), registration);
	}
	catch (const std::bad_alloc&) { status = kAudioHardwareUnspecifiedError; }
	bool canceled;
	{
		std::lock_guard<std::mutex> guard(g_registrationsLock);
		canceled = registration->removed.load(std::memory_order_relaxed);
		if (status != noErr || canceled)
		{
			registration->removed.store(true, std::memory_order_release);
			g_registrations.erase(std::remove(g_registrations.begin(), g_registrations.end(), registration),
				g_registrations.end());
		}
	}
	// A removal that raced the pending add may have reached the function
	// registry first. Remove again after add completes, using unique identity.
	if (status == noErr && canceled)
		status = AudioObjectRemovePropertyListener(inObjectID, inAddress, deliverToBlock, registration.get());
	return status;
}

OSStatus AudioObjectRemovePropertyListenerBlock(AudioObjectID inObjectID, const AudioObjectPropertyAddress* inAddress,
		dispatch_queue_t inDispatchQueue, AudioObjectPropertyListenerBlock inListener)
{
	if (inAddress == nullptr || inListener == nullptr)
		return kAudioHardwareIllegalOperationError;

	std::shared_ptr<BlockRegistration> registration;
	{
		std::lock_guard<std::mutex> guard(g_registrationsLock);
		for (auto it = g_registrations.begin(); it != g_registrations.end(); ++it)
		{
			// Block_copy of a heap block returns the same block, so the pointer the caller registered
			// (or the copy it got back) identifies the registration.
			if ((*it)->object == inObjectID && sameAddress((*it)->address, *inAddress)
				&& (*it)->queue == inDispatchQueue && ((*it)->given == inListener || (*it)->block == inListener))
			{
				registration = *it;
				registration->removed.store(true, std::memory_order_release);
				g_registrations.erase(it);
				break;
			}
		}
	}
	// QUIRK: removing a block that is not registered reports success. Not documented (the header only
	// says the result indicates success or failure). Evidence: black-box observation on macOS 26.7.3
	// (tier 2), removing the same block a second time returns 0.
	// Test: tests/src/newer-sdk-symbols.m, "removing a listener that is no longer registered succeeds"
	if (registration == nullptr)
		return noErr;

	return AudioObjectRemovePropertyListener(inObjectID, inAddress, deliverToBlock, registration.get());
}
