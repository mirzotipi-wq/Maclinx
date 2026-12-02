# Wave 09 — Numerical contracts and PCM extraction

This wave consumes the graphics/media ownership findings and the identified
guest-installation blocker from Wave 08. Three reusable independent engineering
contexts handled vDSP, CoreMedia time and AVFoundation/AudioConverter; the
coordinator integrated public headers, builds, tests and evidence. Native
numerical execution, Darwin ABI compilation and real-library links remain
separate evidence stages.

## 1. What was investigated

Reviewed the actual Accelerate umbrella and vecLib re-export hierarchy, typed
and generic vDSP declarations, existing FFT and vector kernels, vForce/BLAS/
LAPACK stubs, CoreMedia rational time/ranges/mappings, and the AVAssetReader
audio path through AudioConverter. Inspected callback error propagation and
sample/packet storage lifetimes before extending the reader.

## 2. What was discovered

Accelerate's umbrella did not expose the existing typed vDSP interface. Complex
FFT and several double/window entry points were generic stubs. Existing time
arithmetic rounded operands before combining them, losing cancellation and
representable products; large common scales used the wrong fallback. An
unsigned rounding carry could wrap to zero. Invalid ranges and empty clamping
also violated documented contracts.

The audio reader accepted output settings but returned stored packets instead
of the requested PCM. Lower AudioConverter callback errors were confused with
successful end-of-stream. The broad vForce/BLAS/LAPACK symbol lists still lack
correct public signatures and validated algorithms; exporting those lists does
not make them usable mathematical APIs.

## 3. What was implemented

The public Accelerate umbrella includes the same typed vDSP header used by the
library. Float complex in-place/out-of-place FFTs reuse the existing engine;
double complex transforms use an original radix-2 implementation. Typed setup,
destruction and transform declarations preserve C linkage. Float/double Hann,
Hamming and Blackman windows follow documented periodic definitions and half
length behavior. Checked span arithmetic bounds strided buffer access. Only
the corresponding generic stubs were removed.

CoreMedia now combines exact rational operands before rounding, uses the
documented maximum result scale, halves overflowing result scales and handles
the signed integer boundary. Range and mapping guards enforce duration/epoch
constraints. The public invalid-mapping constant is defined exactly once.
Production uses portable unsigned limbs; tests use an independent signed
128-bit oracle.

AVAssetReaderTrackOutput now builds requested interleaved PCM through the
public AVAudioFormat and AudioConverter interfaces. It validates settings and
actual converter output geometry, owns callback input until it can be released,
retains converter state across chunks, trims requested time ranges and transfers
output storage to CMBlockBuffer. Nil settings retain stored representation.
Unsupported or failed conversion reports failure instead of compressed fallback.
The lower converter preserves callback errors and actual produced packet counts.

## 4. Which files were modified

Production changes are confined to the Accelerate umbrella/vDSP, the three
CoreMedia time units and mapping header, AVAssetReaderTrackOutput and directly
related AudioConverter internals. Original contracts live in
`tests/maclinx/{accelerate,coremedia,avfoundation}` and the existing vDSP test
directory. CMake and the guest manifest register the actual production sources.
No dependency pin, crypto implementation or unrelated framework was changed.

## 5. Which public references were used

The specialist evidence records exact Apple vDSP FFT/window, CMTime arithmetic,
range/mapping, AVAssetReader, AVAudioFormat and AudioConverter contracts. The
Accelerate test README records public header/layering and remaining mathematical
ABI references. Numerical vectors and the tiny lossless audio fixture are
original. No external implementation, proprietary app input or restricted
source was used.

