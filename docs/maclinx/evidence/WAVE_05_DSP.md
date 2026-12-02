# Wave 05: WP046 — original Studio waveform helpers

## 1. Investigated

Read `docs/maclinx/waves/WAVE_04.md` and the host CMake integration interface.
Agreed on the C helper signatures with the GUI owner before implementation.
Reviewed frame/channel layout, empty-input policy, finite values, output
aliasing, size arithmetic and large-index sine phase reduction.

## 2. Discovered

The existing GCC 14.2.0 and Clang 19.1.7 toolchains suffice. Source-SDK C11
compilation needs no header workaround. The preview can use a compact original
signal without an audio backend or framework dependency. Converting the entire
uint64 sample index to double would lose low bits beyond 2^53; multiplying bin
indices by frame counts would create avoidable overflow risk.

## 3. Implemented

`MXStudioSampleAt` generates unit-amplitude sine samples with explicit valid
frequency/rate rules and NaN on invalid arguments. Modular binary doubling
avoids an overflowing index/frequency product and preserves integer index bits.

`MXStudioWaveformBins` computes selected-channel min/max bins from interleaved
samples, without allocation. It rejects empty dimensions, invalid channels,
more bins than frames, null pointers, unrepresentable sizes/address spans,
overlap and nonfinite selected samples. Invalid calls preserve both outputs.
Quotient/remainder binning realizes the stated floor boundaries without a
potentially overflowing multiplication.

Independent tests cover hand-calculated values, all 2,080 small frame/bin
partitions, invalid inputs, numerical extrema and an original 32-frame,
two-cycle preview. C/C++ compatible declarations and detailed integration
documentation are included.

## 4. Files modified

Only assigned repository files:

- `tests/maclinx/appkit/StudioWaveform.h`
- `tests/maclinx/appkit/StudioWaveform.c`
- `tests/maclinx/appkit/test_waveform.c`
- `tests/maclinx/appkit/WAVEFORM.md`

No CMake, view/controller, framework, audio backend, SDK or submodule edits.
No commits. Build outputs and this report are outside the checkout.

## 5. Public references and provenance

All helper code, input arrays, mathematical expectations and preview samples
are independently authored. The helper policies are explicitly defined by this
reference application, not guessed macOS contracts. No proprietary application
input, Apple system binary, external implementation, restricted source or
CoreCrypto source was used. Only metadata from our newly compiled objects was
inspected; no disassembly was used.

Public tool reference consulted:

- https://gcc.gnu.org/onlinedocs/gcc/Instrumentation-Options.html
- Clang/LLVM 19.1.7 installed command output and the already consulted Clang guide: https://clang.llvm.org/docs/CommandGuide/clang.html

Relevant standard-library reference links are included in `WAVEFORM.md`:

- https://pubs.opengroup.org/onlinepubs/9799919799/functions/sin.html
- https://pubs.opengroup.org/onlinepubs/9799919799/functions/isfinite.html

The POSIX pages returned HTTP 403 in this retrieval environment; no external
implementation was substituted. Expected sine values use elementary exact
angles, and finite/NaN handling is checked directly in the host tests.

## 6. Architectural decisions

Keep the helper independent of AppKit, CoreGraphics, Accelerate and audio-device
APIs. Accept one selected channel instead of silently mixing channels. Reject
`bins > frames` explicitly instead of inventing empty-bin values. Scan all
selected samples before producing output so a late NaN cannot leave a partial
envelope. Permit adjacent output spans but reject overlaps. Use constant
auxiliary storage and no mutable global state in the helper.

The sample function accepts any uint64 index but does not promise bit-exact
results across math libraries or a universal error bound for nonintegral
frequencies at huge indices. This is a preview helper, not an audio scheduling or
playback implementation.

## 7. Commands executed

From `/workspace/scratch/e9123e96c05b/Maclinx`, after sourcing campaign `env.sh`:

```sh
gcc -std=c11 -Wall -Wextra -Werror -pedantic \
  tests/maclinx/appkit/StudioWaveform.c tests/maclinx/appkit/test_waveform.c \
  -lm -o /workspace/scratch/e9123e96c05b/campaign/wave05-waveform/test-waveform
/workspace/scratch/e9123e96c05b/campaign/wave05-waveform/test-waveform
gcc -std=c11 -Wall -Wextra -Werror -pedantic -g -O1 \
  -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer \
  tests/maclinx/appkit/StudioWaveform.c tests/maclinx/appkit/test_waveform.c \
  -lm -o /workspace/scratch/e9123e96c05b/campaign/wave05-waveform/test-waveform-sanitized
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 \
  /workspace/scratch/e9123e96c05b/campaign/wave05-waveform/test-waveform-sanitized
```

