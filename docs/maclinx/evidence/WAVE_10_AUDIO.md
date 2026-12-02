# Wave 10 audio integration — original Studio workload

## 1. What was investigated

Consumed the completed Wave 9 reader/converter and earlier AU, MIDI, graphics and
project findings. Read the existing OriginalAUHost/OriginalDSP interfaces,
AudioQueue input/output stop and disposal paths, ExtAudioFile conversion and
ownership, AudioFile close behavior, and the current CoreMIDI router's callback
retirement. Reviewed the project/UI integration and the independent public-engine
probe without editing their owners' files. Repository provenance and ownership
instructions remained in force.

## 2. What was discovered

Studio needed a narrow application audio boundary joining its existing model to
the public frameworks. Its model limits are broader than a compact bounded audio
fixture, so the engine must reject unsupported settings visibly. A failed media
load must remain distinguishable from an intentionally generated track. Rendered
buffer revisions and captured-buffer publication must distinguish old successful
data from a failed or pending operation. Initial queue priming contributes copied
frames before any asynchronous output callback and cannot prove playback.

Source review found a provisional temporary-file cleanup ownership defect and a
receipt-versus-processing race in both the UI and CLI MIDI acknowledgement. These
were corrected before integration; details are in section 11.

## 3. What was implemented

Added the agreed C interface and C++ engine. It supports one through eight tracks,
integral 8–192 kHz, and at most 1,048,576 stereo frames. Controls validate finite
frequency/gain/pan, preserve valid data after invalid mutations, and maintain
configuration/render revisions. Public ExtAudioFile import checks regular-file,
encoded-size, decoded-count, finite-sample and returned-geometry limits. A one-frame
lookahead rejects oversized media. Failed loads block tone fallback until explicit
recovery. Short successful media is zero-padded only within the requested render
interval.

Offline rendering creates fresh original AU hosts and calls their public selectors
for synthesis and neutral gain/delay/EQ/compressor processing. StudioMix applies
gain and constant-power pan once. Only a complete finite render whose AU teardown
succeeded replaces the previous buffer. Float32 WAV export goes through public
AudioFile/ExtAudioFile, checks the owning file close, and publishes by sibling-file
rename after success. Capture export is separate.

Playback and capture use preallocated AudioQueue buffers. Application callbacks
perform bounded checks/copies, enqueue calls and lock-free counter updates. Control
code handles EOF drain, stop/dispose and error retention. Capture is finite-checked
and published only after callbacks drain. Process-local CoreMIDI injection reaches
a virtual destination, whose bounded callback queue is drained on the control
thread for the next render. No decoder, synth, numerical library, framework shim
or Linux-native substitute for the actual application was added.

## 4. Which files were modified

Owned files, all under `tests/maclinx/integration`:

- `StudioAudio.h`: serialized C interface, bounds, ownership and counter contract.
- `StudioAudio.cpp`: public-framework application engine.
- `StudioAudioBuffers.h`: actual production copy/geometry helpers.
- `studio_audio_buffers.cpp`: independent Linux tests of those exact helpers.
- `STUDIO_AUDIO.md`: detailed behavior, provenance, public references and limits.

Desktop owns StudioApp, project persistence and graphics preview. DSP owns
StudioMix, its numerical tests and `studio_integration_probe.cpp`. Root owns
CMake, manifests, links, packaging, evidence integration and commits. No framework,
submodule, gitlink or unrelated file was edited by this worker in Wave 10.

## 5. Which public references were used

