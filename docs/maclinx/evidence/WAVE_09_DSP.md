# Wave 09 — vDSP periodic windows and complex transforms

## 1. Investigated

Read WAVE_08.md and its CPU-link/full-framework/guest boundaries. Reviewed the
actual vDSP public header, generic stubs, existing float real FFT, vector sources,
CMake and inherited tests. Verified public Apple window/FFT/setup/stride/scaling
contracts. Independently reviewed the AV reader/converter changes; findings are
in campaign/wave09-dsp-review.md.

## 2. Discovered

Six window functions, four complex zip/zop functions and double setup/destroy
were untyped stubs. The header lacked double types and C++ C linkage. The
existing float real FFT already had useful radix-2 arithmetic and regression
coverage. Strict builds exposed two inherited forced-vectorization pragmas:
GCC rejects them as unknown; Clang19 cannot perform the requested transform.

## 3. Implemented

Six typed periodic Hann/Hamming/Blackman float/double windows, full/half output
and both Hann flags. Phase uses N; half count is ceil(N/2) without N+1 overflow.
The normalized Hann coefficient follows the documented 0.8165. Float complex
zip/zop reuse the existing engine. New double setup/zip/zop use immutable double
weights, larger-setup reuse and unscaled inverse results. Exactly twelve stubs
were removed; public double types, flags, typed signatures and extern C added.

New shared private checks protect signed-index, byte-span and numeric address
arithmetic. Signed nonzero strides and in-place interleaved distinct scalar
slots work. Out-of-place supports disjoint backing spans or exact matching
descriptors; other shared spans are refused before mutation. Only setup creation
allocates; kernels allocate nothing and take no locks. Original direct-DFT,
window, guard/alias tests and C++ linkage caller were added. The two forced
optimization directives were removed without changing extrema arithmetic.

## 4. Files modified

All source ownership is under src/frameworks/Accelerate/vecLib/vDSP:

- include/vDSP/vDSP.h; src/fft.c; src/vDSP.c; src/extrema.c; CMakeLists.txt.
- New src/fft_double.c, src/windows.c and src/checked_span.h.
- New tests/vDSPSpectralTest.c, tests/header_linkage.cpp and tests/SPECTRAL.md.

Root owns umbrella integration, top host CMake, guest manifest, full links and
commits. No commits were made by this agent. The inherited real-FFT function
body and tests/vDSPTest.c remain byte-identical to the Wave 08 parent. The real
function's stripped-text SHA256 is
101b44a96bd9c980b62927e97f0ac7c1bc5bc6fa8af5c3652771f8a60028dae0.

## 5. Public references and provenance

Original implementation/tests use public contracts and Fourier/window math.
Existing project FFT code is reused at its own layer. No external implementation,
restricted Apple source, CoreCrypto, proprietary input/binary, disassembly or
instruction inspection was used. The SDK mirror supplied public ABI facts only.

