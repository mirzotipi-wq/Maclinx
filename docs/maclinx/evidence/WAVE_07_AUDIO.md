# Wave 07 — AudioComponent lifecycle and MusicDevice dispatch

## 1. What was investigated

Read `docs/maclinx/waves/WAVE_06.md`, the applicable repository instructions, the AudioComponent manager, public wrappers, shared component dispatch, AU entry points, MusicDevice stubs and the event-listener cleanup reached by disposal. The public source SDK headers and Apple API documentation define the contracts. This work uses original in-process AUv2 fixtures. No proprietary plugins, Logic Pro material, restricted Apple source or external implementation code was used. No submodule was modified.

## 2. What was discovered

The manager acquired its component and instance mutexes in opposite orders during creation and disposal. It called factory/Open/Close and bundle loading while registry locks were held, so even recursive locks could not support a plugin that coordinated with another thread. Instance bookkeeping was not transactional: null factory results could leave a non-null output, failed Open cleanup affected an instance count not yet incremented, and missing interfaces could be dereferenced by selector dispatch or CanDo.

Discovery released borrowed CFBundle elements separately from the owning array, relied on optional direct UTF-8 pointers and omitted `/Library/Audio/Plug-Ins/Components`. Managed enumeration exhaustion passed tagged manager identifiers into Carbon, and duplicate filtering in Count could rediscover the Carbon entry itself. Validation reported Passed without performing validation, and configuration copying reported success with an empty dictionary despite being unimplemented.

Four MusicDevice entry points returned unimpErr. The shared managed dispatch already used a typed call to avoid Float32-to-double variadic promotion; that behavior needed an explicit regression contract. Its separate legacy Carbon `assignParams` path still numerically casts Float32 to long and remains unqualified.

Final disposal review found `AUListenersForgetUnit` building a vector after the manager had detached the instance. Allocation failure there could prevent Close, so the narrowly authorized helper correction removes that allocation.

## 3. What was implemented

The manager now uses one mutex for registry bookkeeping. It snapshots the registration, loads bundles outside the lock and holds the loaded factory through a shared owner. The registration caches only a weak owner. Instances retain the loaded code until Close returns; final CFBundle release occurs outside the manager mutex.

Creation reserves an Opening record before invoking the factory. All bookkeeping allocations therefore precede plugin creation. Factory-null, malformed-interface and failed-Open paths erase the reservation and leave the output null. Factory/Open bad_alloc maps to memFullErr with rollback. An Opening handle supports component-identity lookup but cannot be dispatched or disposed. Success makes it ready without additional allocating bookkeeping.

Failed Open must not be followed by Close: a valid existing plugin scaffold frees its interface on Open failure, and Close expects successfully constructed state. The manager therefore does not dereference or free the returned interface after a failed Open. A malformed pre-Open interface is rejected without guessing its allocator or calling Close on unconstructed storage. The original probe has a self-freeing failed-Open fixture to pin this ownership boundary.

Disposal removes the handle first, keeps its owner in a local object, forgets listener bookkeeping and then calls Close outside the lock. Recursive self-disposal observes an invalid handle. `AUListenersForgetUnit` now detaches one plain registration at a time under its registry lock and deletes the detached PropertyHook after unlocking, without an allocating temporary collection or a selector call into a disposing unit.

UTF-8 conversion uses two-pass CFStringGetBytes and exact lengths, preserving Unicode and embedded NUL in names. Discovery rejects embedded NUL in filesystem paths and entry-point names, safely handles missing CF objects, retains the existing directory order and adds the standard system-wide Audio/Plug-Ins directory. Borrowed array elements are not released individually. FourCC decoding uses explicit unsigned-byte shifts.

Public wrappers now reject null required outputs and missing managed handles, protect CanDo and selector dispatch, and maintain separate managed/Carbon enumeration cursors with consistent duplicate filtering. Existing version and equal-version ordering is preserved. Unsupported validation returns Unknown/unimpErr and unsupported configuration copying returns null/unimpErr.

MusicDeviceMIDIEvent, MusicDeviceSysEx, MusicDeviceStartNote and MusicDeviceStopNote now forward their documented selector and exact arguments through ComponentDispatch, preserving the plugin's OSStatus and output values. No public C signature changed.

## 4. Which files were modified

Production files under `src/CoreAudio/AudioToolbox/`: `AudioComponentManager.h`, `AudioComponentManager.mm`, `AudioComponent.mm`, `ComponentDispatch.h`, `MusicDevice.cpp`, `AUComponent.cpp` and the narrowly scoped `AudioUnitUtilities.cpp` cleanup helper. AUComponent changes only remove names from unused stub parameters to permit strict compilation; those functions remain unimplemented.

New original probe and documentation: `tests/maclinx/audiounit/component_contracts.cpp` and `tests/maclinx/audiounit/COMPONENT_CONTRACTS.md`. Root owns CMake, guest-manifest integration, the complete framework build and commits. DSP owns the separate six original plugins/host. No other worker's framework source was edited.

