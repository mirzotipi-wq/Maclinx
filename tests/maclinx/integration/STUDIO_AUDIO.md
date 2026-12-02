# Studio audio engine contract

`StudioAudio.h` is the application-local C boundary used by the original AppKit
workload and public-framework integration probe. `StudioAudio.cpp` calls the
public AudioToolbox, AudioUnit and CoreMIDI APIs. It is not a substitute framework
implementation, codec, numerical engine, or native Linux playback application.

## Supported workload

An engine has one integral sample rate from 8,000 through 192,000 Hz, one through
eight tracks, and a capacity from one through 1,048,576 stereo frames. Larger
project models remain valid documents but cannot be silently truncated into this
engine. Track frequency is finite, from 1 through 20,000 Hz and strictly below
Nyquist; gain is 0 through 2 and pan is -1 through 1. Defaults are 440 Hz, gain 1,
center pan, and unmuted. The application supplies its persisted track settings.

All control calls for an engine must be serialized. Configuration, file import,
rendering, export, and capture adoption require stopped playback and recording.
No model or AppKit object is retained. Destroy returns a failure while retaining
the engine if queue or MIDI teardown fails; retain that pointer for Stop/Destroy
retry. A failed Destroy begins teardown and does not authorize further rendering.

Each render creates fresh original AU hosts. Generated tracks use the sine
instrument with amplitude 0.25 and a configured frequency at frame zero. Imported
media enters the original effect input callbacks. The original gain, delay, EQ
and compressor are invoked through public AudioUnit selectors at neutral
settings. Their DSP is the existing Wave 7 implementation. The shared StudioMix
helper applies track gain and constant-power pan exactly once, after the AU chain.
There is no second AU pan or gain application and no limiter or normalization.
Summed samples can exceed amplitude 2. A new render becomes visible only after
all processing, finite measurement and AU host destruction succeed. Prior render
storage remains valid after a failed render, with revision information identifying
whether it belongs to the current configuration.

## Import and export

Import checks that the path refers to a regular file of at most 64 MiB before
opening it through ExtAudioFile. Client PCM is native interleaved stereo float32
at the engine rate. Decode, sample-rate conversion and channel conversion belong
to the existing AudioToolbox implementation. Actual codec availability is not
inferred from a filename or a successful engine creation.

Decoded data must be nonempty, finite, and within the engine frame capacity. The
reader checks each returned pointer, channel count, frame count and byte count.
One extra frame is requested after reaching the cap so an oversized file fails
instead of becoming a truncated success. A failed load retains prior media
storage but marks the track unavailable: render, rendered export and playback
remain blocked until a successful replacement or explicit ClearFile. Parameter
changes do not clear this failure. A successful load replaces media atomically.
Render starts each media track at its first frame; a shorter file contributes
silence after EOF within the explicitly requested render interval. There is no
automatic looping or generated-tone replacement for an unavailable file.

Export uses public AudioFile creation and ExtAudioFile wrapping/writing. Keeping
the AudioFileID under application ownership makes the final AudioFileClose status
observable. Output is stereo little-endian float32 WAV, preserving finite summed
amplitudes above one. A uniquely created temporary file in the destination
directory is renamed only after all writes and closes succeed. Only a temporary
file actually created by this operation is removed on failure. Existing
nonregular destinations, including symlinks, are rejected. Atomic replacement
does not claim crash durability, and pre-open filesystem checks are not a
race-free pathname or elapsed-time guarantee. File I/O is synchronous control work.

## Playback, recording and borrowed samples

Playback renders ahead. The three AudioQueue buffers each hold 1,024 stereo
frames. The application's callbacks perform bounded geometry checks, copy from
or into preallocated storage, call the public enqueue API, and update lock-free
status counters. They do not allocate application memory, acquire application
locks, perform file I/O, invoke DSP, or touch UI objects. This is a statement
about the application callbacks; it is not a claim that the framework internals,
host server, or end-to-end path is allocation-free or hard real-time.

`playbackFramesCopied` includes the initial control-thread queue priming, up to
3,072 frames. It does not measure played frames, heard output, hardware latency,
or physical drain. Poll GetSnapshot during playback. That control-thread call
requests asynchronous queue drain after the final bytes have been submitted,
then retires the queue only after its public running property becomes false.
Explicit Stop performs synchronous stop/disposal. Queues retained after a
teardown failure keep the corresponding playing/recording flag set so retry is
possible; the numeric error remains visible. Snapshot and PCM queries do not
erase the last error. A short buffer can be fully primed without an asynchronous
callback, so the optional public playback probe uses more than 3,072 frames.

