#include <CoreVideo/CVDisplayLink.h>
#include <CoreGraphics/CGDirectDisplay.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <csignal>
#include <memory>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>
#include <unistd.h>

namespace {
using Clock = std::chrono::steady_clock;
unsigned checks = 0;

void expect(bool condition, const char* name)
{
    ++checks;
    if (!condition) throw std::runtime_error(name);
}

void status(CVReturn actual, CVReturn expected, const char* name)
{
    if (actual != expected)
        std::fprintf(stderr, "STATUS %s actual=%d expected=%d\n", name, int(actual), int(expected));
    expect(actual == expected, name);
}

void watchdog(int)
{
    static const char message[] = "FAIL displaylink-contracts watchdog\n";
    (void)write(STDERR_FILENO, message, sizeof(message) - 1);
    _exit(1);
}

template<class Predicate>
bool waitFor(Predicate predicate)
{
    const auto deadline = Clock::now() + std::chrono::seconds(3);
    while (!predicate()) {
        if (Clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

struct Link {
    CVDisplayLinkRef value = nullptr;
    explicit Link(const std::vector<CGDirectDisplayID>& displays)
    {
        auto ids = displays;
        status(CVDisplayLinkCreateWithCGDisplays(ids.data(), static_cast<CFIndex>(ids.size()), &value),
               kCVReturnSuccess, "create-from-active-displays");
        expect(value != nullptr, "create-output");
    }
    Link(const Link&) = delete;
    Link& operator=(const Link&) = delete;
    ~Link() { CVDisplayLinkRelease(value); }
    CVDisplayLinkRef take() { auto result = value; value = nullptr; return result; }
};

struct Counter {
    std::atomic<unsigned> calls{0};
    std::atomic<bool> invalid{false};
    const std::thread::id creator = std::this_thread::get_id();
    uint64_t previousHostTime = 0; // Only accessed by this link's callback.
};

void record(Counter& counter, CVDisplayLinkRef link, const CVTimeStamp* now,
            const CVTimeStamp* output, CVOptionFlags flags, CVOptionFlags* flagsOut)
{
    const bool valid = link && now && output && flagsOut && flags == 0
        && now->version == 0 && output->version == 0
        && (!(now->flags & kCVTimeStampHostTimeValid) || now->hostTime >= counter.previousHostTime)
        && std::this_thread::get_id() != counter.creator;
    if (!valid) counter.invalid.store(true, std::memory_order_relaxed);
    if (now && (now->flags & kCVTimeStampHostTimeValid)) counter.previousHostTime = now->hostTime;
    if (flagsOut) *flagsOut = 0;
    counter.calls.fetch_add(1, std::memory_order_release);
}

CVReturn countCallback(CVDisplayLinkRef link, const CVTimeStamp* now, const CVTimeStamp* output,
                       CVOptionFlags flags, CVOptionFlags* flagsOut, void* context)
{
    record(*static_cast<Counter*>(context), link, now, output, flags, flagsOut);
    return kCVReturnSuccess;
}

void basicContracts(const std::vector<CGDirectDisplayID>& displays)
{
    CGDirectDisplayID display = displays.front();
    CVDisplayLinkRef rejected = reinterpret_cast<CVDisplayLinkRef>(uintptr_t(1));
    status(CVDisplayLinkCreateWithCGDisplays(&display, std::numeric_limits<CFIndex>::max(), &rejected),
           kCVReturnInvalidArgument, "display-array-size-overflow");
    expect(rejected == nullptr, "rejected-create-clears-output");
    Counter first, second;
    Link a(displays), b(displays);
    expect(CFGetTypeID(a.value) == CVDisplayLinkGetTypeID(), "CF-type-identity");
    expect(!CVDisplayLinkIsRunning(a.value), "initially-stopped");
    expect((CVDisplayLinkGetOutputVideoLatency(a.value).flags & kCVTimeIsIndefinite) != 0,
           "software-backend-latency-is-indefinite");
    status(CVDisplayLinkStop(a.value), kCVReturnDisplayLinkNotRunning, "initial-stop");
    status(CVDisplayLinkStart(a.value), kCVReturnDisplayLinkCallbacksNotSet, "start-without-callback");
    expect(!CVDisplayLinkIsRunning(a.value), "failed-start-preserves-stopped-state");
    status(CVDisplayLinkSetOutputCallback(a.value, nullptr, nullptr), kCVReturnSuccess, "nullable-callback");
    status(CVDisplayLinkStart(a.value), kCVReturnDisplayLinkCallbacksNotSet, "start-after-clear");
    status(CVDisplayLinkSetOutputCallback(a.value, countCallback, &first), kCVReturnSuccess, "install-first-callback");
    status(CVDisplayLinkSetOutputCallback(b.value, countCallback, &second), kCVReturnSuccess, "install-second-callback");

    std::atomic<bool> go{false};
    CVReturn starts[2]{};
    std::thread one([&] { while (!go.load(std::memory_order_acquire)) std::this_thread::yield(); starts[0] = CVDisplayLinkStart(a.value); });
    std::thread two([&] { while (!go.load(std::memory_order_acquire)) std::this_thread::yield(); starts[1] = CVDisplayLinkStart(a.value); });
    go.store(true, std::memory_order_release);
    one.join(); two.join();
    expect((starts[0] == kCVReturnSuccess && starts[1] == kCVReturnDisplayLinkAlreadyRunning)
       || (starts[1] == kCVReturnSuccess && starts[0] == kCVReturnDisplayLinkAlreadyRunning), "concurrent-start-has-one-winner");
    status(CVDisplayLinkStart(b.value), kCVReturnSuccess, "start-second-link");
    expect(waitFor([&] { return first.calls.load(std::memory_order_acquire) >= 2 && second.calls.load(std::memory_order_acquire) >= 2; }), "independent-callbacks-arrive");
    status(CVDisplayLinkStart(a.value), kCVReturnDisplayLinkAlreadyRunning, "repeat-start");

    std::atomic<bool> queryError{false};
    std::thread observer([&] {
        for (unsigned i = 0; i < 64; ++i) {
            const auto current = CVDisplayLinkGetCurrentCGDisplay(a.value);
            bool known = false;
            for (const auto id : displays) known = known || current == id;
            const CVTime nominal = CVDisplayLinkGetNominalOutputVideoRefreshPeriod(a.value);
            CFStringRef description = CFCopyDescription(a.value);
            if (!known || !description || nominal.timeScale <= 0 || nominal.timeValue <= 0)
                queryError.store(true, std::memory_order_relaxed);
            if (description) CFRelease(description);
        }
    });
    bool setError = false;
    for (unsigned i = 0; i < 64; ++i)
        setError = CVDisplayLinkSetCurrentCGDisplay(a.value, displays[i % displays.size()]) != kCVReturnSuccess || setError;
    observer.join();
    expect(!setError && !queryError.load(), "display-query-and-switch-while-running");
    status(CVDisplayLinkStop(a.value), kCVReturnSuccess, "stop-running");
    status(CVDisplayLinkStop(a.value), kCVReturnDisplayLinkNotRunning, "repeat-stop");
    expect(!CVDisplayLinkIsRunning(a.value), "stopped-state");
    const unsigned frozen = first.calls.load(std::memory_order_acquire);
    const unsigned other = second.calls.load(std::memory_order_acquire);
    expect(waitFor([&] { return second.calls.load(std::memory_order_acquire) > other; }), "other-link-remains-running");
    expect(first.calls.load(std::memory_order_acquire) == frozen, "stopped-link-has-no-later-callback");
    status(CVDisplayLinkStop(b.value), kCVReturnSuccess, "stop-second-link");

    for (unsigned i = 0; i < 5; ++i) {
        const unsigned before = first.calls.load(std::memory_order_acquire);
        status(CVDisplayLinkStart(a.value), kCVReturnSuccess, "restart");
        expect(waitFor([&] { return first.calls.load(std::memory_order_acquire) > before; }), "restart-callback-arrives");
        status(CVDisplayLinkStop(a.value), kCVReturnSuccess, "stop-restart");
    }
    status(CVDisplayLinkSetOutputCallback(a.value, nullptr, nullptr), kCVReturnSuccess, "clear-stopped-callback");
    status(CVDisplayLinkStart(a.value), kCVReturnDisplayLinkCallbacksNotSet, "cleared-callback-prevents-restart");
    expect(!first.invalid.load() && !second.invalid.load(), "callback-identity-thread-and-timestamp-shape");
}

struct SelfStop {
    std::atomic<unsigned> calls{0};
    std::atomic<bool> done{false};
    CVReturn stop = kCVReturnError;
};

CVReturn selfStopCallback(CVDisplayLinkRef link, const CVTimeStamp*, const CVTimeStamp*,
                          CVOptionFlags, CVOptionFlags*, void* context)
{
    auto& state = *static_cast<SelfStop*>(context);
    if (state.calls.fetch_add(1) == 0) {
        state.stop = CVDisplayLinkStop(link);
        state.done.store(true, std::memory_order_release);
    }
    return kCVReturnSuccess;
}

void selfStopContract(const std::vector<CGDirectDisplayID>& displays)
{
    SelfStop state;
    Link link(displays);
    status(CVDisplayLinkSetOutputCallback(link.value, selfStopCallback, &state), kCVReturnSuccess, "install-self-stop");
    status(CVDisplayLinkStart(link.value), kCVReturnSuccess, "start-self-stop");
    expect(waitFor([&] { return state.done.load(std::memory_order_acquire); }), "self-stop-returns");
    status(state.stop, kCVReturnSuccess, "self-stop-status");
    status(CVDisplayLinkStop(link.value), kCVReturnDisplayLinkNotRunning, "external-stop-after-self-stop");
    expect(!CVDisplayLinkIsRunning(link.value), "self-stop-state");
    status(CVDisplayLinkStart(link.value), kCVReturnSuccess, "restart-after-self-stop");
    expect(waitFor([&] { return state.calls.load() >= 3; }), "restart-after-self-stop-callback");
    status(CVDisplayLinkStop(link.value), kCVReturnSuccess, "finish-self-stop-test");
}

struct Gate {
    std::mutex mutex;
    std::condition_variable condition;
    bool entered = false, leave = false, exited = false, timedOut = false;
};

CVReturn gatedCallback(CVDisplayLinkRef, const CVTimeStamp*, const CVTimeStamp*, CVOptionFlags,
                       CVOptionFlags*, void* context)
{
    auto& gate = *static_cast<Gate*>(context);
    std::unique_lock<std::mutex> lock(gate.mutex);
    gate.entered = true;
    gate.condition.notify_all();
    gate.timedOut = !gate.condition.wait_for(lock, std::chrono::seconds(3), [&] { return gate.leave; });
    gate.exited = true;
    return kCVReturnSuccess;
}

void externalStopContract(const std::vector<CGDirectDisplayID>& displays)
{
    Gate gate;
    Link link(displays);
    status(CVDisplayLinkSetOutputCallback(link.value, gatedCallback, &gate), kCVReturnSuccess, "install-gated-callback");
    status(CVDisplayLinkStart(link.value), kCVReturnSuccess, "start-gated-callback");
    {
        std::unique_lock<std::mutex> lock(gate.mutex);
        expect(gate.condition.wait_for(lock, std::chrono::seconds(3), [&] { return gate.entered; }), "gated-callback-entered");
    }
    std::atomic<bool> stopAttempted{false}, stopReturned{false};
    bool observedExit = false;
    CVReturn result = kCVReturnError;
    std::thread stopper([&] {
        stopAttempted.store(true, std::memory_order_release);
        result = CVDisplayLinkStop(link.value);
        { std::lock_guard<std::mutex> lock(gate.mutex); observedExit = gate.exited; }
        stopReturned.store(true, std::memory_order_release);
    });
    // Allow the stop call to overlap the deliberately held callback. This wait
    // only arranges the test; the assertion below checks completion ordering.
    while (!stopAttempted.load(std::memory_order_acquire)) std::this_thread::yield();
    const auto overlap = Clock::now() + std::chrono::milliseconds(30);
    while (!stopReturned.load(std::memory_order_acquire) && Clock::now() < overlap)
        std::this_thread::yield();
    {
        std::lock_guard<std::mutex> lock(gate.mutex);
        gate.leave = true;
        gate.condition.notify_all();
    }
    stopper.join();
    status(result, kCVReturnSuccess, "external-stop-status");
    expect(observedExit && !gate.timedOut, "external-stop-drains-active-callback");
}

struct Lifetime {
    CVDisplayLinkRef link;
    std::atomic<unsigned>* destroyed;
    std::atomic<bool>* reentered;
    ~Lifetime()
    {
        reentered->store(!CVDisplayLinkIsRunning(link), std::memory_order_relaxed);
        destroyed->fetch_add(1, std::memory_order_release);
    }
};

struct HandlerState {
    std::atomic<unsigned> destroyed{0};
    std::atomic<bool> reentered{false}, returned{false};
    bool aliveAfterReplacement = false;
    CVReturn replacement = kCVReturnError, stop = kCVReturnError;
};

void installHandler(CVDisplayLinkRef link, HandlerState& state)
{
    auto owner = std::shared_ptr<Lifetime>(new Lifetime{link, &state.destroyed, &state.reentered});
    auto* context = &state;
    status(CVDisplayLinkSetOutputHandler(link, ^CVReturn(CVDisplayLinkRef current,
        const CVTimeStamp*, const CVTimeStamp*, CVOptionFlags, CVOptionFlags*) {
        context->replacement = CVDisplayLinkSetOutputCallback(current, nullptr, nullptr);
        context->aliveAfterReplacement = owner->destroyed->load(std::memory_order_acquire) == 0;
        context->stop = CVDisplayLinkStop(current);
        context->returned.store(true, std::memory_order_release);
        return kCVReturnSuccess;
    }), kCVReturnSuccess, "install-owning-handler");
}

void handlerLifetimeContract(const std::vector<CGDirectDisplayID>& displays)
{
    HandlerState state;
    Link link(displays);
    installHandler(link.value, state);
    status(CVDisplayLinkStart(link.value), kCVReturnSuccess, "start-handler");
    expect(waitFor([&] { return state.returned.load(std::memory_order_acquire) && state.destroyed.load(std::memory_order_acquire) == 1; }), "handler-owner-released-after-callback");
    status(CVDisplayLinkStop(link.value), kCVReturnDisplayLinkNotRunning, "drain-self-stopped-handler");
    status(state.replacement, kCVReturnSuccess, "handler-self-replacement");
    status(state.stop, kCVReturnSuccess, "handler-self-stop");
    expect(state.aliveAfterReplacement && state.reentered.load(), "handler-snapshot-lifetime-and-unlocked-destruction");
}

struct SelfRelease {
    std::atomic<unsigned> calls{0};
    std::atomic<bool> released{false};
};

CVReturn selfReleaseCallback(CVDisplayLinkRef link, const CVTimeStamp*, const CVTimeStamp*,
                             CVOptionFlags, CVOptionFlags*, void* context)
{
    auto& state = *static_cast<SelfRelease*>(context);
    state.calls.fetch_add(1, std::memory_order_relaxed);
    CVDisplayLinkRelease(link); // The only owned reference was transferred here.
    state.released.store(true, std::memory_order_release);
    return kCVReturnSuccess;
}

void selfReleaseContract(const std::vector<CGDirectDisplayID>& displays)
{
    auto state = std::make_unique<SelfRelease>();
    Link link(displays);
    status(CVDisplayLinkSetOutputCallback(link.value, selfReleaseCallback, state.get()), kCVReturnSuccess, "install-self-release");
    CVDisplayLinkRef transferred = link.take();
    const CVReturn result = CVDisplayLinkStart(transferred);
    if (result != kCVReturnSuccess) CVDisplayLinkRelease(transferred);
    status(result, kCVReturnSuccess, "start-self-release");
    const bool released = waitFor([&] { return state->released.load(std::memory_order_acquire); });
    if (!released) state.release(); // A late callback must not access freed test context.
    expect(released, "last-release-from-callback-returns");
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    expect(state->calls.load() == 1, "last-release-stops-further-callbacks");
}
}

int main()
{
    if (setvbuf(stdout, nullptr, _IONBF, 0) != 0) return 1;
    std::signal(SIGALRM, watchdog);
    alarm(35);
    try {
        expect(CVDisplayLinkRetain(nullptr) == nullptr, "retain-null-is-null");
        CVDisplayLinkRelease(nullptr);
        uint32_t count = 0;
        expect(CGGetActiveDisplayList(0, nullptr, &count) == kCGErrorSuccess, "query-active-display-count");
        if (!count) {
            std::puts("BLOCKED displaylink-contracts no-active-display");
            return 77;
        }
        std::vector<CGDirectDisplayID> displays(count);
        expect(CGGetActiveDisplayList(count, displays.data(), &count) == kCGErrorSuccess, "query-active-displays");
        expect(count <= displays.size(), "display-list-count-bound");
        if (!count) {
            std::puts("BLOCKED displaylink-contracts no-active-display");
            return 77;
        }
        displays.resize(count);
        for (auto id : displays) expect(id != kCGNullDirectDisplay, "active-display-identifier");
        basicContracts(displays);
        selfStopContract(displays);
        externalStopContract(displays);
        handlerLifetimeContract(displays);
        selfReleaseContract(displays);
        std::printf("PASS displaylink-contracts checks=%u scope=guest-callback-lifecycle\n", checks);
        std::puts("TIMING qualification=software-callbacks-only presentation=unmeasured");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL displaylink-contracts: %s\n", error.what());
        return 1;
    }
}
