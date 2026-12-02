# Six original Audio Unit workloads

These are small, independently authored test components, with a real AUv2
factory/selector adapter and a public-API host. They are not copies of Apple
units or commercial plugins. Their purpose is to exercise component lifecycle,
properties, parameters, input callbacks, rendering, reset and MIDI dispatch.

`OriginalDSP.cpp` is the **single DSP implementation** used by both the actual
AU factories and the Linux numeric tests. A Linux pass validates this original
DSP implementation. It does not execute AudioToolbox, establish guest Audio Unit
compatibility or validate physical output.

## Components and parameters

All components use manufacturer `MxLx`, version `0x00010000`, and one stereo
output bus. Effects have one stereo input bus. The instrument has none. Parameter
IDs are zero based in the order shown, on global scope/element zero.

| Component / subtype / factory | Parameters and defaults | Original algorithm |
| --- | --- | --- |
| Sine / `MxSn` / `MXSineFactory` | Frequency 1–min(20000, rate/2) Hz, 440; amplitude 0–1, 0.25 | One sine voice; MIDI starts/restarts phase, velocity scales amplitude. |
| Gain / `MxGn` / `MXGainFactory` | Gain 0–4, 1 | Independent channel multiplication. |
| Stereo pan / `MxPn` / `MXPanFactory` | Pan −1…1, 0 | Left and right trims are cos(θ), sin(θ), with θ=(pan+1)π/4. No crossfeed/downmix. |
| Delay / `MxDl` / `MXDelayFactory` | Integral delay 1–4096 frames, 240; wet 0–1, 0.25; feedback 0–0.95, 0.25 | Fixed stereo ring; output=(1−wet)dry+wet·delayed; ring input=dry+feedback·delayed. |
| Simple EQ / `MxEq` / `MXEQFactory` | Coefficient 0–1, 0.25; low gain 0–2, 1; high gain 0–2, 1 | Per channel, low←low+a·(input−low); output=lowGain·low+highGain·(input−low). |
| Compressor / `MxCp` / `MXCompressorFactory` | Linear threshold 0.05–1, 0.5; ratio 1–20, 4; makeup 0–4, 1 | Linked stereo peak p; above threshold t, gain=(t+(p−t)/ratio)/p; then makeup. |

The pan is an equal-power stereo balance. The EQ is a two-band one-pole test
filter whose coefficient is exposed directly, not a calibrated frequency control.
The compressor is a static piecewise curve in linear amplitude, with no detector
envelope, attack, release, knee or lookahead. The delay has no interpolation or
parameter smoothing. These explicit test algorithms are not production music
processing claims. Finite arithmetic exceeding float32 magnitude saturates at
the finite float32 limit; there is no automatic clipping at ±1.

## Supported format and lifecycle

Only native-endian, interleaved float32 stereo PCM is accepted: 32 bits/channel,
eight bytes/frame and packet, one frame/packet, zero reserved field. The packed
flag may be absent with this exact stride. Other flags/layouts are rejected.
Rates must be finite within 8,000–192,000 Hz; the instrument rejects frequencies
above Nyquist. Input and output rates must match for effects. No resampling or
channel conversion is hidden in the adapter.

The maximum frame count is configurable from 1 to 4096 before initialization.
Each nonempty render requires a caller-owned output buffer of sufficient size,
one buffer/two channels, and a timestamp with a finite valid sample time.
Effects pull input through `kAudioUnitProperty_SetRenderCallback`. Input callback
errors propagate; replacement/incorrect input-buffer metadata is rejected before
any replacement pointer read. Internally supplied output buffers are unsupported.

Uninitialized render/reset and active format/max-frame changes fail explicitly.
`AudioUnitReset` clears delay/filter/oscillator history, active notes and pending
events while preserving parameters, formats and callbacks. Uninitialize also
clears history while preserving control values for reinitialization. Initializing
again with unchanged configuration is harmless. The caller supplies successive
sample times and calls reset for discontinuities; repeated-render caching and
multi-output graphs are outside this fixture's scope.

