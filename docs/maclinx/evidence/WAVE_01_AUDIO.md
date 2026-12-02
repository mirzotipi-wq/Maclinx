# Wave 01 — Audio reconnaissance (work packages 04–06)

Base inspected: `54f6d47bbcee71b7682c62b6492aa1faf10a6960` on `master`.
Scope: 04 CoreAudio/Linux backend; 05 AudioToolbox/AudioUnit; 06 CoreMIDI.
Evidence level: source inspection and read-only environment probes. No framework compilation, linking, guest execution, audio capture, or performance qualification was performed in this work package. Existing test source is evidence that a test exists, not that it passes in this campaign.

## 1. What was investigated

Read root `AGENTS.md`; `rg --files -g AGENTS.md` found no nested instruction files in this initial checkout. Read the complete campaign request. Inspected the audio CMake files, HAL API dispatch/base classes, PulseAudio device enumeration and stream implementations, optional native PipeWire classes and shared client boundary, listener registries, AU component discovery/dispatch/lifecycle, AUHAL/ring buffer, graph lifecycle, converter selection, PCM converter surface, and CoreMIDI headers and stubs. Inspected representative current tests and main CI. Did not initialize submodules.

Primary locations:

- `src/CoreAudio/CoreAudio/`: exported HAL APIs, object/property handling, host clock, listeners, PulseAudio/PipeWire backends.
- `src/libpipewire/`: shared PipeWire client and volume/portal support; audio shares this layer with capture frameworks.
- `src/CoreAudio/AudioToolbox/`: component registry, AU dispatch, graph, converter/PCM/resampling, queues, audio files, extended audio files, MusicSequence/MusicPlayer.
- `src/CoreAudio/CoreAudioComponent/`: output units, converter, mixers, EQ, AUHAL, ring buffer.
- `src/CoreAudio/AFAVFormatComponent/`: native PCM file component plus FFmpeg-backed formats.
- `src/frameworks/CoreMIDI/`: constant definitions, generic C stubs, empty Objective-C classes.
- `tests/coreaudio/`, `tests/src/audio*`, `tests/src/coreaudio*`, and `src/libpipewire/tests/guest/`.

## 2. What was discovered

### Architecture and maturity

This tree already has substantial audio work. It must not be treated as a blank or stub-only Darling checkout.

The active default HAL is PulseAudio. `AudioHardware.cpp` creates a system object, role/default objects, and discovers actual PulseAudio sinks/sources as dynamic device objects. `AudioHardwareImplPADevice.cpp` implements detailed snapshots, transport/data-source mapping, formats/rates, volume, mute, channel layouts, device properties and notifications. Stream I/O uses `PADispatchMainLoop`, which serializes PulseAudio work using GCD. Input/output stream classes synthesize sample/host timestamps using actual stream timing where available. These mechanisms are present in source; their runtime correctness is not established by this inspection.

Native PipeWire support already exists, including `src/libpipewire/pipe_client.c`, `pipe_volume.c`, `PWConfig`, and HAL stream classes. `cmake/PipeWire.cmake` deliberately defaults `ENABLE_PIPEWIRE=OFF`, labels the backends untested/known broken, and identifies fixed default devices without stream configuration as a blocker. If explicitly built and the server is reachable, `usePipeWire()` chooses it for the process instead of the PulseAudio backend. Retain the default until concrete device/format/lifecycle defects and guest tests are resolved. PulseAudio may serve a PipeWire host through pipewire-pulse; this is distinct from the native backend.

`AudioUnit.framework` is intentionally an empty framework reexporting `AudioToolbox.framework`, not evidence of missing AU v2 functionality. `AUComponent.cpp` dispatches initialization, properties, parameter get/set, rendering, reset and output start/stop through `ComponentDispatch.h`. The manager supports modern factories and legacy Carbon components. The built-in component supplies HAL/default/system/generic output, conversion, mixers and EQ. The graph applies connections through public `AudioUnitSetProperty` calls; this layering should be preserved.