## 5. Public references used

- Audio Components, standard discovery directories and metadata: https://developer.apple.com/documentation/audiotoolbox/audio-components
- AUv2 interface: https://developer.apple.com/documentation/audiotoolbox/audiocomponentplugininterface
- Factory return contract: https://developer.apple.com/documentation/audiotoolbox/audiocomponentfactoryfunction
- Instance creation: https://developer.apple.com/documentation/audiotoolbox/audiocomponentinstancenew(_:_:)
- MusicDevice APIs and callback types: https://developer.apple.com/documentation/audiotoolbox/musicdevicecomponent
- CFStringGetBytes exact conversion and sizing: https://developer.apple.com/documentation/corefoundation/cfstringgetbytes(_:_:_:_:_:_:_:_:)
- Core Foundation ownership rules: https://developer.apple.com/library/archive/documentation/CoreFoundation/Conceptual/CFMemoryMgmt/Concepts/Ownership.html

Parent review also identified the repository's existing redistributable `src/CoreAudio/CoreAudioUtilityClasses/CoreAudio/AudioUnits/AUPublic/AUBase/ComponentBase.cpp` as an integration constraint: AP_Open cleans up its failed instance, and AP_Close expects successfully opened storage. No code was copied from that scaffold; the failure fixture was independently written.

## 6. Architectural decisions

Keep selector routing through the shared dispatch layer and plugin code outside registry locks. A reservation establishes manager identity before Open without exposing a usable interface prematurely. A local strong factory owner protects code lifetime through callbacks, while weak registration caching avoids permanent bundle retention. Disposal detaches before foreign code, making reentrancy deterministic.

This is a bounded manager correction, not a complete in-flight selector lease design. A caller must still serialize disposal against calls using that instance: instanceInterface returns a raw interface after releasing the manager mutex. The existing Carbon backend is retained. Its floating-argument packing was not changed without a verified ABI fixture.

## 7. Commands executed

From the repository, after sourcing `/workspace/scratch/e9123e96c05b/campaign/env.sh`, the following strict command shape was executed for each owned implementation and the probe:

```sh
clang++ -std=c++17 -target x86_64-apple-macos11.0 \
  -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 \
  -isysroot /workspace/scratch/e9123e96c05b/Maclinx/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk \
  -isystem /workspace/scratch/e9123e96c05b/Maclinx/src/external/libcxx/include \
  -stdlib=libc++ \
  -isystem /workspace/scratch/e9123e96c05b/Maclinx/src/CoreAudio/include \
  -isystem /workspace/scratch/e9123e96c05b/Maclinx/src/frameworks/CoreServices/include \
  -fblocks -Wall -Wextra -Werror -c SOURCE -o OBJECT
```

Exact commands, source paths, object paths and exit codes are in `campaign/wave07-component-compile.log`. Five production units and the probe were compiled: AudioComponentManager.mm, AudioComponent.mm, AUComponent.cpp, MusicDevice.cpp, AudioUnitUtilities.cpp and component_contracts.cpp. Final Utilities/probe compilation followed the allocation regression edit. The public SDK-style headers are supplied with -isystem; no per-warning suppression was added. `file` identifies actual Mach-O 64-bit x86_64 objects.

Ran `git diff --check` for all owned tracked files, explicit whitespace/newline checks for both new files, and `sha256sum -c campaign/wave07-audio-sources.sha256` from the repository. All succeeded. Source hashes were also compared with root's complete framework report.

## 8. Tests passed

All six strict compile commands exited zero under Clang 19.1.7. These are compilation results, not executed contract assertions.

Parent integrated and linked a current-source manager/dispatch/Utilities contract executable against identified older-release dependencies. Parent additionally compiled all 32 current AudioToolbox CMake source units and linked the complete framework with no undefined symbols against current Wave 6 CoreAudio, real current-source native FFmpeg bridges and identified older CF/Foundation/CoreServices/System dependencies. The saved report is `campaign/wave07-audiotoolbox-framework/report.json`; all 32 compile return codes and the link return code are zero. All five owned implementation hashes match those exact link inputs, including final Utilities. Artifact SHA256: `47e8b83c051639d4c1da089503b9145ccb31392c3e88cc2818e309282d90c7ce`. The broad framework build uses Wall/Wextra and may contain unrelated existing warnings; it is distinct from this worker's strict six-unit result.

The probe includes exact selector argument/status checks, typed managed Float32 dispatch, Unicode/name ownership, ordering/counting, invalid and stale handles, self-freeing failed Open, Close error forwarding and plugin reentrancy. Each factory/Open/Close reentrancy check uses a separate worker with a three-second deadline, and alarm(30) bounds the probe. Stdout is unbuffered and success requires its final PASS marker plus exit zero.

The allocation regression registers an actual AU event-listener property hook, arms thread-local fail-next-new before disposal and requires the flag to remain armed at Close entry. Close then disarms it before its own reentrancy work. It exercises current production cleanup when that executable runs; it does not replace framework exports. None of these guest assertions has executed in this environment.