The kernels use fixed arrays and no allocation, mutex or blocking operation.
The AU adapter has a nonblocking atomic entry guard: overlapping/reentrant calls
to an instance return `kAudioUnitErr_CannotDoInCurrentContext`. This is a bounded
fixture policy, not a claim of general concurrent automation support. Instance
disposal must be serialized with all calls. The reusable host is single-owner.
Factory construction, registration, file output and host allocation occur outside
rendering. The host test's optional HAL callback only clears/copies precomputed PCM.
The original adapter's own render code allocates no heap storage and takes no
blocking lock, but caller callbacks and the framework are separate layers. The
current AudioToolbox component dispatch acquires a registry mutex; no end-to-end
public Audio Unit realtime/no-lock guarantee is claimed.

## Parameters, scheduling and MIDI

`AudioUnitSetParameter` requires offset zero. Immediate events use the actual
`AudioUnitScheduleParameters` public API. The bounded original component accepts
up to 128 combined parameter/MIDI events, prepares them before the next explicit
render, and requires every offset to fall within that render's frame count.
There is no spill into later buffers. Events with equal offsets retain insertion
order. An invalid batch schedules none of its members. Reset discards pending
events. Ramped events are rejected and the parameter metadata does not advertise
`CanRamp`. Add/remove render notifications are not implemented by these factories;
this workload explicitly prepares the next render rather than claiming general
pre-render notification support.

The sine instrument handles MIDI 1 note-on/note-off status bytes on channels
1–16, note/velocity bytes 0–127 and zero-velocity note-on as note-off. It is
monophonic: a new note takes over; only a matching note/channel ends the current
voice. Tuning is the original fixture's equal-tempered 440 Hz note-69 policy.
Note-on resets phase and updates the frequency parameter; velocity is linear
amplitude scaling. Unsupported controller, SysEx, StartNote/StopNote and other
messages return errors or have no selector. CoreMIDI host timestamps are not
converted into AU sample offsets by this code.

## Reusable public-API host

`OriginalAUHost.h` is C/Objective-C compatible. Its opaque host registers the six
components through `AudioComponentRegister`, creates instances, configures public
properties/callbacks and initializes them. Rendering calls `AudioUnitRender`;
it never enters an Engine directly. MIDI uses `MusicDeviceMIDIEvent`.

```c
OSStatus error;
MXAUHost *host = MXAUHostCreate(48000, 256, &error);
/* Check host/error, then serialize all calls. */
MXAUHostSet(host, MXOriginalGain, 0, 0.8f);
MXAUHostMIDI(host, 0x90, 69, 100, 0);
MXAUHostRenderChain(host, stereoOutput, 256, 0);
/* Increment sample time by frames; reset before a seek/discontinuity. */
MXAUHostDestroy(host);
```

Check every status in a real caller. Additional helpers expose individual-unit
rendering, immediate event scheduling, reset and the underlying AudioUnit for
public property inspection. `MXAUHostRenderChain` runs sine→gain→pan→delay→EQ→
compressor using preallocated intermediate buffers. Input references are valid
only for the render call and are cleared afterward. Studio may reuse this API;
UI/control and rendering must be coordinated by its owner.
Registration uses a setup-only mutex and retries entries that failed to register,
preserving component IDs that were already registered successfully.

The six exported factory symbols can be used in later original `.component`
packaging. This wave registers them in process. It does not install bundles or
claim filesystem discovery, sandbox loading, AUv3, generic UI, class-info preset
serialization, bypass, render notifications, latency properties or all AUv2
selectors. Unknown selectors/properties fail explicitly.

## Build and run lanes

Portable tests require only the C++ standard library and libm facilities:

```sh
g++ -std=c++17 -Wall -Wextra -Werror -pedantic \
  tests/maclinx/audiounit/OriginalDSP.cpp \
  tests/maclinx/audiounit/dsp_tests.cpp -o /tmp/original-dsp
/tmp/original-dsp
/tmp/original-dsp --output /tmp/portable-originals.f32le
```