AudioToolbox contains original native PCM conversion and sample-rate conversion (`PCMConverter.cpp`), with format/layout/packing/endian/channel-map logic and a sinc-style resampler. FFmpeg is the compressed-codec/file fallback. CMake currently requires FFmpeg and PulseAudio development files, while wrapped FFmpeg libraries are optional at runtime. Native PCM operation without FFmpeg is an intentional existing capability. ExtendedAudioFile, AudioQueue input/output, graph and music-sequence code are substantive, not all stubs. Some base-class queue functions intentionally return `unimpErr` and are overridden by concrete classes; counting base stubs as whole-framework absence would be wrong.

CoreMIDI is fundamentally different: `CoreMIDI.m` implements approximately 100 generic `void* Function(void)` stubs returning NULL. `CoreMIDI.h` declares the same incorrect signatures. `MIDIServices.h` declares property strings but omits the public client/port/endpoint/packet service types and functions needed to compile an ordinary C MIDI client. `MIDIServices.m` defines strings with existing black-box provenance comments. MIDI service execution, virtual endpoints, timestamps, packet handling and a Linux MIDI transport are not implemented by these files.

### Prioritized concrete gaps

| Priority | Finding and source evidence | Suggested original regression / repair |
|---|---|---|
| P0 | CoreMIDI calls return NULL through incorrect signatures: `src/frameworks/CoreMIDI/src/CoreMIDI.m:33+`, `include/CoreMIDI/CoreMIDI.h:34+`. An OSStatus caller can observe numeric success while output references remain uninitialized. | Correct documented C ABI and types for a bounded MIDI 1 subset; add C/C++ header and structure layout tests; implement packet builders, client/port/virtual-endpoint lifecycle and delivery before a Linux transport. Unsupported functions must report a documented failure instead of fabricated success. |
| P0 | `AudioComponentManager::instantiate` acquires `m_componentsMutex` then `m_componentInstancesMutex` (`AudioComponentManager.mm:325,355`); `dispose` acquires them in the reverse order (`:382,390`). This admits a two-thread lock cycle. | Synthetic factory with barriers; concurrent creation/disposal and callback reentry, with a bounded timeout and sanitizer build where practical. Establish a single lock order; avoid holding registry locks across arbitrary plugin callbacks where possible. |
| P0 | Block listener removal frees `BlockRegistration` at `AudioObjectListenerBlocks.cpp:136–140`, but `AudioHardwareListenerRegistry::fire` copies raw context pointers then drops its mutex before invoking them (`AudioHardwareListenerRegistry.cpp:61–76`). Removal can free a registration after snapshot and before delivery. | Deterministic barrier-controlled remove-versus-deliver test; protect copied registrations through owned delivery records/lifetime management at the registry boundary. Do not fix by blocking the realtime thread or leaking registrations indefinitely. |
| P1 | `MusicDevice.cpp:28–64` does not dispatch MIDIEvent/SysEx/StartNote/StopNote and always returns `unimpErr`. The documented selectors/procedure types are already in `include/AudioToolbox/MusicDevice.h:74–105`, and AU dispatch infrastructure exists. | Route the four functions through the existing component dispatch path. Register an original minimal test instrument that records exact status/data/offset/pointer arguments and returns sentinel errors. Then render a deterministic waveform. |
| P1 | `AudioComponentManager.mm:61–63` releases a bundle borrowed via `CFArrayGetValueAtIndex`, then releases the containing array at `:66`. Also `CFStringGetCStringPtr` results are assigned directly to `std::string` (`AudioComponent.mm:36`, `AudioComponentManager.mm` registration paths), although the public API can return NULL. | Fix ownership and use a checked UTF-8 conversion helper. Synthetic bundles with non-ASCII names and paths; factory discovery/disposal under an allocator sanitizer. Check array creation failure before use. |
| P1 | `AudioComponentManager.mm:30–42` searches `/System/Library/Components`, `/Library/Components`, and the user Audio Plug-Ins directory, but omits the standard system-wide `/Library/Audio/Plug-Ins/Components`. | Add the public documented Audio Unit locations while retaining existing inherited component paths. Use temporary synthetic component bundles and verify discovery precedence/order without any proprietary plugin. |
| P1 | `AudioComponentManager.mm:358–364` leaves a non-NULL output instance when its factory returns NULL. Failed `Open` calls `dispose` before incrementing the instance count (`:368–375` versus `:395`), causing the count to become negative. `dispatchCall` and `AudioComponentInstanceCanDo` dereference a potentially NULL interface for a stale/invalid internally tagged ID. | Factory-return-NULL, Open-failure, unknown/stale-ID tests. Publish an instance only after success or reliably roll back; make failed creations leave a null out reference and preserve counts. |
| P1 | Pulse stream initialization can leave `m_stream` NULL but still return a non-NULL C++ stream object (`AudioHardwareStreamPA.cpp:32+`), so `AudioHardwareImpl::start` inserts it and returns success. Record/playback connect results are ignored (`AudioHardwareStreamPAInput.cpp:164+`, `AudioHardwareStreamPAOutput.cpp:165+`). | Injectable backend failure tests plus a private-server unavailable/disconnect guest test. Propagate actual creation/connect failure; track asynchronous failure explicitly. Do not equate accepted creation with PCM output. |
| P1 | Stream object listeners are accepted and discarded by `CheckStreamListenerTarget` and Add/Remove (`AudioHardware.cpp:230–236,330–353`). The rationale that formats never change is contradicted by writable stream formats and nominal-rate setters. | Register on stream virtual/physical format, change a supported rate while stopped, and verify actual notification delivery with correct stream ID/address. Forward device format changes through the shared stream object model. Existing test only checks add/remove success. |
| P1 | Native PW `getCurrentTime` assigns `double(frames) / rate` to `mSampleTime` (`AudioHardwareImplPW.cpp:599–603`), but the documented unit is sample frames, not seconds. Its device clock also sums frames advanced by every stream, so multiple IOProcs can double-count device time. | Separate host/sample clock conversion from callback totals; test monotonic frame time and agreement across two concurrent streams at 44.1/48/88.2/96 kHz. |
| P1 | Native PW `stop` holds `m_procMutex` while joining the pump and notifying listeners (`AudioHardwareImplPW.cpp:570–590`). A callback querying running state or a listener calling `hasActiveStreams` takes the same lock. This admits deadlock. | Reentrant stop/property-query listener tests with barriers and timeout. Detach ownership under the lock, release lock before join and notification, and retain callback lifetime safely. |
| P1 | Native PW validates only PCM + float + interleaved (`AudioHardwareImplPW.cpp:549–555`), yet the shared client negotiates native float32. Float64, wrong endian, inconsistent byte layout, non-finite rate and excessive channel counts are not properly rejected by `PWStreamConfigForASBD`. Pulse float mapping likewise chooses float32 without validating bit depth (`AudioHardwareImplPA.cpp:694–754`). | Table-driven format negotiation tests derived from ASBD: exact valid supported forms and explicit rejection of unsupported ones. Validate bit depth, rate finiteness/range, channel count, endian/packing and buffer byte arithmetic before opening a stream. |
| P2 | PW reports buffer range 64–4096 (`AudioHardwareImplPW.cpp:261–265`) but delegates setters to a base implementation accepting only 128–2048 (`AudioHardwareImpl.cpp:29,402+`). Base byte-size setter lacks the corresponding range/size checks. | Boundary/property consistency tests for 32,64,128,256,512,1024,2048,4096 frames, byte equivalents and malformed sizes. Report backend-supported values; do not pretend unsupported low latency is accepted. |
| P2 | HAL base `getCurrentTime` and nearest-start-time clear the timestamp and return success; translate-time copies its input without conversion (`AudioHardwareImpl.cpp:475–493`). PA does not override these despite supplying callback timestamps. Start-at-time arguments are ignored (`AudioHardwareImpl.cpp:87–100`). | API-level clock tests independent of callback timestamps. Implement supported conversions from measured clock state or return a truthful supported error for unavailable scheduling. |
| P2 | `AudioComponentInstantiate` never calls its completion handler (`AudioComponent.mm:268–271`); validation always says Passed (`:319–322`); configuration info returns an empty dictionary with success. `AudioUnitProcess*` return `unimpErr`. | Completion-exactly-once and invalid-component tests. Keep unsupported API states visible in inventory; implement only documented supported options. |
| P2 | AUHAL allocates/grows planar playback storage during `doPlayback` and recording scratch in `RenderBus` (`AUHAL.cpp:134+,572+`); PA input resizes scratch in the capture callback. Queue paths also contain mutex/allocations. PW uses a mutex/condition-variable wake and timed pump; it is not performance-qualified realtime audio. | Preallocate by negotiated maximum slice sizes at initialization; test allocation-free steady state. Measure actual continuity, callback distribution and CPU only on a real runtime/server; do not infer performance from ring-buffer atomics. |
| P2 | PA unsigned 24-bit conversion processes 32-bit words even for packed 3-byte samples (`AudioHardwareStreamPA.cpp:169+`). The sample-spec mapper admits packed 24-bit unsigned PCM. | Known byte vectors for packed/unpacked 24-bit, both endian orders, boundary byte lengths; route through correct sign-bit conversion or reject unsupported input. |
| P2 | Legacy `AudioDeviceGetProperty*` ignores `inChannel`; `AudioDeviceSetProperty` ignores both channel and direction (`AudioHardware.cpp:460–505`). | Equivalence tests comparing deprecated wrappers with AudioObject properties at channel-specific input/output addresses. |

