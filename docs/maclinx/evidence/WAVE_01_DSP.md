# Wave 01: work packages 09–10 — DSP and multimedia reconnaissance

Baseline: Maclinx `master`, supplied revision `54f6d47bbcee71b7682c62b6492aa1faf10a6960`. Scope: read-only inspection of Accelerate/vDSP/vForce/BLAS/LAPACK, AVFoundation, CoreMedia, CoreVideo, and related tests and build declarations. No project source changes, submodule initialization, compile, link, or runtime test was performed by this work package. The report itself is the only written artifact.

## Findings that should drive subsequent waves

1. **Preserve the real vDSP implementation.** Arithmetic, reductions, extrema, single-precision complex packing/multiplication, convolution, a second-order difference equation, and a radix-2 single-precision real FFT already have independent implementations. The adjacent 606-line host test exercises meaningful behavior. Extending these is more valuable than replacing them.
2. **Fix source and language interoperability before adding many DSP symbols.** The generated Accelerate umbrella includes only vImage, while the replacement vDSP header has typed implemented APIs but no C++ `extern "C"` guard. Ordinary C++ audio clients and the usual Accelerate umbrella include need targeted compile/link probes.
3. **Add well-defined DSP families with small independent oracles.** Window functions, double-precision arithmetic/conversion parity, and complex FFT entry points are still stubs, although most needed mathematical infrastructure exists. These are tractable wave-9 assignments.
4. **CoreMedia format matching has a directly documented correctness gap.** It checks pixel format and dimensions but ignores shared format attachments and applicable bytes-per-row. Its result also controls sample-buffer creation, so fixing the lowest layer corrects more than one entry point.
5. **AVAssetReader audio extraction is incomplete in a misleading way.** Non-nil audio output settings do not select PCM decoding: the implementation selects decoding only for video, and otherwise returns stored packet data. The established AV playback path already uses AudioToolbox AudioConverter; extraction should use that same lower layer.
6. **vForce, BLAS, and LAPACK are largely symbol scaffolding in the inspected files.** Public names are present with generic `void *(void)` declarations and null-return bodies. These are neither correct signatures nor functional math. A broad backend integration is a separate ABI/project task, not a symbol-count exercise.

## Source-evidenced capability inventory

All statuses below mean **source-inspected**. Existing tests are named because they exist, not because this wave executed them.