## 9. Tests failed

Initial strict attempts exposed existing public-header nullability annotation diagnostics when treated as application includes, unused stub argument names and overloads, and a signed-size comparison. SDK headers were classified as system headers and the small production warnings were corrected without warning-disable flags. A borrowed CFArray cast and a missing public AudioUnitProperties include in the new probe were corrected before the final compile.

An intermediate implementation incorrectly attempted Close following failed Open. Parent review caught the use-after-free/unconstructed-destruction risk, and reservation-before-factory plus rollback-only cleanup replaced it. No guest assertion failure is claimed because guest execution did not occur.

## 10. Tests that could not be executed / environment

The manager depends on real Core Foundation, Carbon and Mach-O runtime behavior. No native replacement framework or mock runtime was substituted to claim a behavioral pass. Current guest execution remains blocked by the existing installation/privilege environment. Guest lifecycle, concurrency, bundle discovery and fault-injection assertions therefore remain pending.

The older public Darling v0.1.20260608 AudioToolbox fixture lacks AudioQueueAllocateBuffer/AudioQueueEnqueueBuffer; that fixture cannot alone satisfy the original AU host link. Parent subsequently linked actual current AudioToolbox from all production sources and rebuilt genuine FFmpeg native bridges. No availability stub was added to conceal the fixture limitation. A complete link still does not prove framework execution, queue behavior, device output or latency.

## 11. Regressions introduced and resolved

Parent's failed-Open ownership review changed the manager design before integration, and the self-freeing fixture preserves that regression. My final allocation review identified disposal cleanup that could throw after detachment; the now allocation-free helper and fail-next-new contract cover that path. Existing managed typed dispatch is preserved and explicitly tested rather than changed to a variadic call.

Final source review found no manager bad_alloc path leaving a reserved Opening record: pre-factory allocation failure has no live plugin, factory failure explicitly erases, Open failure erases, and successful publication uses nonallocating assignments. A local LoadedFactory owner survives erasure; moved disposal ownership and duplicate loading candidates are released outside the mutex. Hook deletion is outside its separate registry lock. Unexpected foreign C++ exceptions beyond bad_alloc and malicious invalid pointers are not qualified by this bounded correction.

## 12. Remaining limitations

Concurrent selector calls versus disposal still require caller serialization; raw interface lookup does not pin an in-flight call. Malformed plugin storage before successful Open cannot be generically destroyed without a specified allocator or destructor. A plugin that throws from Open may also leave its own storage; the host cannot infer its cleanup policy. These limits are documented, not hidden behind success.

Legacy Carbon floating-argument packing remains a known unqualified path: assignParams uses numeric long conversion, whereas managed AUv2 dispatch has a typed Float32 regression. No Carbon ABI success is inferred from the managed test. Arbitrary fabricated non-managed pointers are not safe handles to dereference through Carbon.

AUv3, out-of-process hosting, asynchronous AudioComponentInstantiate, actual component validation, configuration metadata support and discovery refresh remain unimplemented or outside this change. Discovery is source-reviewed and linked, not runtime-qualified. The event-listener helper change removes disposal allocation only; it does not qualify the entire listener system under concurrent registration/destruction or realtime constraints. No complete professional-audio or application-compatibility claim is made.

## 13. Dependencies and useful existing tests

No new production dependency was added. Strict objects require the source SDK, pinned libc++ headers and the existing public CoreAudio/CoreServices headers. Linking uses current production sources and root's explicitly identified real dependency binaries. The original AUv2 DSP plugins and host owned by the DSP worker provide the subsequent functional workload. Existing native PCM/readiness and DSP tests remain distinct evidence; their passes do not execute the manager.

`campaign/wave07-audio-sources.sha256` records the final seven production/header source hashes and the probe hash. Utilities is `3fa15588e4005e2577cbf2e1706e98250e77b40de1840146b1e622e7973e56f4`; the probe is `824b3216fb2fec2ce876cb6b0191bf20ec5bbc41d16b7f1b56a59660e4f71568`.

## 14. Recommended next-wave assignments

Run the committed component-contracts executable against the current framework in an authorized installed guest, including the final listener allocation regression. Then run the six original AUv2 plugins through actual manager discovery/instantiation and offline render contracts before device hosting. Test a real filesystem bundle in the standard system/user directories, UTF-8 metadata, load failure and unload/reentrant Close. Keep legacy Carbon float ABI work as a separate documented contract task requiring an executable fixture.

## 15. How the next wave should perform those tasks

Use the root guest builder and current-source framework artifacts with explicit dependency provenance. Preserve watchdog logs, return statuses, final success markers and hashes; do not turn successful compile/link into runtime PASS. Build minimal original bundles and compare selector arguments and resulting PCM to independently generated expectations. Any later concurrent-disposal support should introduce a shared in-flight lease at the common dispatch boundary and test callback self-disposal before broadening the documented guarantee. Maintain platform-layer fixes and avoid application-specific accommodations. This worker stops at the Wave 7 integration gate and has made no commits.
