# Wave 09 coordinator review

Reviewed the actual timing patch against public Apple Add, Multiply, Range and
Clamp contracts. Exact signed-magnitude addition/cancellation and scale
reduction agree with those rules. Numerators need at most 96 bits and the
chosen scale at most 31 more; the 128-bit limb representation is sufficient.
The denominator is below 2^62, keeping the shifted division remainder below
2^63. The independent signed-128-bit test oracle also stays in range. The
documented equal nonzero epoch -> zero rule is preserved. No new numerical
overflow issue was found. The invalid mapping constant has one definition.

Reviewed the AV reader for checked geometry, input/output storage lifetime and
clock arithmetic. Follow-up corrections check the result of each timestamp
addition and interpret the noninterleaved flag only for linear PCM. The
continuous packet-stream limitation is explicit rather than treating later
packet timestamps as automatically continuous. DSP peer review separately
found and resolved the temporary-error short PCM tail (100/1025/2048 frames).

Verified full current vDSP (8 units) and AudioToolbox (32 units) links with
real lower libraries and no undefined-symbol overrides. Verified 20 selected
current AV owners/time units link without old AVFoundation classes. Both
public Accelerate umbrella clients link, and C++ undefined symbols use ordinary
C names. These links do not execute a guest API. Root's current-source time
probe links all three production time units to real CoreFoundation/libSystem.

The initial integrated host run passed all30 entries but skipped the optional
real signer due incorrect local paths. Corrected tool paths and reran the
Python entry: all151 tests pass, including the actual signature checker.
No test was weakened. Earlier published Ubuntu CI at9508defc also passed all27
then-published host entries, Mach-O fixture build and capability validation.

The broad BLAS/LAPACK/vForce generic declarations remain explicitly stubbed.
They were not added to the typed umbrella or presented as correct ABI. Full
graphics and guest-installation dependencies remain separately blocked.


# Wave 09 independent vDSP review

Reviewer: desktop engineer. Read-only scope: new periodic windows, complex
float/double FFT entry points, double setup lifetime, checked spans, typed
public header/C++ linkage and original spectral contracts. No production or
test file owned by the DSP engineer was edited.

## Result

No actionable numerical, ABI or bounds regression was found in the changed
subset. This is a bounded review, not qualification of all vDSP/Accelerate.

Reviewed files: `src/frameworks/Accelerate/vecLib/vDSP/src/windows.c`,
`fft.c`, `fft_double.c`, `checked_span.h`, changed generic stub removals and
`include/vDSP/vDSP.h`, plus `tests/vDSPSpectralTest.c`, `header_linkage.cpp`
and `SPECTRAL.md`. Removal of inherited forced-vectorization pragmas in
`extrema.c` changes no arithmetic.

The public periodic window denominator, normalized Hann coefficient 0.8165,
half-window ceil count, complex FFT signature/setup reuse and distinct complex
inverse scaling agree with the reviewed public Apple contracts. The direct
long-double DFT and sine-squared window oracles are separate from the production
radix-2 implementation. Direction checks occur before shifts/transforms;
validated setup capacity bounds exponents. Checked spans bound signed indices
and address arithmetic, with explicit caller allocation/lifetime preconditions.

## Additional focused check

The review compiled the actual `checked_span.h` into an original isolated
ASan/UBSan test and compared its split-component overlap decision against
explicit pairwise byte-slot intersections. It covered 169,344 layouts with
element sizes 4 and 8, counts 1–12, positive/negative strides 1–8 and both
component offsets from 0 through 80 in four-byte steps. All pass. No array data
or fabricated CF/framework behavior is involved; this checks address arithmetic
only, not arbitrary pointer validity.

Reproducer, exact command, helper hash and output:
`campaign/wave09-vdsp-review/{split_span_review.c,report.json,run.log}`.
Checked helper SHA256:
`00b49e3eb4d540ce72bf69e44aa1b1cd4e040fb679f8fa02f33f9f27f18490c7`.
The traced local environment disables leak detection; ASan/UBSan remain active.

## Preserved limits

The out-of-place subset accepts disjoint backing spans or exactly matching
descriptors, and explicitly rejects other shared backing even when scalar slots
do not overlap. In-place interleaved scalar slots are separately supported.
This conservative policy is documented rather than claimed as an Apple quirk.
The inherited real FFT body and its invalid-input behavior remain outside the
new validation scope. No guest, GPU, SIMD or realtime performance conclusion
follows from this review or the portable tests.

## Public references checked