These are source-confirmed code conditions or explicitly stated race consequences; none has yet been reproduced through a built framework in this campaign. Native PW is disabled by default, which limits immediate exposure but does not make its code correct.

## 3. What was implemented

No implementation changes in Wave 01 by this worker. Read-only reconnaissance was the assigned integration boundary.

## 4. Which files were modified

Only this temporary handoff note outside the Git checkout: `campaign/wave01-audio.md`. No repository changes, commits, pushes, or submodule initialization.

## 5. Public references used

Only public Apple API documentation was browsed. No external implementation was copied, no Logic Pro materials were accessed, and no restricted Apple source was inspected.

- AudioTimeStamp (sample-time units and validity flags): https://developer.apple.com/documentation/CoreAudioTypes/AudioTimeStamp
- MusicDeviceMIDIEvent public signature: https://developer.apple.com/documentation/audiotoolbox/musicdevicemidievent(_:_:_:_:_:)
- AudioComponentPlugInInterface (Open/Close/Lookup boundary): https://developer.apple.com/documentation/audiotoolbox/audiocomponentplugininterface
- MIDIPacketList: https://developer.apple.com/documentation/coremidi/midipacketlist
- MIDIPacketListAdd (capacity failure and variable packet list contract): https://developer.apple.com/documentation/coremidi/midipacketlistadd(_:_:_:_:_:_:)
- MIDI Services: https://developer.apple.com/documentation/coremidi/midi-services?language=objc

