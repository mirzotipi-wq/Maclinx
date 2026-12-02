# Phase 2 status

Baseline: `7e4f9c17c97df6db2f5b9c5e96e178d1adb2d722`, default branch
`master`. This is an active campaign; the agent ledger records actual work,
including unfinished assignments. Phase 1 remains preserved in its own reports.

## First integration checkpoint

| Change | Observed evidence | Boundary |
| --- | --- | --- |
| Typed Audio Unit process and process-multiple dispatch | Actual registry/dispatch host fixture: 50 assertions pass; the same fixture fails 16 assertions against the baseline wrappers. | Host platform adapters; complete guest/Carbon execution remains open. |
| Legacy listener-removal declaration and dispatch | Public 32-bit availability guard restored; original registered-plugin fixture extended. | No 32-bit guest execution claimed. |
| AudioHardwareService forwarding | Seven public wrappers pass recording-boundary, error/output, C11 declaration and C linkage checks. | Virtual volume/balance controls and real HAL notification delivery remain unqualified. |
| CoreMIDI endpoint naming | Production router passes 4,580 native and ASan/UBSan checks, including rename/disposal races and CF ownership. Strict Darwin production/test objects compile. | Process-local endpoints; no timestamp scheduler, interprocess service or hardware transport. |
| Probe result classification | All original probe formats have explicit exact result contracts; unrelated/conflicting/empty PASS summaries are rejected. | Host evidence classifier, not runtime API support. |
| Runtime identity | Clean source/pins, retained CMake configuration and selected installed files are checked; actual offline LFS and filesystem fixtures exercise failures. | Local integrity evidence, not authenticated build provenance or proof of loaded files. |
| Runner lifecycle | Actual subprocess tests verify owned-group timeout cleanup and identity continuity. | Detached guest/server work still requires owned runtime shutdown. |
| Core Objective-C probe | Original Foundation-free probe strictly compiles into x86-64 Mach-O. | Guest assertions not yet executed. |
| Linux CI | Explicit GCC baseline and Clang sanitizer lanes; actual signer/checker regression required in Clang. | Hosted results must be read at their exact source revision. |

## Second integration checkpoint

| Change | Observed evidence | Boundary |
| --- | --- | --- |
| Legacy Carbon floating-point dispatch | All 58 native AU assertions pass; four fractional/negative-zero representation cases fail before repair. Production and fixture i386 Mach-O objects compile. | Recording Carbon boundary; no 32-bit guest execution. |
| Explicit AudioConverter codec selection | 18 production entry-point checks pass; eight fail before repair. Unsupported nonempty class requests now fail instead of silently selecting a default codec. | Codec identity mapping and codec execution remain unimplemented by this change. |
| vDSP maximum magnitude | Singleton in-place output and signed reverse strides fixed; original alias assertions and UBSan diagnostics reproduced before repair. | The existing empty-vector result is preserved pending a public-specification conflict decision. |
| Double vector arithmetic | Six typed public operations replace stubs; 148 checks pass with GCC, Clang and sanitizers, including reverse strides and exact in-place vectors. | Numerical production-source evidence, not executed guest ABI qualification. |
| CMTime precision reporting | Six original regressions fail before repair; 24,778 timing assertions pass afterward. Seconds lost during scaled multiplication now set the rounded flag. | Existing numeric result selection and truncation history are preserved. |

## Third integration checkpoint