Both C files were also compiled separately with:

```sh
clang -target x86_64-apple-macos11.0 \
  -isysroot /workspace/scratch/e9123e96c05b/Maclinx/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk \
  -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -std=c11 -Wall -Wextra -Werror -pedantic \
  -c <source> -o <object>
llvm-readobj --file-header --sections --symbols <object>
```

A temporary stdlib orchestration script used absolute source paths, captured
all commands/output, supplied the sanitizer environment, and retained
source/artifact hashes. Exact command arrays are in `wave05-waveform/report.json`.

## 8. Tests passed

Normal GCC and ASan/UBSan executions both reported:

```text
PASS studio-waveform checks=93697 scope=original-application-helper
```

The count includes per-bin comparisons in 2,080 partition cases. Fixtures cover
mono and three-channel layouts, single-frame/single-bin cases, exact output
guards, adjacent/overlapping spans, unchanged outputs on invalid calls, selected
versus unselected nonfinite values, overflow dimensions, UINT64_MAX and an index
above 2^53, DBL_MAX/DBL_MIN rates and independent quarter/eighth-angle values.

All ten recorded compiler/test/LLVM stages returned zero. Clang produced real
x86_64 `MH_OBJECT` files: `StudioWaveform.o` 4,064 bytes and `test_waveform.o`
24,984 bytes. LLVM and the bounded parser identify the same architecture/type.
The helper exports the two declared functions and imports only `_sin`.

## 9. Tests failed

None in the targeted normal, sanitizer or Mach-O object build runs. No warning
suppression or relaxed test was needed. Sanitizers reported no findings for the
executed cases.

## 10. Tests not executed

No Mach-O helper test or GUI was executed in a guest. No AppKit rendering,
CoreGraphics, vDSP, CoreAudio, playback, physical output, real-time performance or
third-party application behavior was validated. LeakSanitizer was disabled per
the campaign environment's leak-inspection restriction; ASan and UBSan remained
enabled. The helper itself allocates no storage.

## 11. Regressions introduced/resolved

No inherited implementation or existing test changed. All code is confined to
the original reference application's helper/test layer. The test harness uses
explicit checks rather than `assert`, so NDEBUG does not remove validation.

## 12. Remaining limitations

Callers must supply actual valid buffers matching their dimensions; checking
integer spans cannot infer allocation sizes. Integer pointer-span comparisons
target the ordinary address representation on Linux and Darwin. The generator
uses finite-precision math and is not an exhaustive numerical accuracy test of
libm. It performs no channel mixing, normalization, resampling, RMS computation,
band-limited synthesis or interpolation. Fast-math assumptions are unsupported
because they can discard NaN/finite checks.

## 13. Dependencies blocking further progress

No helper build blocker remains. GUI integration is owned by the desktop agent,
who accepted the header and plans 2,048-frame mono signal previews. Actual guest
GUI/runtime evidence still depends on resolving the launcher/server/runtime
environment described by Wave 04. Native numerical results cannot resolve that
runtime blocker.

## 14. Next-wave assignments

Root can register a `studio_waveform` host target with the two C files, link `m`,
and call `maclinx_instrument(studio_waveform)`. Desktop can use the two agreed
functions for its explicitly labeled original waveform preview. Keep numerical
helper passes separate from guest draw, AppKit and audio-device results.

## 15. How to continue

Review and commit the four assigned files, integrate the host target, and retain
the generated evidence outside the checkout. When guest execution becomes
possible, run the original test binary or GUI smoke path through the established
bounded runner. Preserve genuine framework failures and do not add private
rendering or audio replacements to make the preview pass.

Evidence root: `/workspace/scratch/e9123e96c05b/campaign/wave05-waveform/`.
The report is `report.json`; normal/sanitizer results are `host-test.log` and
`sanitizer-test.log`; LLVM output is `llvm-StudioWaveform.log` and
`llvm-test_waveform.log`. Compiler logs and both original Mach-O objects are
retained alongside them.