Recording allocates its full bounded destination before queue start. A full
buffer stops requeueing and sets captureFull; control code must call StopRecording
to drain and finalize. Returned tail data is accepted while synchronous stop
drains, but is not requeued. Only after stop and disposal succeed does the engine
check every captured sample, compute meter values and publish the capture.
Failed or empty capture preserves the previous successful capture. Capture copy
counters describe the current/most recent attempt; capturedFrames and capture
meters describe the last successfully published buffer.

GetRenderedPCM and GetCapturedPCM return borrowed interleaved float32 storage.
Read or copy it only during serialized control work, and do not retain it across
mutation or destruction. The rendered buffer stays immutable during playback.
Capture access is rejected while a recording queue exists, including stop-retry
states; UI timers never read live capture storage. UseCapture makes an owning
copy into a track, but that source is session data. ExportCaptureWAV, then load and
persist the exported path, to retain it in a project.

## MIDI

The engine creates a virtual CoreMIDI destination and output port in its process.
Injection uses MIDIPacketList and MIDISend through those public APIs. Creation
failure remains visible as midiReady=false and midiStatus; offline rendering
remains available. No physical MIDI device or Linux MIDI transport is claimed.

The callback accepts explicit three-byte note-on/off messages into a 64-message
bounded queue. It performs no AU call. It rejects running status, SysEx,
unsupported channel messages and excessive packet geometry; it does not schedule
timestamps. midiReceived counts successfully queued supported messages.
midiDropped counts rejected message/packet or overlapping-callback cases, not a
measurement of physical transport loss. Receipt publication uses release/acquire
ordering. A control client should observe a receipt count, call ProcessMIDI, and
use that earlier observed count as its processed lower bound; a newer snapshot
after processing may include an event that has not yet been drained.

ProcessMIDI updates track zero's monophonic note state for the next offline
render. That render forwards the state through the original public AU MIDI
selector, where instrument range validation and synthesis occur. File media
ignores tone state. SetTrack or ClearFile restores the configured tone. MIDI
does not modify an already prepared playback buffer, and live performance or
sample-accurate device scheduling is outside this workload.

## Verification and provenance

`studio_audio_buffers.cpp` executes the exact production geometry/copy helpers in
`StudioAudioBuffers.h` on Linux. It covers partial tails, the full frame cap,
invalid cursors, partial frames, overlapping/wrapping spans, unchanged state on
failure, and guard bytes. It does not emulate an AudioQueue or prove framework
callback lifetime. Normal and ASan/UBSan execution pass 49,735 checks. LeakSanitizer
is disabled only in this environment because its tracing prerequisite is absent.

The engine compiles with the real source Darwin SDK, Clang 19, source libc++, and
`-std=c++17 -Wall -Wextra -Werror` into an x86_64 Mach-O object. The separate
`studio_integration_probe.cpp` is genuine public-framework code; its offline
assertions cover deterministic render/mixing, revisions, errors, file import,
WAV export/reopen and headroom. Optional playback and MIDI remain separately
reported. Compilation or linking does not run those assertions. This environment
has no working guest/display/audio device, so no engine playback, capture,
audible output, GUI, hardware timing or physical MIDI result is claimed.

All new code and sample patterns are original. Existing licensed repository
helpers are reused through their interfaces. No external implementation, media
recording, proprietary application input, restricted Apple source, CoreCrypto,
disassembly or unauthorized framework binary was used.

Public contract references:

- [ExtAudioFileRead](https://developer.apple.com/documentation/audiotoolbox/extaudiofileread(_:_:_:))
- [ExtAudioFileWrite](https://developer.apple.com/documentation/audiotoolbox/extaudiofilewrite(_:_:_:))
- [ExtAudioFileWrapAudioFileID](https://developer.apple.com/documentation/audiotoolbox/extaudiofilewrapaudiofileid(_:_:_:))
- [AudioQueueNewOutput](https://developer.apple.com/documentation/audiotoolbox/audioqueuenewoutput(_:_:_:_:_:_:_:))
- [AudioQueueNewInput](https://developer.apple.com/documentation/audiotoolbox/audioqueuenewinput(_:_:_:_:_:_:_:))
- [AudioQueueStop](https://developer.apple.com/documentation/audiotoolbox/audioqueuestop(_:_:))
- [AudioQueueDispose](https://developer.apple.com/documentation/audiotoolbox/audioqueuedispose(_:_:))
- [MIDIDestinationCreate](https://developer.apple.com/documentation/coremidi/mididestinationcreate(_:_:_:_:_:))
- [MIDIReadProc](https://developer.apple.com/documentation/coremidi/midireadproc)