Root integrates the same sources as `original_au_dsp` in the native CTest lane.
The optional output is **raw IEEE float32 little-endian, stereo interleaved,
48,000 Hz, 48,000 frames**, exactly 384,000 bytes. It is not a WAV container.
The fixture uses note 69/velocity 100 at frame zero, note-off at frame 36,000,
256-frame processing slices and a final shorter slice. Metadata is printed.

The real AU host consists of `OriginalDSP.cpp`, `OriginalAU.cpp`,
`OriginalAUHost.cpp` and `plugin_host.cpp`. Compile with the campaign's Darwin
Clang/source SDK, pinned libc++ headers, C++17 and blocks enabled. Link the actual
AudioToolbox, CoreAudio and CoreFoundation framework libraries. Do not substitute
Linux API shims or unresolved-symbol permissive linking.

```sh
original-au-host --output /tmp/guest-originals.f32le
original-au-host --output /tmp/guest-originals.f32le --play
```

The first command is offline by default and runs public API lifecycle/property/
numeric assertions before writing PCM. `--play` additionally feeds that already
rendered PCM through the real CoreAudio HAL. It requires the existing default
output format to be stereo native float32 at 48 kHz and does not reconfigure it.
It waits at most five seconds for sample copying after successful start; prior
HAL calls and teardown are additionally bounded by the external guest runner.
The `callback_frames_filled` field counts copied callback frames. The host stops
after copying; device drain and acoustic output are not measured. This optional
path plays already rendered PCM, not realtime AU processing. Callback copying/
start success is not proof of audible output, physical latency or hardware timing.
If HAL teardown fails, callback storage is retained until
process exit rather than freed while it might still be used; the command fails.

## Validation and evidence boundaries

The Linux tests use independent quarter-cycle sine values, rational gain/delay/
compressor vectors, equal-power pan identities and a geometric EQ impulse series.
They cover 44.1/48/88.2/96 kHz, 32–1024-frame blocks, the 4096-frame delay endpoint,
in-place/overlap policy, nonfinite data/controls, invalid dimensions, MIDI and
parameter offsets, queue capacity, stable equal-offset ordering, reset/history,
reinitialization, rejection preservation and finite overflow saturation. A
fail-new guard covers processing without C++ allocation. That guard is not an
instrumentation claim about every possible C library allocation.

The Mach-O host independently checks those public adapter paths and multiple
hand-calculated outputs, including batch rejection and Float32 parameter calls.
Its success marker is meaningful only after actual guest execution. Compilation,
linking, signatures and presence of its imports/exports are separate evidence
stages. Missing guest infrastructure must remain a blocker, never a pass.

## Public references and provenance

All code, DSP formulas as combined here, test vectors and generated PCM are
original. Public headers define the actual ABI; public documentation informed
selector use and error boundaries. No external implementation, Apple application,
proprietary assets, restricted source or CoreCrypto material was used.

- [AudioComponentPlugInInterface](https://developer.apple.com/documentation/audiotoolbox/audiocomponentplugininterface)
- [AudioComponentRegister](https://developer.apple.com/documentation/audiotoolbox/audiocomponentregister(_:_:_:_:))
- [AudioUnitSetParameter](https://developer.apple.com/documentation/audiotoolbox/audiounitsetparameter(_:_:_:_:_:_:))
- [AudioUnitScheduleParameters](https://developer.apple.com/documentation/audiotoolbox/audiounitscheduleparameters(_:_:_:))
- [AudioUnitRender](https://developer.apple.com/documentation/audiotoolbox/audiounitrender(_:_:_:_:_:_:))
- [AudioUnitReset](https://developer.apple.com/documentation/audiotoolbox/audiounitreset(_:_:_:))
- [MusicDeviceMIDIEvent](https://developer.apple.com/documentation/audiotoolbox/musicdevicemidievent(_:_:_:_:_:))
- [MIDI Association status-byte overview](https://midi.org/expanded-midi-1-0-messages-list)
- [MIDI Association note messages](https://midi.org/about-midi-part-3midi-messages)

The algorithms and supported subset are original workload policies. They do not
assert that any Apple instrument/effect implements these algorithms or limits.