Repository source was inspected under its notices. `CoreAudioUtilityClasses` is inherited Apple sample utility code carrying an explicit reuse/modification/redistribution license notice; only its build inclusion/license header was reviewed for this report, not used as an implementation template. Keep future original fixes in the repository-owned layers where possible and retain provenance/license notices. Existing test comments claiming macOS black-box observations are inherited assertions; this campaign did not reproduce them.

## 6. Architectural decisions / recommendations

1. Preserve the active PA HAL, existing PCM converter, native audio-file path, AU component registry and graph structure. Repair demonstrated defects instead of replacing them.
2. Keep native PipeWire opt-in while building a real registry/property/format lifecycle over `src/libpipewire`; do not add a second unrelated PipeWire binding in the HAL.
3. Implement MusicDevice calls at the established AudioToolbox component dispatch layer. Do not synthesize audio in CoreMIDI or bypass AU public interfaces in a reference application.
4. Build CoreMIDI’s typed public API and in-process virtual endpoint lifecycle first. Add ALSA/PipeWire MIDI transport behind it afterward; do not represent the virtual-only subset as hardware MIDI integration.
5. Distinguish portable helper tests, framework guest tests, captured PCM verification, and performance qualification in every report.

## 7. Commands executed

- `pwd`, `cat AGENTS.md`, scoped `rg --files -g AGENTS.md`, and reads of the supplied campaign text.
- `git status --short`, `.gitmodules` metadata read (no source read in restricted submodule paths), and `git ls-files tests`.
- Scoped `rg`, `sed`, `cat`, `wc`, `nl` for the files listed above, main CMake/CI, and audio test sources. Important: normal `rg --files tests` omits many tracked tests because of ignore rules. Use `git ls-files tests` or scoped `rg --no-ignore` for accurate inventory.
- Python `shutil.which` and `pkg-config --modversion` probes for compilers/build tools, runtime/audio commands and development packages; existence checks for audio device/server paths.
- Public documentation search through the web tool, restricted in usage to official Apple documentation.