- [Hann](https://developer.apple.com/documentation/accelerate/vdsp_hann_window.md),
  [Hamming](https://developer.apple.com/documentation/accelerate/vdsp_hamm_window.md)
  and [Blackman](https://developer.apple.com/documentation/accelerate/vdsp_blkman_window.md)
  public mathematical contracts.
- [Complex FFT](https://developer.apple.com/documentation/accelerate/vdsp_fft_zip.md)
  signature and setup capacity.
- [Fourier packing and scaling](https://developer.apple.com/documentation/accelerate/understanding-data-packing-for-fourier-transforms.md).

No external implementation was copied or used as an implementation reference.
The review used no restricted source, proprietary application or binary
inspection. Findings were sent to both the coordinator and DSP engineer.


# Wave 09 independent AV PCM/converter review

Read-only files: AVFoundation/src/AVAssetReaderTrackOutput.m and public header;
CoreAudio/AudioToolbox/AudioConverterImpl.cpp/.h; original
reader_pcm_contracts.m. Surrounding reader, format, decoder, encoder and packet
ownership code was read. No peer-owned file was edited and no guest assertion
executed.

## Concrete finding and resolution

Initial error forwarding threw callback status immediately from feedDecoder.
feedEncoder required 1024 frames until m_inputEnded, so 100 u-law input frames
then a temporary error left 100 decoded frames in m_audioFramePrebuf and returned
zero. A 1025-frame case withheld one frame. The original 2048-frame regression
was exactly aligned and missed this. This was source-confirmed control flow,
not a guest observation.

Apple's [callback contract](https://developer.apple.com/documentation/audiotoolbox/audioconvertercomplexinputdataproc)
requires pending converted output and the callback error on temporary exhaustion.
The [FillComplexBuffer contract](https://developer.apple.com/documentation/audiotoolbox/audioconverterfillcomplexbuffer(_:_:_:_:_:_:))
defines output packet counts; Apple's [conversion overview](https://developer.apple.com/documentation/audiotoolbox/encoding-and-decoding-audio)
distinguishes temporary exhaustion from true EOF.

The audio owner replaced the immediate throw with local inputError. The loop
calls feedEncoder with private allowPartialPCM, consuming already-converted
short PCM before returning that error and final counts. The flag applies only
to linear PCM destinations. It does not set inputEnded/encoderDraining or flush
decoder/resampler state. A later Fill starts with a fresh local error and can
request more input. I re-read the actual correction and found it present.

Updated original tests cover 100/1025/2048 frames: immediate zero-output error,
error after data with exact values/counts/bytes/guards, then retry plus true EOF
on the same converter. This closes the identified source issue; runtime
verification remains pending a working guest.

## Ownership and geometry

The AV callback retains its owned demux packet until the converter invokes it
again. It frees exhausted bytes only at that subsequent invocation, matching
the documented borrowed-buffer lifetime. Packet descriptions live in output
state. Dealloc disposes the converter before freeing the packet. PCM slicing
is frame aligned; compressed input uses a whole demux packet through the public
converter, without a private AV decoder.

Validated settings feed AVAudioFormat and public AudioConverter. Output is
bounded interleaved PCM; noninterleaved/unsupported requests fail explicitly.
4096 frames, at most 32 channels and 64 bits bound allocation arithmetic. Returned
count, bytes, buffer count and pointer are checked before sample creation.
Cancellation/failure discards the pending allocation and preserves terminal
reader state. Timestamp/count overflow and nonnumeric results are checked.

Successful CMBlockBuffer construction takes the malloc allocation with
kCFAllocatorMalloc. The sample retains the block; local block release preserves
sample-owned bytes. Failure and empty-trim paths release storage. The original
probe retains a sample across later conversion and reader teardown. No further
actionable lifetime or geometry issue was found in the changed subset.

## Residuals

Continuous-stream timestamps remain anchored to the first packet; later
discontinuities, codec priming/trim metadata and broader layout policy are
unqualified. Temporary-error fix emits already-converted short PCM; it does not
promise arbitrary compressed-encoder partial-frame output or future-dependent
codec/resampler draining. Broader inherited converter validation/OOM and demux
error-vs-EOF issues are separate. No codec/runtime, physical audio or realtime
claim follows from this source review.

## Reciprocal vDSP review

Desktop independently reviewed periodic windows, FFT scaling, ABI and ranges;
no actionable issue. Its actual checked_span.h byte-slot oracle passed 169,344
layouts under ASan/UBSan. See campaign/wave09-vdsp-review/report.json. This is
native production-helper evidence, not guest Accelerate execution.
