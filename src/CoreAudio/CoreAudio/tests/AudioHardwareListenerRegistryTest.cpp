// src/CoreAudio/CoreAudio/tests/AudioHardwareListenerRegistryTest.cpp
#include "../AudioHardwareListenerRegistry.h"
#include <cassert>
#include <cstdio>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <thread>
#include <vector>

int main()
{
	AudioHardwareListenerRegistry registry;

	std::vector<std::pair<uint32_t, void*>> fired;
	void (*proc1)(uint32_t, void*) = [](uint32_t selector, void* ctx) {
		static_cast<std::vector<std::pair<uint32_t, void*>>*>(ctx)->push_back({selector, ctx});
	};

	int ctxA = 1, ctxB = 2;
	registry.add(/*selector=*/'vol ', (void*)proc1, &ctxA);
	registry.add(/*selector=*/'vol ', (void*)proc1, &ctxB);
	registry.add(/*selector=*/'dev#', (void*)proc1, &ctxA);

	int firedCountVol = 0, firedCountDev = 0;
	registry.fire('vol ', [&](void* /*proc*/, void* /*ctx*/) { firedCountVol++; });
	registry.fire('dev#', [&](void* /*proc*/, void* /*ctx*/) { firedCountDev++; });
	registry.fire('xxxx', [&](void* /*proc*/, void* /*ctx*/) { firedCountVol++; firedCountDev++; });

	assert(firedCountVol == 2); // two listeners on 'vol '
	assert(firedCountDev == 1); // one listener on 'dev#'

	registry.remove('vol ', (void*)proc1, &ctxA);
	firedCountVol = 0;
	registry.fire('vol ', [&](void*, void*) { firedCountVol++; });
	assert(firedCountVol == 1); // only ctxB's listener remains

	// A listener on one scope and element is called for that address and for wildcards only.
	AudioHardwareListenerRegistry scoped;
	scoped.add('volm', 'inpt', 1, (void*)proc1, &ctxA);
	assert(scoped.empty() == false);
	int hits = 0;
	scoped.fire('volm', 'inpt', 1, [&](void*, void*) { hits++; });
	scoped.fire('volm', 'outp', 1, [&](void*, void*) { hits += 10; });
	scoped.fire('volm', 'inpt', 2, [&](void*, void*) { hits += 100; });
	scoped.fire('volm', 0x2a2a2a2a, 0xffffffffu, [&](void*, void*) { hits += 1000; });
	assert(hits == 1001);
	scoped.remove('volm', (void*)proc1, &ctxA); // another scope and element: removes nothing
	assert(scoped.empty() == false);
	scoped.remove('volm', 'inpt', 1, (void*)proc1, &ctxA);
	assert(scoped.empty());

	// A notification already has its snapshot when another thread removes the
	// listener. The adapter-owned context must survive until delivery finishes.
	AudioHardwareListenerRegistry concurrent;
	std::mutex gate;
	std::condition_variable condition;
	bool captured = false, proceed = false;
	std::atomic<bool> destroyed{false};
	auto owned = std::shared_ptr<int>(new int(42), [&](int* value) {
		delete value;
		destroyed.store(true);
	});
	void* identity = owned.get();
	concurrent.add('snap', (void*)proc1, &ctxA);
	concurrent.add('snap', (void*)proc1, identity, owned);
	owned.reset();
	int deliveries = 0;
	std::thread delivery([&] {
		concurrent.fire('snap', [&](void*, void* context) {
			if (context == &ctxA)
			{
				std::unique_lock<std::mutex> lock(gate);
				captured = true;
				condition.notify_one();
				condition.wait(lock, [&] { return proceed; });
			}
			else
			{
				assert(!destroyed.load());
				assert(*static_cast<int*>(context) == 42);
				++deliveries;
			}
		});
	});
	{
		std::unique_lock<std::mutex> lock(gate);
		condition.wait(lock, [&] { return captured; });
	}
	concurrent.remove('snap', (void*)proc1, identity);
	assert(!destroyed.load());
	{
		std::lock_guard<std::mutex> lock(gate);
		proceed = true;
	}
	condition.notify_one();
	delivery.join();
	assert(deliveries == 1 && destroyed.load());

	// Self-removal is reentrant. Destruction can itself call back into registry
	// bookkeeping, so neither callback nor final owner release may hold its lock.
	AudioHardwareListenerRegistry reentrant;
	bool released = false;
	auto self = std::shared_ptr<int>(new int(73), [&](int* value) {
		assert(reentrant.empty());
		reentrant.add('free', (void*)proc1, &ctxB);
		reentrant.remove('free', (void*)proc1, &ctxB);
		delete value;
		released = true;
	});
	identity = self.get();
	reentrant.add('self', (void*)proc1, identity, self);
	self.reset();
	reentrant.fire('self', [&](void* proc, void* context) {
		reentrant.remove('self', proc, context);
		assert(!released && *static_cast<int*>(context) == 73);
	});
	assert(released);
	// Also exercise the no-active-delivery release path and duplicate removal.
	released = false;
	self = std::shared_ptr<int>(new int(91), [&](int* value) {
		assert(reentrant.empty());
		delete value;
		released = true;
	});
	identity = self.get();
	reentrant.add('idle', (void*)proc1, identity, self);
	reentrant.add('idle', (void*)proc1, identity, self);
	self.reset();
	reentrant.remove('idle', (void*)proc1, identity);
	assert(released && reentrant.empty());

	printf("AudioHardwareListenerRegistryTest: OK\n");
	return 0;
}