| Framework / subsystem | Status and evidence | Existing validation | Missing validation / dependencies | Complexity and proposed strategy |
|---|---|---|---|---|
| Accelerate umbrella | Partial. `src/frameworks/Accelerate/include/Accelerate/Accelerate.h:21–26` includes only `Accelerate/vImage.h`. `CMakeLists.txt:6,13–33` replaces SDK framework headers and reexports vImage/vecLib. | vImage tests under `src/frameworks/Accelerate/tests/`; direct vDSP include in its test. | Normal `<Accelerate/Accelerate.h>` access to vDSP; C/C++ guest source and link probes. | Low; expose the implemented public numerical headers in the existing framework hierarchy. Do not expose inaccurate generic declarations as completed APIs. |
| vDSP arithmetic, extrema, reduction | Partial implemented behavior. `vecLib/vDSP/src/arith.c`, `extrema.c`, `reduce.c`; typed public declarations at `include/vDSP/vDSP.h:53–124`. Some double variants exist, some remain stubs. | `vecLib/vDSP/tests/vDSPTest.c`, arithmetic, stride, aliasing, extrema/reduction and signed-zero/NaN cases. | Uniform precision parity, cancellation/overflow tolerances, broader zero-length and stride coverage; guest linkage; C++ linkage. | Low–medium; extend existing scalar kernels and independent formula-based tests. Preserve explicit documented behavior and do not invent additional quirks. |
| vDSP convolution/filter primitive | Partial. `arith.c:84–115` implements single-precision `vDSP_conv` and float/double `vDSP_deq22`; `src/vDSP.c:274` still stubs `vDSP_convD`. | `vDSPTest.c` convolution and difference-equation cases. | Double convolution, strides, kernel reversal, signal boundaries, larger reference comparisons. | Low–medium; same layer and public formulas, with independent O(NP) test oracle. |
| vDSP FFT | Partial. `src/fft.c:33–68` creates a radix-2 setup; `:77–132` internal complex FFT; `:140–216` implements only float real in-place `vDSP_fft_zrip`. Setup uses immutable twiddle storage; transform has no per-call allocation. `src/vDSP.c:288,558–620` stubs double setup, complex zip/zop, and real double FFT. | Existing real FFT tests in `vDSPTest.c`, including packed DC/Nyquist and round-trip scale. | Complex forward/inverse paths; double types/setup; impulses, isolated tones, seeded complex vectors, stride sentinels and independent direct DFT; guest ABI. | Medium; reuse the internal radix-2 algorithm, expose correctly typed public entry points, keep unnormalized complex and documented real scaling distinct. No performance qualification yet. |
| vDSP complex conversion | Partial. `src/convert.c:25–65` implements `vDSP_ctoz`, `vDSP_ztoc`, `vDSP_zvmul` in float only. Double names remain generic stubs. | `vDSPTest.c` conversion and complex multiplication. | Double packing/multiplication; non-unit strides; in-place cases allowed by contract. | Low–medium; typed double public structures and scalar algorithms matching the documented stride units. |
| vDSP windows | Stubbed. `src/vDSP.c:254–266,752–776` and header `:163–164,234–237`: Blackman/Hamming/Hann float/double return NULL and take no parameters. | No window test found in scoped vDSP suite. | Full/half windows, odd lengths, zero length, output sentinels, documented normalization constants. | Low; independently implement public formulas; no new dependency needed. High usefulness for the spectrum display reference workload. |
| vForce (in vMisc) | Stubbed inspected exported math surface. Examples `vecLib/vMisc/src/libvMisc.c:2900–2994,3104–3222` for divide/exp/log. `libvMisc.h` has generic declarations. | No vForce behavior test found in inspected test paths. | Correct `int *` count ABI, float/double arguments, in-place behavior, domains, NaN/infinity; guest/header linkage. | Medium; a selected documented C API over libm is feasible. Avoid bulk-generating private names or claiming full vForce. |
| BLAS | Stubbed. `vecLib/BLAS/src/BLAS.c:2450–2454` is `cblas_sgemm` returning NULL; generic signatures are in `include/BLAS/BLAS.h`. Build links only `system`. | No BLAS test found in scoped paths. | CBLAS types, row/column major semantics, leading dimensions, transpose, zero-size and invalid-argument handling; Fortran ABI if exposed. | Medium for a narrowly selected CBLAS subset; high for a backend/ABI-wide implementation. Evaluate a license-compatible BLAS backend through the existing host/guest bridge architecture; do not link an ELF host library directly into a Mach-O guest framework. |
| LAPACK | Stubbed. `vecLib/LAPACK/src/LAPACK.c:22358–22362` is `dgesv_` returning NULL; build links only `system`. | No LAPACK test found in scoped paths. | LP64/ILP64 choice, Fortran character/integer/complex ABI, workspace querying, error and singularity reporting, BLAS dependency. | High; stabilize BLAS/public ABI first, then an appropriate licensed backend and independent solve residual tests. |
| CoreMedia times/ranges | Partial implemented. `CMTime.c` contains exact wide integer helpers, rounding, arithmetic, comparison, dictionary conversion; `CMTimeRange.c` implements range operations; `CMTimeMapping.c` implements constructors. | `tests/src/coremedia_time.c`, `coremedia_time_dictionary.c`, `coremedia_import.swift`. | Execute existing guest tests, overflow boundaries and cross-framework timing. Existing quirk comments should be preserved/reviewed, not silently generalized. | Medium; validate mature implementation first. No rewrite justified by this reconnaissance. |
| CoreMedia clocks/timebases | Partial implemented. `CMCore.c:699–847`, `CMTimebase.c`, based on Mach host time. | `coremedia_clock.c`, `coremedia_clock_invalidate.c`, `coremedia_timebase.c`, `coremedia_sync.c`. | Execute with guest Mach time; concurrent timebase updates and audio timestamp integration. | Medium; retain layering through Mach time. Host-only approximations cannot establish guest clock compatibility. |
| CoreMedia objects/attachments/queue | Partial implemented. `CMCore.c` manages CF format descriptions, block buffers, sample buffers; `CMAttachment.c`; `CMSimpleQueue.c` implements a single-producer/single-consumer acquire/release ring; `CMMemoryPool.c`. | `coremedia_objects.c`, `coremedia_attachments.c`, `coremedia_simplequeue.c`, `coremedia_memorypool.c`, GPU attachment variants. | Attachment-sensitive image matching; buffer/format/PCM integration; real CF ownership behavior. | Medium; focused correctness fixes and existing tests. Do not replace the queue with a locking design absent a defect. |
| CoreVideo CPU buffers / host clock | Partial implemented. `CVPixelBuffer.c` has CF buffers, planes, IOSurface, attachment locking, pools; `CVHostTime.c:26–48` uses `mach_absolute_time` and `mach_timebase_info`. | `corevideo_pixel_buffer.c`, `corevideo_iosurface_pixel_buffer.c`, `corevideo_host_time.c`, `corevideo_attachment_value_release.c`, code-point/color-space tests. | Run with guest CF/Mach; arithmetic/overflow and threading checks; allocation and release errors. | Medium; existing implementation warrants targeted regression rather than replacement. |
| CoreVideo display / texture paths | Partial implemented. `CVDisplayLink.mm` has worker scheduling, callback lifecycle, timestamp conversion; OpenGL/OpenGLES/Metal texture-cache sources exist and have behavior. | `corevideo_opengl_texture_cache.c`, `corevideo_gles_texture_cache.m`, `corevideo_metal_texture_cache.m`, IOSurface cross-process tests. | Guest graphics, actual display synchronization and GPU output; display timing is not performance-qualified by source inspection. | Medium–high; ownership belongs to graphics work packages. |
| AVFoundation reading/playback | Partial implemented. `AVAssetReader.m` demuxes local files and restricted compositions; `AVAssetReaderTrackOutput.m` supports stored samples/video decode; `AVPlaybackEngine.h:28` and `.m:1069,1304` route playback audio through AudioConverter and AudioQueue. | `tests/avplayer-audio-play.m`, playback/seek tests, audio sink helpers; no track-output PCM extraction regression found in scoped search. | Audio reader settings, PCM frames and sample timing; decoder errors, output reader lifecycle, composition range handling. | Medium–high; fix extraction at AVFoundation over AudioToolbox conversion, with CoreMedia sample objects. Actual PCM comparison is required, not just reader status. |