## 8. Tests passed

None executed by this worker during read-only Wave 01. Existing tests must remain marked “source present; campaign execution pending.” Root independently reported five mldr host tests passing; that is outside audio evidence.

## 9. Tests failed

No audio tests were executed, so no audio test failure is claimed.

## 10. Tests that could not be executed / environment

At the time of this worker’s probe, GCC/G++ and pkg-config existed; clang/clang++, cmake, ninja, darling, pactl, pulseaudio, pipewire and pw-cli were absent from PATH. pkg-config could not find libpulse, libpipewire-0.3, libavcodec, libavformat or libswresample. `/dev/snd`, `/run/user/0/pulse/native` and `/run/user/0/pipewire-0` were absent. This is a point-in-time environment observation, not a permanent blocker: root subsequently reported installing CMake and downloading Clang 19.

Full/guest tests need initialized approved dependency submodules, configured SDK/framework build, a Mach-O toolchain/runtime and private virtual audio server. No hardware latency/stability result is available.

## 11. Regressions introduced and resolved

None; no repository modifications in this work package.

## 12. Remaining limitations

- Source inspection does not establish compilation or runtime success for any framework entry.
- No native PipeWire device registry/hotplug validation; no Linux MIDI backend.
- No actual captured PCM in this campaign yet. Existing HAL tests that count callbacks or play silence are useful lifecycle/timing tests, not proof of produced nonzero audio.
- Existing output-latency test compares two values derived from the same backend timing; it is not an independent end-to-end measurement.
- Existing coreaudio tests use volatile/shared variables in places; sanitizer cleanup may be needed before treating concurrency outcomes as rigorous.
- No AU v3 hosting claim. AU v2 effects/instrument/state/parameter/render compatibility requires original plugins and a guest host.
- No comprehensive parser or numerical review of the sizable AudioFile/ExtendedAudioFile/PCM implementation was completed. Preserve those implementations and use their existing substantial regression suites before extending them.

## 13. Dependencies and useful existing tests

Dependency order: guest Mach-O/runtime + libSystem/GCD/C++ → CoreFoundation/Foundation → CoreAudio HAL + wrapped PA/PW → AudioToolbox/component registry/converter/queues → built-in and synthetic AU v2 components → original multi-framework reference workload. CoreMIDI has a parallel CF/Foundation/lifecycle branch feeding MusicDevice event dispatch. Compressed-file support additionally requires wrapped FFmpeg; native PCM does not require it at runtime.

Portable source tests suitable for GCC now (actual existing production helpers; no synthetic replacement implementation):

| Helper | Existing test and production source |
|---|---|
| SPSC PCM ring | `src/CoreAudio/CoreAudioComponent/tests/AURingBufferTest.cpp` + `AURingBuffer.cpp` |
| Float mixer sum | `src/CoreAudio/CoreAudioComponent/tests/MixerSumTest.cpp` + `MixerSum.cpp` |
| HAL listener matching | `src/CoreAudio/CoreAudio/tests/AudioHardwareListenerRegistryTest.cpp` + `AudioHardwareListenerRegistry.cpp` |
| PA device ID registry | `src/CoreAudio/CoreAudio/pulse/tests/PADeviceRegistryTest.cpp` + `PADeviceRegistry.cpp` |
| PA property mapping | `src/CoreAudio/CoreAudio/pulse/tests/PADeviceInfoTest.cpp` + `PADeviceInfo.cpp` |

Suggested command form after read-only wave: `g++ -std=c++17 -pthread <production.cpp> <test.cpp> -o <scratch-output>`, then execute with a timeout. Add ASan/UBSan where supported. Preserve assert-enabled builds; these tests use `assert`.

Guest regressions already present:

- `tests/coreaudio/test_auhal.c`, `test_io_race.c`, `test_stream_formats.c`, `test_object_ids.c`, `test_device_uid.c`, `test_device_list_notifications.c`, `test_output_latency.c`, `test_hal_rate.c`, `test_hal_rate_follow.c`, `test_hal_properties.c`, `test_hal_transport.c`, `test_hal_volume.c`, `test_hal_external.c`, `test_default_device_mute.c`, `test_audiofile.c`.
- `tests/coreaudio/run-hal-tests.sh` builds on private fixtures but expects an installed runtime and externally built guest executables. Its default set runs only five HAL property cases. `test_auhal.c` explicitly cautions that some null sinks consume in large bursts, so elapsed-time checks cannot be naively reinterpreted as hardware qualification.
- `tests/src/audioconverter_pcm.c`, `audioconverter_compressed.c`, `audiofile_pcm.c`, `audiofile_open_errors.c`, `audiofile_packet_table.c`, `audiofile_type_tables.c`, `audiofile_types_for_strings.c`, `audiofile_junk_stderr.c`.
- `tests/src/audiounit_generic_output.c`, `audiocomponent_version_order.c`, `augraph_legacy.c`, `audiocodec_dispatch.c`, `audioqueue_input.c`, `audioqueue_properties.c`, `audioqueue_processing_tap.c`, `audioqueue_timeline.c`, `audioqueue_timepitch.c`, `audioqueue_tone.c`.
- `tests/src/audiotoolbox_music_*` covers sequence/track/edit/player time state; these files explicitly acknowledge missing CoreMIDI virtual destination support.
- `tests/coremidi-property-constants.m` tests constant values, not MIDI transport.
- `tests/audioqueue-timepitch-sink.py`, `tests/avaudioplayer-sink.py`, and `src/libpipewire/tests/guest/nssound_level.py` are useful existing captured-signal patterns; reuse infrastructure where applicable, without claiming their passed execution.

Main `.github/workflows/actions.yaml` performs Debian builds/artifacts and package overlap checking. It does not invoke these audio tests or a general `ctest` phase. Pure audio helper tests are not registered in their CMakeLists. `src/libpipewire/CMakeLists.txt` registers camera/screen host tests but no analogous audio helper suite.

## 14. Recommended next-wave assignments

Wave 02: add machine-readable test/diagnostic results that retain stage, failure category and unexecuted reason; integrate existing stub reports rather than counting exported symbols. Inventory typed ABI gaps and links. Establish portable helper CI to give later audio changes a meaningful fast gate.

Wave 06: first fix listener lifetimes, stream errors, format validation, clock correctness and property notifications; use existing PA tests plus new deterministic negative/reentrant tests. Next implement native PW device enumeration/stream configuration through the shared client. Only then enable opt-in virtual-server guest capture, hotplug/reconnect and timing experiments. Keep performance claims separate.

Wave 07: repair component manager ownership/lifecycle/locking and MusicDevice dispatch, then typed CoreMIDI packets/virtual endpoints. Build an original AU factory-based sine instrument + gain/pan/delay/EQ/compressor test collection, using the real public component and AU entry points. Add independent PCM output checks and then backend delivery; do not substitute a host-native DSP program for the guest integration milestone.

## 15. How the next wave should perform those tasks

Start with the five portable production-helper test binaries so that a build obstacle does not halt useful work. Add tests that reproduce each defect before modifying its layer. Avoid large rewrites and simultaneous edits to shared HAL/component files. Use a consistent owned callback lifetime abstraction, fixed lock order and negative API tests rather than more ad hoc success-returning stubs. Use private audio sessions and deterministic original signal generators for capture validation. Store sample rate, requested buffer size, actual callback sizes, duration, frame counts, capture discontinuities and backend errors separately; measure latency independently if claiming it.

### Representative capability inventory entries (source state only)

