# Wave 01 — Architectural reconnaissance

Work packages 01–10; baseline `54f6d47bbcee71b7682c62b6492aa1faf10a6960`.
The coordinator and three independent worker contexts performed this wave.

## Investigated and discovered

The checkout contains a substantial inherited runtime, audio implementation,
Cocotron desktop stack and modern test sources. It is not a skeleton to be
replaced. There are 158 top-level submodules. Every URL was relative to the
parent repository, so the fork attempted to fetch nonexistent dependencies
under `mirzotipi-wq`. The first scoped fetch failed; fetching the exact pins
from the actual `darlinghq` repositories succeeded.

The original environment had GCC 14, but no Clang/CMake on PATH, installed
Darling, sound devices or audio server. Clang 19.1.7 and CMake 3.31.10 were
provisioned into this campaign's workspace. Unprivileged user namespaces
worked in a direct `unshare --user --map-root-user true` probe. This does not
establish every kernel feature required by Darling.

Detailed independent findings and capability rows:

- [Audio, AU and MIDI](../evidence/WAVE_01_AUDIO.md).
- [Foundation, AppKit and graphics](../evidence/WAVE_01_DESKTOP.md).
- [DSP and multimedia](../evidence/WAVE_01_DSP.md).

## Implemented and files changed

Converted the 158 top-level `.gitmodules` URLs to explicit upstream locations,
without changing any pinned revision. Added a tracked `tests/maclinx` path
exception to `.gitignore`. Established the capability inventory, dependency
model and campaign documentation. No restricted component implementation was
changed.

## Public references and decisions

The repository's `AGENTS.md`, its build files and exact submodule pins govern
the work. The Darling [build instructions](https://docs.darlinghq.org/build-instructions.html)
and [guest-testing guide](https://github.com/darlinghq/darling-skills/blob/master/darling-guest-testing/SKILL.md)
informed build/test procedure. Public Apple contracts used by the subsystem
reviewers are linked in their evidence notes. No external implementation was
copied. Preserve mature implementations, distinguish reexport wrappers from
missing frameworks, and correct defects at the existing lower-layer boundary.

## Commands and verification

Commands included `git submodule status`, scoped `git submodule update --init
--depth 1`, `git ls-files`, source inspection, and a genuine top-level CMake
configure with `-DDARLING_ARCHS=x86_64 -DCOMPONENTS=core -DENABLE_METAL=OFF`.
The initial configure failed on absent cctools-port sources and the D-Bus
development package. Initial sudo/package-manager attempts could not alter
the system; required tool packages were extracted into a local directory.

Five existing loader support tests compiled with GCC and passed: fat slice
selection, thread stack, socket bitmap, execution policy and image protection.
The interpreter-path test could not initially compile because its generated
`darling-config.h` was missing. Three first utility-test invocations were
missing their required arguments and displayed usage; these were invocation
errors, not implementation defects or passing tests.

The graphics reviewer passed swap-pacing and nine existing ASTC codec programs
under AddressSanitizer/UndefinedBehaviorSanitizer. LeakSanitizer could not run
under the execution environment's ptrace, so only leak detection was disabled
for that run. Seven existing AppKit source-compatibility tests were skipped
because their compiler/SDK prerequisites were then absent. Exit zero for that
suite was not counted as API validation.

## Regressions, limitations and next wave

No runtime code changed during reconnaissance. Source findings identify
candidate defects, not guest-reproduced failures. Full framework builds,
guest audio, GUI, GPU and hardware performance remain unverified. Original
CoreMIDI service stubs and disabled native PipeWire gaps are explicit.

Wave 02 owns synthetic Mach-O metadata, captured-log diagnostics, measured
PCM/timing analysis, and machine-readable priority/delta reporting. It must
reuse this source inventory, preserve skipped/blocked outcomes and keep host
and guest evidence separate. Later waves target the concrete defects in the
three independent review notes instead of replacing inherited subsystems.