## Concrete defect specifications

### D09-01: vDSP public header accessibility and C++ linkage

Evidence: umbrella `Accelerate.h` does not include vDSP; the entire local vDSP header begins with an include guard and ends with `#endif` without a C linkage block. The implementation sources compile as C. A C++ translation unit including the header directly will therefore declare C++ linkage, inconsistent with the C exports.

Suggested independent regressions:

- A C file using the normal umbrella and `vDSP_Length`, `DSPSplitComplex`, `vDSP_vadd` must compile against the generated SDK.
- A C++ caller linked with the C `arith.c` implementation must resolve `vDSP_vadd` with the same C ABI; also exercise a guest Mach-O link when available.
- Keep header compile evidence separate from runtime behavior.

Owner: wave-9 DSP engineer; compile/ABI reviewer can review independently. Files: umbrella, vDSP header and selected tests only.

### D10-01: CMVideoFormatDescriptionMatchesImageBuffer omits documented matching fields

Evidence: `CMCore.c:154–162` compares subtype/width/height only. Apple documents comparison of all common extension/attachment keys, requiring both values absent or equal, plus applicable bytes-per-row. `CMVideoFormatDescriptionGetExtensionKeysCommonWithImageBuffers` is itself a null-return stub in `CoreMedia.c:1211–1214`. `CMSampleBufferCreateForImageBuffer` delegates to the deficient predicate at `CMCore.c:552`; the existing `coremedia_objects.c:379–414` test checks only geometry/subtype mismatch.