| Framework / API or subsystem | Source | State and evidence | Existing tests | Missing test / dependencies / complexity / importance / strategy |
|---|---|---|---|---|---|
| CoreAudio / PA device enumeration and properties | `src/CoreAudio/CoreAudio/pulse/AudioHardwareImplPA.cpp`, `AudioHardwareImplPADevice.cpp` | Partially implemented; dynamic server snapshots, IDs, property queries/setters and subscriptions | `tests/coreaudio/test_hal_properties.c`, `test_device_uid.c`, registry/info helper tests | Missing server-loss and stream format notifications; runtime/GCD/PA; high; critical; repair existing path |
| CoreAudio / PA I/O and timestamps | `src/CoreAudio/CoreAudio/pulse/AudioHardwareStreamPAInput.cpp`, `AudioHardwareStreamPAOutput.cpp` | Partially implemented; callbacks, host/sample timestamps, latency query; failure propagation gaps | `test_auhal.c`, `test_io_race.c`, `test_output_latency.c` | Missing captured continuity/failure matrix; PA/runtime; high; critical; validate actual stream state and PCM |
| CoreAudio / native PipeWire HAL | `src/CoreAudio/CoreAudio/pipewire/`, `src/libpipewire/pipe_client.c` | Partially implemented, explicitly disabled; three fixed role devices, no stream configuration | `src/libpipewire/tests/guest/hal_play.c`, `hal_volume.c` | Registry/clock/format/lifecycle and captured output; PW/GCD/runtime; high; critical; extend existing shared client |
| CoreAudio / property listener registry and blocks | `src/CoreAudio/CoreAudio/AudioHardwareListenerRegistry.cpp`, `AudioObjectListenerBlocks.cpp` | Partially implemented; mutex-protected snapshots, raw context lifetime race | `AudioHardwareListenerRegistryTest.cpp`, `tests/src/newer-sdk-symbols.m` | Concurrent removal and stream delivery; GCD/Blocks; medium; high; own callback snapshots |
| AudioToolbox / native PCM conversion and resampling | `src/CoreAudio/AudioToolbox/PCMConverter.cpp` | Partially implemented; native format/rate/channel conversion, production source not compiled here | `tests/src/audioconverter_pcm.c` | Matrix/numerical/memory and realtime checks; runtime/CF; medium-high; critical; preserve and extend |
| AudioToolbox / audio file and extended file | `src/CoreAudio/AudioToolbox/AudioFile.cpp`, `ExtendedAudioFile.cpp`, `src/CoreAudio/AFAVFormatComponent/AudioFileNativeFormat.cpp` | Partially implemented; native PCM formats, component dispatch and FFmpeg fallback | `tests/src/audiofile_*.c`, `tests/coreaudio/test_audiofile.c` | Parser robustness/roundtrip; CF/components/runtime; high; high; reuse native path, explicit unsupported formats |
| AudioToolbox / AudioQueue | `src/CoreAudio/AudioToolbox/AudioQueueInput.cpp`, `AudioQueueOutput.cpp` | Partially implemented; substantial concrete state/buffer/timing code; base stubs do not describe full queue | `tests/src/audioqueue_*.c`, `tests/audioqueue-reset-stress.c` | Captured data/races/overrun; HAL/converter/GCD; high; high; regress concrete implementations |
| AudioUnit / v2 component hosting and graph | `src/CoreAudio/AudioToolbox/AUComponent.cpp`, `ComponentDispatch.h`, `AudioComponentManager.mm`, `AUGraph.cpp` | Partially implemented; modern factory + Carbon selector dispatch, lifecycle/locking defects | `audiocomponent_version_order.c`, `audiounit_generic_output.c`, `augraph_legacy.c` | Original factories/failure/concurrency/state tests; CF/Carbon/runtime; high; critical; fix registry then add synthetic plugins |
| AudioUnit / instrument MIDI event dispatch | `src/CoreAudio/AudioToolbox/MusicDevice.cpp` | Stubbed; four functions return unimpErr despite existing public selectors | No targeted event dispatch test found | Exact selector/argument/errors + deterministic synth; component registry; low-medium; critical; use dispatchCall |
| CoreMIDI / services and packet handling | `src/frameworks/CoreMIDI/src/CoreMIDI.m`, `include/CoreMIDI/CoreMIDI.h`, `MIDIServices.h` | Stubbed, ABI incorrect; no real client/port/endpoint/packet lifecycle | `tests/coremidi-property-constants.m` only covers strings | Header/layout/packet bounds/virtual loopback/cleanup/backend; CF/Foundation then Linux MIDI; high; critical; bounded typed MIDI 1 implementation |