- [Hann](https://developer.apple.com/documentation/accelerate/vdsp_hann_window.md), [Hamming](https://developer.apple.com/documentation/accelerate/vdsp_hamm_window.md), [Blackman](https://developer.apple.com/documentation/accelerate/vdsp_blkman_window.md).
- [Complex zip](https://developer.apple.com/documentation/accelerate/vdsp_fft_zip.md), [zipD](https://developer.apple.com/documentation/accelerate/vdsp_fft_zipd.md), [zop](https://developer.apple.com/documentation/accelerate/vdsp_fft_zop.md), [zopD](https://developer.apple.com/documentation/accelerate/vdsp_fft_zopd).
- [Double setup](https://developer.apple.com/documentation/accelerate/vdsp_create_fftsetupd.md), [Fourier scaling](https://developer.apple.com/documentation/accelerate/understanding-data-packing-for-fourier-transforms.md), [stride](https://developer.apple.com/documentation/accelerate/controlling-vdsp-operations-with-stride).
- [Public SDK header mirror](https://github.com/phracker/MacOSX-SDKs/blob/master/MacOSX10.9.sdk/System/Library/Frameworks/Kernel.framework/Versions/A/Headers/vecLib/vDSP.h).

## 6. Architectural decisions

Implement at the actual vDSP layer; reuse the established float engine and
isolate new double code. Immutable setup weights avoid execution workspace and
allocation. The independent long-double DFT is test-only direct summation;
window expectations use hand vectors and sine-squared identities. Native tests
compile production C without a fake Accelerate framework. Scalar correctness
precedes SIMD. Existing C math suffices; no dependency added. Defensive no-op
policies are explicitly local behavior, not asserted Apple quirks.

## 7. Commands executed

Exact arguments, sources, logs and hashes: campaign/wave09-vdsp/report.json.
From the vDSP directory:

```sh
gcc -std=c11 -O2 -Wall -Wextra -Werror -pedantic -Iinclude \
  tests/vDSPSpectralTest.c src/fft.c src/fft_double.c src/windows.c -lm -o <test>
<test>
```

Sanitizers add -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
-fno-sanitize-recover=undefined. Local environment: ASAN_OPTIONS=detect_leaks=0
and UBSAN_OPTIONS=halt_on_error=1. Unchanged legacy fixtures use gnu11 for M_PI.
The C++ probe uses g++ -std=c++11 linked to separately gcc-compiled C objects.
After sourcing campaign/env.sh, all eight production TUs and both probes use:

```sh
clang -target x86_64-apple-macos11.0 -isysroot <actual-source-SDK> \
  -std=c11 -O2 -Wall -Wextra -Werror -pedantic \
  -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -I<vDSP>/include -c <source> -o <object>
llvm-readobj --file-header <original-object>
```

The C++ probe uses clang++ -std=c++11. Build/run deadlines are 45 seconds;
metadata deadlines 15 seconds. No warnings were suppressed.

## 8. Tests passed

Normal GCC14.2 and ASan/UBSan each pass **141,295** spectral checks. Maximum
observed absolute error: float 6.10351562e-05; double 3.13649876e-13. Coverage:
window lengths 0..1024 including singleton/odd/half/guards; direct DFT for both
signs at lengths 1..256; closed spectra at 1024; larger setup reuse; N-scaled
round trips; negative/nonunit strides; exact/in-place aliases; input preservation;
nulls, invalid direction/radix/exponent, partial overlap and address overflow.
Counts include repeated assertions, not separate APIs.

DFT absolute tolerance: 8e-7*N float and 2e-14*N double. Normalized round trip:
2e-6*(1+log2N), 2e-14*(1+log2N). Windows: 2e-7, 3e-15. All comparisons reject
nonfinite values. Unchanged vDSPTest reports OK normally and sanitized. C++/C
linkage executes successfully. All ten Clang19.1.7 strict source-SDK builds
pass; LLVM identifies x86_64 Mach-O relocatable objects:

| Source | Object bytes | SHA256 |
| --- | ---: | --- |
| arith.c | 19,544 | `c688b0fc4b35976a9d2dae71aca226eb013b1037a3e2e35596c8f35b37e45865` |
| convert.c | 2,000 | `9ed69236ed82120177637812d5dd5a1af426c60426105b7126996e46c39a8791` |
| extrema.c | 4,304 | `0078290a6151a3c6a2bf8ebcd82569c735762c4d276ddf3cf74083ff6c6f4477` |
| fft.c | 6,544 | `451decbc0359ceb0484adc0cb0b649688b7e770541e2e791e079912824e42dde` |
| fft_double.c | 4,504 | `93542cbc436513905090d3ed9e4901afca7c76b6f81654fbae3f61545137a091` |
| reduce.c | 6,056 | `78b86c80023411f599be959d2031dc7469fe74f4d0307aff1099a039fc44f5e3` |
| vDSP.c | 73,160 | `f88210eeaf217e4d38ec309813b125caaca911b55c149de039ddc95aa43a8983` |
| windows.c | 7,792 | `777160ee13907b5af56db7b35fd8e832ee0b613eb8176c59098c049a80f7bf01` |
| vDSPSpectralTest.c | 28,816 | `6bb7ab19de62b0136f98111a0fc98c8e7dc769d6d66ae0d867a833fea7112bfb` |
| header_linkage.cpp | 2,096 | `fe9b8730d50027aa12bc56ef1b55bb1b6844e1b4f4718620d3cd5fc76f2157cc` |

Desktop peer review separately compared checked_span.h with explicit byte-slot
intersections across **169,344 layouts** under ASan/UBSan; zero failures.
Evidence: campaign/wave09-vdsp-review/report.json.

## 9. Tests failed

No final numerical, sanitizer, inherited, C++ linkage or strict compile failure.
Initial builds failed on the inherited optimization directives; retained logs
are native.json and compile-initial.json. Final records are native-final.json
and compile.json. No ASan/UBSan findings; local LeakSanitizer was not enabled.

## 10. Tests not executed

No guest, installed umbrella execution, Apple behavioral comparison, proprietary
application, realtime/throughput/SIMD benchmark, peak-size setup allocation,
concurrent destruction, allocation fault injection or 32-bit execution ran.
Native numerics/compilation are not installed-framework or guest compatibility.
Root's full framework and umbrella links remain separate integration stages.

## 11. Regressions resolved and independent review

Selected stubs now have typed numerical behavior and C linkage. Inherited
real-FFT/vector tests were preserved and pass. Strict integration resolved
optimization-directive failures. Desktop independently reviewed coefficients,
FFT scaling, bounds, ABI and tests; no actionable issue or source correction.
Their independent span oracle strengthens that review.

Reciprocal AV review caught a pending PCM remainder below 1024 frames withheld
on temporary callback error. Audio owner fixed the flow and added 100/1025/2048
retry cases; this agent re-reviewed the correction. Guest cases remain unrun.

## 12. Remaining limitations

New transforms are one-dimensional radix-2 complex zip/zop only. Setup exponents
0..30 are accepted subject to allocation; numerical tests reach1024. Double real,
2D/batched/temporary-buffer FFT and DFT/DCT remain unimplemented. No vector/matrix,
BLAS/LAPACK, vForce, vImage or BNNS completeness follows.

Out-of-place requires disjoint backing spans or exact descriptors; other shared
spans are rejected even when scalar slots could be disjoint. Address checks
prove representability only; callers own actual capacity/alignment/lifetime and
serialize setup destruction. New defensive invalid-input no-ops are not measured
Apple behavior. Older real-FFT malformed-input handling is unqualified. Literal
Hann coefficient follows public docs; exact Apple bits/libm rounding and SIMD
performance are unmeasured.

## 13. Dependencies blocking further progress

No targeted source-SDK/native blocker remains. Installed qualification requires
root's current Accelerate/vecLib/vDSP links and a coherent runnable guest. The
Wave08 launcher/runtime blocker persists. Umbrella declarations/reexports and
ordinary unresolved-symbol links are root's separate lane.

## 14. Next-wave assignments

Wave10 may use these typed APIs in original Studio spectral workloads after
integration. Keep original application math, production vDSP and guest-loading
claims distinct. Use documented complex scaling and bounded vectors; never
assume double-real or remaining stubs work. Guest workloads must actually run
before UI/audio timing/installed-framework claims.

## 15. How to continue

Sources/probes are frozen after independent review. Root integrates framework
sources and host/guest spectral/C++ probes and owns commits. report.json records
all fifteen vDSP source/doc hashes and ten object hashes. Refresh affected
stages after any concrete correction. The actual C++ link caller supplements
symbol inventory. Once runnable, execute the public probe with a deadline and
real exit/success marker; retain failures and distinguish loader from numerics.