| Change | Observed evidence | Boundary |
| --- | --- | --- |
| Complex vector conversion | Typed double conversion and canonical in-place float/double layouts execute against original vectors; double conversion has 29,592 checks and float conversion adds 17,420 comparisons. | Arbitrary partial overlap and reversed/shifted backing planes are not claimed. |
| Double reductions and clipping | Typed sum-of-squares and clipping operations pass 52 GCC/Clang checks. All ten newly implemented double APIs strictly compile through public C and C++ headers for x86-64 and i386. | ABI object compilation is not guest execution. |
| Listener allocation failures | Actual listener registry allocation regression reproduces a baseline deadlock and passes after moving final-owner destruction outside the registry lock. | Public HAL notification reachability remains unqualified. |
| Empty time-range union | Eight original regressions fail before repair; 24,816 timing checks pass afterward. | Two-empty-range anchor behavior is left unchanged. |
| Extreme finite tempo conversion | Production MusicSequenceTime.cpp uses exponent-separated scaling and preserves subnormal BPM. Actual-source host regressions and 200,000 independent finite comparisons pass. | Synthetic sequence/event setup; no playback or guest execution. |
| Signed fixed-point PCM | Production converter passes 120 signed layout combinations with correct binary-point scaling, headroom, saturation, endian handling and integer conversion; baseline fails 677 assertions. | Host class execution; unsigned fixed point and sign-consuming fractions remain unsupported. |
| Linear sample-rate conversion | Selected Linear complexity now interpolates adjacent samples. Original impulse, partition, reset, rate and short-stream contracts pass with GCC and Clang sanitizers. | Host production-source execution; endpoint conventions are not claimed to match undocumented Apple behavior. |
| PCM numerical bounds | Nonfinite/negative rates and unrepresentable ratios/counts fail explicitly. Request sizing and buffer-size properties avoid out-of-range conversions; original sanitizer counterexample and independent normal-rate oracle are covered. | Representation bounds, not measured Apple sample-rate limits; zero-rate passthrough preserved. |
| Graphics helper extent validation | Original large-coordinate counterexample now rejects a collapsed interior rectangle without changing output. GCC/Clang and sanitizer runs pass 263,736 helper checks. | Host geometry helper, not displayed GUI execution. |
| Sample-buffer contracts | Earliest presentation time, subdivision error and callback-child attachments repaired; strict public-SDK production/test objects compile. A dedicated guest probe and exact result classifier were added. | CoreFoundation-backed sample-buffer assertions have not executed. |
| WAVE file alignment probe | Original eight-case public API fixture checks RIFF padding and PCM byte/packet/frame accounting; strict x86-64 Mach-O object compiles. | Predicted odd-byte padding failure remains unconfirmed; no file-writer repair is claimed. |
| AudioQueue reset probe | Original public API fixture checks callback re-enqueue rejection during reset with bounded callback completion; strict SDK object and exact classifier checks pass. | Runtime reset behavior and deferred disposal remain unqualified; no lifecycle fix is claimed. |

The integrated local Clang suite passes **43/43 CTest entries** and the GCC
suite passes **40/40 applicable entries**, including the new tempo and PCM
production-source targets. Clang-only AU and real signing tests
are required explicitly in hosted CI. Local LeakSanitizer reports that its
tracing prerequisite is unavailable; local runs use `detect_leaks=0` while
retaining address and undefined-behavior instrumentation. CI retains normal
leak checking.

Current native `mldr`, `darling`, `darlingserver`, `adhoc-sign` and
`adhoc-sign-check` targets built from the pinned source using Clang 19.1.7 and
CMake 3.31.10. This is a native build, not an installed full guest runtime.

## Current runtime gate

The new Linux workflow selects the current x86-64 `core` component, installs
into its own prefix, records identity and requires original Mach, dispatch,
Objective-C core and CoreFoundation probes. Direct `darling exec` avoids a
guest login-shell dependency. Complete logs and failed/blocked results are
retained; no older release library is accepted as a runtime substitute.

The first [hosted core run](https://github.com/mirzotipi-wq/Maclinx/actions/runs/46802070578)
at `ffda8dbcf87b1d907f9c01e98c198bc07a492b7b` passed configuration, the complete
selected core build, normal installation and source/install identity checks.
All four original probes compiled, linked and passed real ad-hoc signature
verification. **All four guest runs failed before API assertions**, with
`Timed out waiting for shellspawn in container`. The guest milestone remains
blocked at runtime startup. [runtime_attempts.json](runtime_attempts.json)
records the exact revision and retained artifact identity.

The original evidence collector missed the separate `var/log` tree and collected
logs only after shutdown. Commit `8da06d206f96afc0532c4c6547ff9aaa3af19ac3`
captures both log trees before shutdown and enables the existing supported
server debug logging. Its diagnostic runtime attempt is in progress; no exact
underlying startup cause is asserted yet.

Both hosted GCC and Clang sanitizer lanes are
[green at that published revision](https://github.com/mirzotipi-wq/Maclinx/actions/runs/46806335064),
including the required actual signer/checker and native AU/HAL regressions.
The versioned-linker discovery failures from the earlier attempts are repaired;
required tests still fail rather than silently skipping. CI outcomes remain
tied to their actual revision.

No Logic Pro, displayed Studio GUI, captured guest audio, physical device or
performance support is established by these results.

## Provenance

Changes use existing project interfaces, public Apple API contracts, public
Git/Git LFS and filesystem semantics, and independently written fixtures.
Relevant API links are recorded in the tests, source comments and runtime
README. No proprietary application, installer or restricted implementation was
used. Existing dependency pins and upstream attribution are retained.
