# Original AudioComponent lifecycle and selector contracts

`component_contracts.cpp` is an original guest probe that registers small AUv2
fixtures through public APIs. It does not load proprietary plugins, open an audio
device, render a song, or imitate an application. The six independent DSP plugins
and their host are separate workloads.

## Scope

The probe checks registration/name ownership, Unicode and embedded-NUL name
round trips, count/enumeration consistency, the existing newest-version/equal-
version ordering, null outputs, null factory results, a malformed static
interface, failure rollback, Close error forwarding, double disposal and stale
handles. Its failed-Open fixture frees its own interface before returning an
error. The host must preserve that error and must not call Close or dereference
the freed interface.

Factory, Open and Close each start a worker which registers and queries a
separate component. The worker must complete within three seconds. This detects
manager locks held across plugin code, including an implementation that appears
safe with same-thread recursive callbacks. Open can query its assigned component
identity; Close observes an already detached handle and cannot recursively close
it again. These are manager lifecycle invariants, not a promise that arbitrary
plugin destruction is safe concurrently with active audio calls.

Each of the four MusicDevice entry points records its original arguments and
returns a distinct sentinel OSStatus. The probe checks argument order, pointers,
sample offsets, note-ID output and unchanged status forwarding. An AU parameter
selector independently checks a Float32 value to detect accidental variadic
promotion to double. These fixtures intentionally inspect dispatch arguments;
they are not a music synthesizer or a qualification of all parameter values.

A real AU event-listener property hook is registered before disposal. A
thread-local fail-next-operator-new guard remains armed until the fixture's Close
entry, proving that manager detachment and event-hook cleanup do not need a new
allocation. Close disarms the guard before its own cross-thread reentrancy work.
The test contains no replacement AudioToolbox exports.

## Execution and evidence

The success marker is `PASS component-contracts assertions=` and exit status must
be zero. Stdout is unbuffered. `alarm(30)` bounds the whole probe; each cross-thread
registry check has its own three-second deadline and uses `_exit(1)` after
printing a deadlock failure. These deadlines bound a regression process and do
not measure audio callback scheduling.

The coordinated guest manifest supplies two distinct configurations: public
framework linkage, and linkage including the actual current manager/dispatch/
utilities source units with the identified older public release's dependencies.
Object compilation, a successful Mach-O link and executed guest assertions are
separate evidence levels. No guest assertion from this probe has executed in the
current environment. The old release's missing `AudioQueueAllocateBuffer` and
`AudioQueueEnqueueBuffer` exports block a separate AudioQueue fixture; no stub
export is added to hide that limitation.

For standalone object compilation, source the campaign toolchain environment and
use Darwin Clang 19, target `x86_64-apple-macos11.0`, the repository source SDK,
`-D__DARWIN_ONLY_UNIX_CONFORMANCE=1`, `-std=c++17 -fblocks`, pinned libc++ headers,
and `-Wall -Wextra -Werror`. Public source SDK headers are system includes; the
complete commands and results are in the campaign compile log.

## Boundaries

The manager serializes bookkeeping and keeps bundle code alive through factory,
Open and Close. It does not yet lease an interface through every selector call.
A host must serialize disposal against active dispatch and `CanDo` on the same
instance. An interface that lacks required methods has no documented generic
pre-Open destructor or allocator; it is rejected without calling Close, and
cleanup of malformed factory storage remains the plugin's responsibility.

The shared dispatch's managed AUv2 path uses typed function pointers. The older
Carbon fallback still packs arguments using `long(arg)`; its floating-point ABI
is a known unresolved path and is not validated by the Float32 regression here.
Do not generalize this probe's managed-dispatch results to legacy Carbon audio
units. Out-of-process/AUv3 instantiation, asynchronous creation, validation,
configuration inspection, discovery refresh after startup and adversarial
plugins remain outside this bounded change. Unsupported validation returns
Unknown/unimplemented rather than Passed.

## Sources

All fixtures and changed manager logic are original. Public API contracts:

- [Audio Components, discovery locations and bundle metadata](https://developer.apple.com/documentation/audiotoolbox/audio-components)
- [AudioComponentPlugInInterface](https://developer.apple.com/documentation/audiotoolbox/audiocomponentplugininterface)
- [AudioComponentFactoryFunction](https://developer.apple.com/documentation/audiotoolbox/audiocomponentfactoryfunction)
- [AudioComponentInstanceNew](https://developer.apple.com/documentation/audiotoolbox/audiocomponentinstancenew(_:_:))
- [MusicDevice entry points and callback types](https://developer.apple.com/documentation/audiotoolbox/musicdevicecomponent)
- [CFStringGetBytes](https://developer.apple.com/documentation/corefoundation/cfstringgetbytes(_:_:_:_:_:_:_:_:))
- [Core Foundation ownership rules](https://developer.apple.com/library/archive/documentation/CoreFoundation/Conceptual/CFMemoryMgmt/Concepts/Ownership.html)

The repository's existing redistributable
`src/CoreAudio/CoreAudioUtilityClasses/CoreAudio/AudioUnits/AUPublic/AUBase/ComponentBase.cpp`
was identified by independent review as an integration constraint: its `AP_Open`
cleans up a failed instance, while `AP_Close` expects a successfully opened one.
The new self-freeing fixture was written independently; no implementation code
from that scaffold was copied.
