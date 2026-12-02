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

The integrated local Clang suite passes **35/35 CTest entries** and the GCC
suite passes **33/33 applicable entries**. Clang-only AU and real signing tests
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

The coherent current guest milestone remains **pending execution** at this
checkpoint. No Logic Pro, displayed Studio GUI, captured guest audio, physical
device or performance support is established by these results.

## Provenance

Changes use existing project interfaces, public Apple API contracts, public
Git/Git LFS and filesystem semantics, and independently written fixtures.
Relevant API links are recorded in the tests, source comments and runtime
README. No proprietary application, installer or restricted implementation was
used. Existing dependency pins and upstream attribution are retained.