Suggested regression: create a small BGRA pixel buffer, attach a documented color-primaries value, create a matching format description, then change one attachment. The direct predicate must reject mismatch; sample-buffer construction must reject the same mismatch with its existing invalid-format error. Cover one-sided absent values, equal-but-distinct CF values, unrelated attachment keys, and bytes-per-row where applicable. Add the correctly typed common-key function and tests at the same layer. Use public documentation to determine the returned key set and ownership; do not invent private keys.

Owner: wave-8 graphics/CoreMedia engineer, with wave-9 media reviewer. Dependencies: CF dictionaries/equality, CV attachment APIs. No GPU required for the principal regression.

### D10-02: non-nil audio AVAssetReaderTrackOutput settings do not decode to PCM

Evidence: `_decodes` at `AVAssetReaderTrackOutput.m:96–99` returns true only for non-nil settings and a video track. `_handle:148–193` otherwise packages the original packet with its source format description. Apple documents that non-nil output settings request decoding; audio output is linear PCM. This is a source-demonstrated path gap, not a reproduced runtime failure in this wave.

Suggested regressions: an independently generated PCM fixture with an output bit-depth/format change, followed by a generated supported compressed fixture. Inspect the returned ASBD, frame count, bytes, channels and presentation times against known PCM. Compare nil settings (stored format) to non-nil PCM settings. Add cancellation, EOF flush, unsupported settings, conversion failure and exact sample-range cases. Reuse the existing AudioConverter lower layer; the playback engine already demonstrates that dependency. Reject unsupported settings with a documented error rather than silently returning stored samples.

Owner: wave-9 AVFoundation media engineer; coordinate AudioToolbox changes with its wave-7 owner. Do not duplicate a decoder privately in AVFoundation.

## Stub footprint, not a compatibility measure

A scoped regular-expression inventory found these generic `void *name(void)` definitions with corresponding `STUB:` log strings:

| Inspected file | Generic stubs |
|---|---:|
| `vecLib/vDSP/src/vDSP.c` | 456 |
| `vecLib/vMisc/src/libvMisc.c` | 592 |
| `vecLib/BLAS/src/BLAS.c` | 802 |
| `vecLib/LAPACK/src/LAPACK.c` | 5,890 |

This count includes aliases and private/internal names and excludes separately implemented vDSP source files. It is useful for detecting scaffolding, not for measuring framework completeness or professional-application compatibility.

## Build and validation needs

- In the inspected PATH, `cc` and `pkg-config` were present; `clang`, `cmake`, `ninja`, `darling` and `guest-cc.sh` were absent. This is an environment observation from `shutil.which`, not proof no toolchain exists elsewhere. The integration owner should consolidate the authoritative toolchain probe.
- Existing vDSP tests explicitly document a Linux host build using `cc`, five implementation files, the local vDSP include directory and `-lm`. That is an immediately useful later-wave baseline and sanitizer target; it does not execute Mach-O code or prove guest framework loading.
- vDSP CMake uses `add_darling_library`, `make_fat`, the `system` dependency and `-O2`; full framework compilation therefore requires the project's Mach-O toolchain and runtime prerequisites. BLAS/LAPACK/vMisc currently have no backend dependency.
- CoreMedia depends on system/Foundation/CoreVideo; CoreVideo additionally needs CoreGraphics/IOSurface/Metal/OpenGL/C++; AVFoundation needs Objective-C/Foundation/QuartzCore/CoreMedia/CoreVideo/AudioToolbox/VideoToolbox and avformat/avcodec/avutil/swscale. Its optional camera integration links PipeWire. Build declarations are evidence of intended layering, not successful linking.
- Many tracked tests under `tests/src/` and top-level media tests are excluded by ordinary `rg --files` because of repository ignore patterns. Use `git ls-files` or a scoped `rg --files --no-ignore` inventory.
- The inspected vDSP CMake file does not register the host suite with CTest. Top-level CTest registration shown at `CMakeLists.txt:279–310` covers other helpers; the CI workflow primarily builds Debian packages and checks overlap. Wire the selected host numeric suite into Linux CI without claiming it replaces guest tests.
- `tests/src/bin/runtests.py` is a legacy Python-2-style runner for older architecture/platform fixtures. Do not assume it runs the modern CoreMedia probes. Add an explicit manifest/runner for the campaign's synthetic guest probes, or integrate them with a maintained runner identified by the diagnostics owner.