Coordinator review also checked Apple's [CMTimeAdd result and epoch rules](https://developer.apple.com/documentation/coremedia/cmtimeadd(_:_:)),
[integer multiplication](https://developer.apple.com/documentation/coremedia/cmtimemultiply(_:multiplier:)),
[range constraints](https://developer.apple.com/documentation/coremedia/cmtimerange-api)
and [empty-range clamping](https://developer.apple.com/documentation/coremedia/cmtimeclamptorange(_:range:)).

## 6. Which architectural decisions were made

Repair numerical behavior inside the existing framework and preserve its ABI.
Expose one header definition through the existing source SDK rather than
duplicating declarations. Keep production i386 arithmetic portable and isolate
declaration-only native CF adapters from all Darwin builds. No CF behavior is
implemented by those adapters; unused serialization is removed by ordinary
linker section elimination.

Delegate audio formatting and conversion to lower public APIs. Do not add a
private decoder to AVFoundation. Conversion and file extraction are control
thread operations; no real-time guarantee follows. Full vDSP and AudioToolbox
links use real identified lower dependencies and normal undefined-symbol
checking. Selected current-source probes isolate tested subsystems from the
separately blocked graphics/runtime installation.

## 7. Which commands were executed

Exact commands, source/artifact hashes and logs are in
[WAVE_09_BUILD.json](../evidence/WAVE_09_BUILD.json). Representative invocations:

```sh
cmake -S tests/maclinx -B /tmp/maclinx-contracts -DMACLINX_SANITIZERS=ON
cmake --build /tmp/maclinx-contracts --parallel 4
ctest --test-dir /tmp/maclinx-contracts --output-on-failure
python3 tools/compatibility/guest.py --probe accelerate-umbrella-c --build-dir /tmp/umbrella-c --guest-root "$LINK_ROOT" --link
python3 tools/compatibility/guest.py --probe accelerate-umbrella-cpp --build-dir /tmp/umbrella-cpp --guest-root "$LINK_ROOT" --link
python3 tools/compatibility/guest.py --probe coremedia-time-current-source --build-dir /tmp/media-time --guest-root "$LINK_ROOT" --link
```

Local ASan/UBSan runs disable the unavailable LeakSanitizer tracing prerequisite;
CI retains leak checking. A separately corrected real signer/checker invocation
executes the optional signature regression rather than counting its initial
skip as a pass.

## 8. Which tests passed

All **30 integrated CTest entries** pass, including **151 Python tests** with
the real signing regression subsequently enabled. The spectral driver passes
**141,295 assertions** normally and with ASan/UBSan. Its maximum observed
absolute FFT errors are approximately `6.10e-5` for float and `3.14e-13` for
double over the tested vectors. These are observed error bounds for those
vectors, not universal accuracy guarantees. The inherited vDSP driver still
passes. Native C++ callers link to C-compiled numerical objects.

CoreMedia's corrected production arithmetic passes **24,724 assertions** both
normally and with ASan/UBSan. Ten strict source-SDK compilations check its
x86-64/i386 production buildability and C/C++ layout/signatures. The complete
eight-source vDSP target strictly compiles and links; the complete 32-source
AudioToolbox target compiles and links with inherited warnings retained.
Both public umbrella clients and the actual current-source time executable
link. No guest assertion is implied by these links.

A 20-source reader executable also compiles and links: the original probe,
current asset/reader/composition owners and constants, and the three current
time units. It links real AVFAudio, media and FFmpeg lower dependencies without
linking old AVFoundation class definitions. The changed reader, probe and time
units compile strictly; inherited owner warnings remain visible. This scoped
current-source link does not establish a complete AVFoundation build or execute
the PCM assertions.

The preceding published commit `9508defc` passes the complete Ubuntu Linux
contract workflow, [run 46789057497](https://github.com/mirzotipi-wq/Maclinx/actions/runs/46789057497):
27 then-published CTest entries, Mach-O fixture construction/inspection and
inventory validation. This is separate from the larger pending Darling build.

## 9. Which tests failed

The identical timing driver against captured pre-change sources fails
**4,749 of 24,724 assertions**. The regression evidence includes exact
cancellation, result-scale rounding, integer boundary and unsigned carry cases.
New strict numerical compilation exposed two inherited forced-vectorization
pragmas; removing those optimization requests preserves arithmetic and avoids
compiler-specific transformation failures.

The full AudioConverter strict-warning attempt still exposes inherited FFmpeg
deprecation/TODO and other warnings. The ordinary complete target build retains
them; no unrelated warning suppression or cleanup is used to claim a strict
whole-framework result. Initial optional signer discovery used the wrong local
paths; the corrected real tools execute that test separately.

## 10. Which tests could not be executed

No Darwin guest assertion, AV PCM extraction, AudioConverter callback contract,
current installed framework, physical audio, GPU rendering or GUI test ran.
The existing guest launcher/setup and device/display blockers remain. The
compressed fixture's host round trip validates fixture provenance only, not
Maclinx decoding. No macOS black-box numerical comparison was performed.

## 11. Which regressions were introduced and resolved

Independent review checked exact integer widths, rational intermediate bounds,
FFT signs/scaling, periodic window definitions, strides, public linkage and
audio callback/storage ownership. The timing numerator/scale product fits its
portable limbs and the test oracle's signed 128-bit width. A separate reviewed
span test enumerates **169,344** small strided layouts against explicit byte
intersections under ASan/UBSan. Review also exposed a short pending-PCM output
case on temporary converter input error; its correction and retry contracts
are recorded in the audio review evidence. Existing assertions remain intact.

## 12. Which technical limitations remain

The new FFT coverage is radix-2 split-complex float/double; real-double,
additional FFT/DFT families, broad matrix/vector APIs and SIMD performance are
not qualified. vForce, BLAS and LAPACK remain explicit ABI/algorithm backlog.
CoreMedia clocks/timebases, remaining arithmetic stubs, serialization and
malformed/nonnumeric range combinations are outside the timing subset.
Preserved historical quirk comments were not independently re-observed.

Reader PCM currently targets bounded interleaved output and continuous packet
streams. Discontinuous/edit-list media, noninterleaved output, codec-specific
priming/padding, channel-layout transformations and real-time performance need
their own contracts and runtime evidence. Lower FFmpeg codec limitations remain
visible. Source/compile/link results do not establish these behaviors.

## 13. Which dependencies block further progress

A coherent runnable current guest and its framework dependencies are needed
for API execution. The identified older public fixture supplies real link
inputs but cannot stand in for that installation. The graphics dependencies
recorded in Wave 08 still block complete current CoreMedia/graphics links.
Hardware/backend qualification additionally requires an actual audio server,
devices and display session. No new external implementation dependency was added.

## 14. Which tasks should be assigned to the next wave

Integrate the original AU host, bounded file PCM loading, multitrack mixing,
virtual MIDI, buffered playback/recording and export into Studio. Preserve
document round-trip and GUI assertions, package a signed genuine Mach-O app,
re-run the Linux gate, reconcile all 100 work packages and publish a precise
handoff with remaining runtime/full-build blockers.

## 15. How the next wave should perform those tasks

Use a narrow application audio-engine interface so desktop, audio and numerical
owners can work independently. Reuse the existing public AU/MIDI/AudioToolbox
paths and original DSP fixtures. Preallocate callback storage and keep file
I/O, rendering preparation and framework setup off the callback path. Show
actual errors and measured buffer state in the workload. Compile/link/sign
without calling that execution; attempt guest/hardware tests only when a new
prerequisite is actually available. Keep all source identities and stage
results in the final evidence and capability matrix.