- [ExtAudioFileRead](https://developer.apple.com/documentation/audiotoolbox/extaudiofileread(_:_:_:))
- [ExtAudioFileWrite](https://developer.apple.com/documentation/audiotoolbox/extaudiofilewrite(_:_:_:))
- [ExtAudioFileWrapAudioFileID](https://developer.apple.com/documentation/audiotoolbox/extaudiofilewrapaudiofileid(_:_:_:))
- [ExtAudioFileCreateWithURL](https://developer.apple.com/documentation/audiotoolbox/extaudiofilecreatewithurl(_:_:_:_:_:_:))
- [AudioQueueNewOutput](https://developer.apple.com/documentation/audiotoolbox/audioqueuenewoutput(_:_:_:_:_:_:_:))
- [AudioQueueNewInput](https://developer.apple.com/documentation/audiotoolbox/audioqueuenewinput(_:_:_:_:_:_:_:))
- [AudioQueueStop](https://developer.apple.com/documentation/audiotoolbox/audioqueuestop(_:_:))
- [AudioQueueDispose](https://developer.apple.com/documentation/audiotoolbox/audioqueuedispose(_:_:))
- [MIDIDestinationCreate](https://developer.apple.com/documentation/coremidi/mididestinationcreate(_:_:_:_:_:))
- [MIDIReadProc](https://developer.apple.com/documentation/coremidi/midireadproc)
- [MIDIEndpointDispose](https://developer.apple.com/documentation/coremidi/midiendpointdispose(_:))

All code and vectors are original. Existing licensed repository helpers were
reused through their interfaces. No restricted Apple source, CoreCrypto, Logic Pro
material, proprietary media, disassembly, unauthorized framework binary or copied
external implementation was used.

## 6. Which architectural decisions were made

Keep Studio as an application above public AudioToolbox/AudioUnit/CoreMIDI APIs.
Reuse the original Wave 7 DSP through its host and the DSP agent's single mixing
helper. Do not call private backend interfaces. Render ahead on the serialized
control thread; keep current rendered storage immutable while playing. Use
transactional data publication and retain callback contexts if teardown fails.
Own the underlying AudioFileID during export so final close errors are observable.

MIDI transport availability is optional for offline rendering and is reported
separately. Receipt publication uses release/acquire ordering. Queue counters
include priming and describe copied data, not hardware position, audible output
or latency. Borrowed capture access is unavailable until its queue is disposed.
Process-local MIDI and synthesized samples are never described as physical input.

## 7. Which commands were executed

Reproducible worker command:

```sh
source /workspace/scratch/e9123e96c05b/campaign/env.sh
python3 /workspace/scratch/e9123e96c05b/campaign/wave10-audio/verify.py
```

The script records exact argument arrays, return codes, logs, source hashes,
binary/object hashes and actual object-format checks in
`campaign/wave10-audio/report.json`. Native commands use Clang 19 C++17 with
`-Wall -Wextra -Werror`, normal `-O2` or ASan/UBSan with recovery disabled. The
sanitizer execution sets only `ASAN_OPTIONS=detect_leaks=0` for this environment's
unavailable LeakSanitizer tracing prerequisite; ASan/UBSan remain active.

Darwin compilation uses `-target x86_64-apple-macos11.0`, the actual repository
source SDK, source libc++, `-stdlib=libc++`, Blocks, C++17 and strict warnings.
Both engine and buffer-test objects were inspected with `llvm-readobj
--file-header`, confirming real 64-bit x86-64 Mach-O objects. Root separately ran
integrated CMake/CTest and the real guest-builder/link/package commands.

## 8. Which tests passed

Native actual production copy-helper tests pass **49,735 checks** normally and
under ASan/UBSan. Coverage includes varied block sizes, the full 1,048,576-frame
capacity, short tails, capture caps, exact byte roundtrip, invalid cursor/alignment,
overlap/address-wrap rejection, unchanged failure outputs and guard bytes. The
helpers are the same functions called by production engine callbacks.

Final strict Mach-O compilation passes for both owned C++ translation units. Root's
integrated **32 CTest entries pass**, as recorded in `campaign/wave10-ctest.log`.
Root also compiled/linked the complete ten-source Studio application, six-source
public integration executable and two-source project probe against the eight
hash-verified current framework/bridge replacements plus identified real lower
dependencies. The application was signed and its signature pages verified. Signed
application executable SHA256:
`795d47e1950c48f7c5074c4bfebfbe2500a5309b34e7b95d3dfeb9f644556b86`.
These are build/link/signature results, not application execution.

## 9. Which tests failed

No final worker compile or native test stage failed. Expected invalid-argument
cases are passing negative assertions, not ignored failures. No warning was
suppressed and no assertion was weakened. The review corrections were source
findings in the provisional implementation, not claims of observed guest crashes.

## 10. Which tests could not be executed

The public engine probe, Studio GUI/audio smoke path, AudioQueue playback, recording,
MIDI-to-AU application and real export/reimport assertions have not run in a guest.
The environment lacks a working Maclinx guest/display/audio device. The native
copy and mixing tests do not emulate AudioQueue, execute an AudioUnit host, or prove
callback stop/disposal behavior. No audible output, physical recording, device
clock, latency, underrun performance, physical MIDI or macOS comparison is claimed.

The integration CLI defaults to offline public-framework assertions; optional
playback and MIDI remain separately reported. Capture is an actual opt-in GUI/API
path, explicitly unexecuted here. No generated capture substitute was added.

## 11. Which regressions were introduced and resolved

The provisional export cleanup originally unlinked its stored pathname whenever
publication failed. Because that pathname was assigned before mkstemp succeeded,
a failed creation could remove a path the operation never owned. A created flag
now becomes true only after successful mkstemp; cleanup requires that ownership.
Root independently identified and confirmed this correction.

Independent audio/DSP review found a MIDI acknowledgement race in the UI and CLI:
an event could arrive after ProcessMIDI but before a newer receipt snapshot, which
then incorrectly authorized rendering. Owners now use the receipt observed before
successful processing as the applied lower bound. Engine receipt publication uses
release/acquire synchronization. No concurrent guest test has executed this path.

DSP review tightened priming evidence: up to 3,072 copied frames can precede an
actual output callback. Header/docs and UI labels now state priming inclusion;
the optional playback probe renders 4,096 frames so its target exceeds priming.
Root and DSP found no further actionable ownership/finite-capture/geometry defect
in the completed bounded review. Their review is not device fault-injection proof.

## 12. Which technical limitations remain

The application is a compact validation workload: eight tracks, bounded memory,
stereo interleaved float32, render-ahead playback, neutral fixed AU chain, and no
live DSP graph, automation editor, transport synchronization, limiter or hardware
latency estimate. Track sums may exceed two. Media codecs/resampling/channel
mapping are delegated to AudioToolbox and remain subject to its actual capabilities.

All control operations are serialized. File I/O is synchronous; regular-file
checks are not race-free pathname or elapsed-time guarantees. Atomic rename is
not a crash-durability guarantee. Callback storage/arithmetic is tested natively,
but framework callback scheduling, device failures and full engine races require
guest qualification. Application callbacks avoid their own allocation/locks;
framework/server internals and end-to-end hard real-time behavior are unqualified.

MIDI supports explicit three-byte note-on/off messages and a 64-message inbox.
It does not support running status, SysEx, MIDI 2.0, physical discovery, timestamp
scheduling or live rerendering. State affects the next generated track-zero render;
file media ignores it. Capture adoption is transient unless exported and referenced
by the persisted project. Header/docs precisely define stale data and counters.

## 13. Which dependencies block further progress

Execution needs a coherent installed guest runtime with matching current framework
and native bridge artifacts. The build uses genuine, identified real dependencies;
it does not replace missing APIs with availability stubs. GUI/display, sound server,
audio device and optional physical MIDI prerequisites remain absent here. Root's
`wave10-studio-integration/report.json` and final `WAVE_10_BUILD.json` identify link
inputs separately from guest-execution status.

## 14. Which tasks should be assigned next

In the next development cycle, execute the frozen public offline probe in a matching
guest first, then run Studio's real UI smoke tests. Qualify WAV import/export,
invalid-media recovery, note receipt/processing, playback beyond priming, stop/retry
and bounded capture on an explicitly selected available input. Keep hardware
performance and continuous live rendering as separate work packages, rather than
claiming them from this offline/control architecture.

## 15. How the next cycle should perform those tasks

Match the exact source/artifact hashes before execution. Use original arithmetic
signals and public API probes with deadlines; preserve nonzero exits, explicit
blocked status and missing success markers. Run Linux-native tests only for the
actual portable production helpers. Do not count them as a substitute guest app.
Diagnose any public API failure at its responsible lower layer, retaining the
application's delegation and error propagation. No commits/pushes were made by this
worker; root owns publication.

Frozen source hashes are in `campaign/wave10-audio-sources.sha256` and the worker
JSON. Engine SHA256 is
`56a5d12282343b89138568021f5c1d31d57a2811754968d43d3179f53fe8d72e`;
header SHA256 is
`5e7115ec237db5c333ac4471e7b3572c909a5d3d2a48ba69700690d55942eaa9`.