## Recommended dependency order and ownership

1. Wave 2 diagnostics: explicit host/guest execution context and capability states; preserve actual test commands, compiler and target architecture. Inventory generic stubs as a distinct status; a symbol hit must not become "implemented".
2. Wave 3/4: obtain a working guest compiler/loader/CF foundation and execute existing timing/object tests before media changes.
3. Wave 8: attachment-aware CM format matching; validate both direct matching and sample-buffer creation. Graphics owner exclusively edits `CMCore.c` during this task.
4. Wave 9 DSP: header accessibility/C linkage; windows and missing double scalar families; complex FFT using the existing kernel; selected vForce contract family; evaluate BLAS/LAPACK ABI backend separately. One DSP owner for `vDSP.h`/stub removals avoids conflicting edits.
5. Wave 9 media: AVAssetReader PCM extraction over AudioConverter, with independently generated content and frame/timing comparisons.
6. Wave 10: combine known PCM → window/FFT/reduction → media buffer/timestamp → reference workload; distinguish host math validation, guest framework validation, rendered media validation and sustained performance qualification.

## Public primary references consulted

No external implementation was copied. Public documentation was used to establish contracts and paraphrased here. No Logic Pro file or binary, restricted Apple implementation, or CoreCrypto source was inspected.

- Apple Accelerate overview: https://developer.apple.com/documentation/accelerate
- Apple vDSP complex FFT: https://developer.apple.com/documentation/accelerate/vdsp_fft_zip
- Apple vDSP real/complex packing guidance (linked from FFT pages): https://developer.apple.com/documentation/accelerate/understanding-data-packing-for-fourier-transforms
- Apple Hann window: https://developer.apple.com/documentation/accelerate/vdsp_hann_window
- Apple windowing overview: https://developer.apple.com/documentation/accelerate/reducing-spectral-leakage-with-windowing
- Apple vForce API collection: https://developer.apple.com/documentation/accelerate/vforce-library
- Apple BLAS API collection: https://developer.apple.com/documentation/accelerate/blas-library
- Netlib LAPACK/BLAS layering overview: https://netlib.org/lapack/lug/node11.html
- Netlib LAPACK FAQ: https://netlib.org/lapack/faq.html
- Apple CMTime conversion: https://developer.apple.com/documentation/coremedia/cmtimeconvertscale(_:timescale:method:)
- Apple video format matching: https://developer.apple.com/documentation/coremedia/cmvideoformatdescriptionmatchesimagebuffer(_:imagebuffer:)
- Apple common extension keys: https://developer.apple.com/documentation/coremedia/cmvideoformatdescriptiongetextensionkeyscommonwithimagebuffers()
- Apple reader output settings: https://developer.apple.com/documentation/avfoundation/avassetreadertrackoutput/outputsettings
- Apple track output: https://developer.apple.com/documentation/avfoundation/avassetreadertrackoutput

## Wave accounting

- Investigated: assigned numeric/media frameworks, concrete implementation files, headers, framework build declarations, relevant tests, selected CI and test-registration code.
- Implemented: no runtime/source implementation; this was the explicitly read-only reconnaissance wave.
- Files modified: only this campaign report, outside the checkout.
- Commands: scoped `rg --files`, `rg -n`, `git ls-files`, `cat`, `sed`, `nl`, `wc`; a Python script counting generic stubs and locating executables; public web-documentation searches.
- Tests passed/failed: none executed. Existing tests were inspected, not recertified.
- Tests not executed: host vDSP suite, guest CoreMedia/CoreVideo/media tests, full framework build, audio output and graphics validation; build/runtime tools are missing from PATH and the wave forbids initialization/edits.
- Regressions introduced/resolved: none; no project source changed.
- Remaining limits: vForce/BLAS/LAPACK functionality, incomplete vDSP surface, PCM extraction, attachment-sensitive validation, guest toolchain/runtime execution, GPU output and real-time performance remain unverified or incomplete as specified above.
- Next-wave handoff: consume the concrete defect specs and capability rows, add reproducible diagnostics first, then implement within the ownership boundaries above. Do not infer application dependency requirements from the general audio relevance of these APIs.
