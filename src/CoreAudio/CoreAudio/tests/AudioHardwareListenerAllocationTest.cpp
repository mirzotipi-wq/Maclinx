// Regressions for listener bookkeeping under allocation failure.
#include "../AudioHardwareListenerRegistry.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <new>
static std::atomic<bool> failNext{false};
void* operator new(std::size_t size) {
    if (failNext.exchange(false)) throw std::bad_alloc();
    if (void* value = std::malloc(size ? size : 1)) return value;
    throw std::bad_alloc();
}
void operator delete(void* value) noexcept { std::free(value); }
void operator delete(void* value, std::size_t) noexcept { std::free(value); }
static bool testAddFailure(bool existingSelector) {
    AudioHardwareListenerRegistry registry;
    int proc, context;
    if (existingSelector)
        registry.add(1, &proc, &context);

    int releases = 0;
    bool stateDuringRelease = false;
    auto owner = std::shared_ptr<int>(new int(7), [&](int* value) {
        // The final owner may call back into the internal registry on release.
        // An existing selector makes the injected failure hit list allocation.
        stateDuringRelease = registry.empty() == !existingSelector;
        ++releases;
        delete value;
    });
    void* ownedContext = owner.get();
    bool threw = false;
    failNext.store(true);
    try { registry.add(1, &proc, ownedContext, std::move(owner)); }
    catch (const std::bad_alloc&) { threw = true; }
    const bool allocationFailed = !failNext.exchange(false);

    int deliveries = 0;
    bool originalEntryOnly = true;
    registry.fire(1, [&](void* deliveredProc, void* deliveredContext) {
        ++deliveries;
        originalEntryOnly = originalEntryOnly && deliveredProc == &proc && deliveredContext == &context;
    });
    const bool passed = allocationFailed && threw && !owner && releases == 1
        && stateDuringRelease && originalEntryOnly && deliveries == (existingSelector ? 1 : 0);
    // Keep captured state alive while cleaning up if a broken add registered it.
    registry.remove(1, &proc, ownedContext);
    std::printf("add allocation failure (%s selector): %s\n",
        existingSelector ? "existing" : "new", passed ? "PASS" : "FAIL");
    return passed;
}

static bool testRemoveWithoutAllocation() {
    AudioHardwareListenerRegistry registry;
    int proc, context;
    registry.add(1, &proc, &context);
    bool threw = false;
    failNext.store(true);
    try { registry.remove(1, &proc, &context); }
    catch (const std::bad_alloc&) { threw = true; }
    failNext.store(false);
    std::printf("single-listener remove: bad_alloc=%d still_registered=%d\n", threw, !registry.empty());
    return !threw && registry.empty();
}

int main() {
    const bool removePassed = testRemoveWithoutAllocation();
    const bool newSelectorPassed = testAddFailure(false);
    const bool existingSelectorPassed = testAddFailure(true);
    return removePassed && newSelectorPassed && existingSelectorPassed ? 0 : 1;
}
