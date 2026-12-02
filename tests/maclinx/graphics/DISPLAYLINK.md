# Display-link lifecycle contracts

`displaylink_contracts.cpp` is an original public-API guest probe. It exercises
the actual CoreVideo implementation and its thread/callback lifecycle. It does
not draw a window, issue GPU work, measure vblank, or verify that a frame appeared
on a display.

## Contracts and safety regressions

The probe requires the documented named errors for Start on an already running
link, Stop on a stopped link, and Start without an output callback or handler.
It verifies that a failed start leaves the link stopped, that a nullable output
callback can be cleared, and that the link can restart after a successful Stop.
Retain/Release accept null as declared by this project's public interface.
An oversized display-array count must be rejected before traversing that array,
and failed creation must clear its output.
The current software backend must report its unknown device latency as
indefinite. This assertion is scoped to Maclinx's current backend; the public API
also permits a definite latency when an implementation has that information.

Two links establish that callbacks carry their own context and that stopping one
does not stop the other. Two simultaneous Start callers must observe one success
and one already-running result. Display queries, descriptions and nominal-period
queries overlap display changes while the link runs. Actual active display IDs
are used; a machine with one display still exercises simultaneous reads/writes
of that display's state. Timestamp fields are inspected only when their validity
flags permit it. No expected callback frequency or latency threshold is asserted.

The probe also protects inherited lifetime behavior: callback self-stop and
restart; an external Stop waiting for the active callback; a block handler that
replaces itself while its captured owner remains alive; destruction of that
owner reentering the link outside the state mutex; and last-reference release
from the callback. These are explicit implementation safety regressions. The
public documentation's brief Start/Stop descriptions do not establish every
concurrent-call ordering represented by those tests.

Caller-owned function callback context must remain valid for any in-flight call.
Replacing a function callback does not retain or free that context and does not
promise to drain an already selected callback. Stop before destroying context
when no other caller may concurrently restart the link. Every API caller must
hold a valid reference for the duration of its call; the tests never call into a
released opaque handle.

## Result protocol

Success requires exit zero and the final marker:

```text
PASS displaylink-contracts checks=...
TIMING qualification=software-callbacks-only presentation=unmeasured
```

The probe queries the active display list. An empty successful query produces
`BLOCKED displaylink-contracts no-active-display` and exit 77. A display-query API
error, unexpected status, failed assertion, or watchdog expiry is a failure,
not a blocked result. It does not use the implementation's inherited headless
60 Hz fallback to present a display-dependent test as passed.

Stdout is unbuffered. Each callback/gate wait has a three-second deadline; the
whole process has a 35-second watchdog that writes a failure marker using an
async-signal-safe call. The short overlap wait in the external-stop test arranges
concurrency; its assertion checks completion ordering, not scheduling latency.
On a failed last-release deadline the test retains callback context until process
exit, so a late callback cannot use a destroyed stack object.

## Build and evidence

The guest probe is C++17 with Blocks enabled. Compile against the real source SDK
and pinned libc++ headers, using `-target x86_64-apple-macos11.0`,
`-D__DARWIN_ONLY_UNIX_CONFORMANCE=1`, `-fblocks`, `-Wall -Wextra -Werror` and the
CoreVideo/CoreServices include directories. Link against actual CoreVideo,
CoreGraphics, CoreFoundation, libSystem and libc++. The current-source display
link object also uses the existing Foundation/Objective-C framework integration.
The root guest manifest records exact build inputs and selected dependencies.

`displaylink_contracts_header.c` is a separate compile-only C11 contract built
with `-fno-blocks`. The function-callback interface must not require block syntax
or the block-handler type. The public header therefore includes the required
CoreGraphics display and CGL type headers and gates the block-handler declaration
with `__BLOCKS__`. No exported signature or layout changed.

Strict object compilation is separate from linkage, guest assertions, display
output and sanitizer evidence. No native stand-in for CoreVideo is provided.

## Preserved timing model and limits

The implementation retains its existing per-link software timer, detached worker,
generation check, pause state and separately reference-counted thread state.
Refresh rate comes from CoreGraphics when usable and otherwise retains the
existing 60 Hz fallback. Current display ID and period are published together
under the state mutex; display queries themselves occur outside that mutex.

Its callback deadlines and exponentially smoothed callback intervals are not
measurements of physical display refresh. Output-video latency is reported as
indefinite because this backend has no device-latency provider. Hardware
synchronization, clock drift, scanout, hot-plug recovery, display-mode transitions,
Fast User Switching and realtime priority remain outside this work. The private
pause entry point is preserved but adds no new public-contract claim.

The inherited timestamp conversion code also remains incomplete: GetCurrentTime
does not reject unsupported caller versions, and extreme TranslateTime values
can overflow seconds-to-nanoseconds arithmetic. The lifecycle probe does not
qualify those paths; they require separate bounded conversion work.

## Primary references

- [CVDisplayLinkStart](https://developer.apple.com/documentation/corevideo/cvdisplaylinkstart(_:)) — already-running error and separate callback thread.
- [CVDisplayLinkStop](https://developer.apple.com/documentation/corevideo/cvdisplaylinkstop(_:)) — stopped-link error.
- [Callbacks not set](https://developer.apple.com/documentation/corevideo/kcvreturndisplaylinkcallbacksnotset) — missing callback condition.
- [SetOutputCallback](https://developer.apple.com/documentation/corevideo/cvdisplaylinksetoutputcallback(_:_:_:)) — nullable function callback/context.
- [SetOutputHandler](https://developer.apple.com/documentation/corevideo/cvdisplaylinksetoutputhandler(_:_:)) — escaping handler.
- [SetCurrentCGDisplay](https://developer.apple.com/documentation/corevideo/cvdisplaylinksetcurrentcgdisplay(_:_:)) — permitted while running; timestamp discontinuity may occur.
- [CVDisplayLinkOutputCallback](https://developer.apple.com/documentation/corevideo/cvdisplaylinkoutputcallback) — callback fields and unused zero flags.
- [Actual output refresh period](https://developer.apple.com/documentation/corevideo/cvdisplaylinkgetactualoutputvideorefreshperiod(_:)) — documented quantity, distinct from the software-only evidence here.
- [Output video latency](https://developer.apple.com/documentation/corevideo/cvdisplaylinkgetoutputvideolatency(_:)) — the device's built-in latency may be indefinite.

No proprietary application material or external implementation was copied.
