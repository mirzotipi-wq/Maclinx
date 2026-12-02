// Regression: removal must remain allocation-free under memory pressure.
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
int main() {
    AudioHardwareListenerRegistry registry;
    int proc, context;
    registry.add(1, &proc, &context);
    bool threw = false;
    failNext.store(true);
    try { registry.remove(1, &proc, &context); }
    catch (const std::bad_alloc&) { threw = true; }
    failNext.store(false);
    std::printf("single-listener remove: bad_alloc=%d still_registered=%d\n", threw, !registry.empty());
    return !threw && registry.empty() ? 0 : 1;
}
