# Wave 01 — Architectural reconnaissance

Work packages 01–10; baseline `54f6d47bbcee71b7682c62b6492aa1faf10a6960`.
The coordinator and three independent worker contexts performed this wave.

## 1. Investigation

Reviewed the inherited runtime, audio implementation, Cocotron desktop stack,
test sources, submodule configuration and build/test prerequisites.

Detailed independent findings and capability rows:

- [Audio, AU and MIDI](../evidence/WAVE_01_AUDIO.md).
- [Foundation, AppKit and graphics](../evidence/WAVE_01_DESKTOP.md).
- [DSP and multimedia](../evidence/WAVE_01_DSP.md).

## 2. Findings

The checkout contains substantial inherited implementations and modern tests.
It is not a skeleton to be replaced. There are 158 top-level submodules. Every
URL was relative to the parent repository, so the fork attempted to fetch
nonexistent dependencies under `mirzotipi-wq`.

The original environment had GCC 14, but no Clang/CMake on PATH, installed
Darling, sound devices or audio server. Original CoreMIDI service stubs and
disabled native PipeWire gaps were explicit source findings.

## 3. Implemented

Converted the 158 top-level `.gitmodules` URLs to explicit upstream locations,
without changing any pinned revision. Added a tracked `tests/maclinx` path
exception to `.gitignore`. Established the capability inventory, dependency
model and campaign documentation. Clang 19.1.7 and CMake 3.31.10 were
provisioned into this campaign's workspace.

## 4. Files

Changed `.gitmodules` and `.gitignore`, and established the capability
inventory, dependency-model and campaign-documentation files. The three
specialist evidence notes linked above contain the detailed findings and
capability rows. No runtime or restricted component implementation changed.

## 5. Public references

The repository's `AGENTS.md`, its build files and exact submodule pins govern
the work. The Darling [build instructions](https://docs.darlinghq.org/build-instructions.html)
and [guest-testing guide](https://github.com/darlinghq/darling-skills/blob/master/darling-guest-testing/SKILL.md)
informed build/test procedure. Public Apple contracts used by the subsystem
reviewers are linked in their evidence notes. No external implementation was
copied.

## 6. Decisions

Preserve mature implementations, distinguish reexport wrappers from missing
frameworks, and correct defects at the existing lower-layer boundary. Repair
dependency locations while retaining the exact pinned revisions. Treat source
findings as candidate defects rather than guest-reproduced failures.

## 7. Commands

Commands included `git submodule status`, scoped `git submodule update --init
--depth 1`, `git ls-files`, source inspection, and a genuine top-level CMake
configure with `-DDARLING_ARCHS=x86_64 -DCOMPONENTS=core -DENABLE_METAL=OFF`.
The environment probe included `unshare --user --map-root-user true`.
Initial sudo/package-manager attempts could not alter the system; required
tool packages were extracted into a local directory.

## 8. Passing evidence

After the initial scoped dependency fetch failed, fetching the exact pins
from the actual `darlinghq` repositories succeeded. Unprivileged user
namespaces worked in the direct `unshare --user --map-root-user true` probe;
this does not establish every kernel feature required by Darling.

Five existing loader support tests compiled with GCC and passed: fat slice
selection, thread stack, socket bitmap, execution policy and image protection.

The graphics reviewer passed swap-pacing and nine existing ASTC codec programs
under AddressSanitizer/UndefinedBehaviorSanitizer. LeakSanitizer could not run
under the execution environment's ptrace, so only leak detection was disabled
for that run.

## 9. Failures

The first scoped submodule fetch failed because the relative URLs resolved
under the fork's nonexistent dependency repositories. The initial top-level
CMake configure failed on absent cctools-port sources and the D-Bus development
package. The interpreter-path test could not initially compile because its
generated `darling-config.h` was missing.

Three first utility-test invocations were missing their required arguments and
displayed usage. These were invocation errors, not implementation defects or
passing tests.

## 10. Not executed

Seven existing AppKit source-compatibility tests were skipped because their
compiler/SDK prerequisites were then absent. Exit zero for that suite was not
counted as API validation. LeakSanitizer could not execute under ptrace, as
qualified above. Full framework builds, guest audio, GUI, GPU and hardware
performance remained unverified.

## 11. Regression control

No runtime code changed during reconnaissance, and dependency URL corrections
did not change any pin. Preserve the distinction between invocation failures,
skipped tests, source findings and executed support-test results.

## 12. Limits

The passing loader support and codec/pacing tests do not qualify the whole
runtime, desktop or audio stack. The user-namespace probe establishes only
that observed capability. Source findings identify candidate defects, not
guest-reproduced failures; CoreMIDI service stubs and disabled native PipeWire
gaps remain explicit.

## 13. Blocking dependencies

Recorded prerequisite failures included absent cctools-port sources and the
D-Bus development package during the initial configure, missing generated
configuration for the interpreter test, and absent compiler/SDK prerequisites
when the AppKit tests were skipped. The original environment had no installed
Darling, sound devices or audio server, and initial system package installation
attempts were unsuccessful. Workspace tool provisioning did not establish a
working guest or hardware backend.

## 14. Next work

Wave 02 owns synthetic Mach-O metadata, captured-log diagnostics, measured
PCM/timing analysis, and machine-readable priority/delta reporting. Later waves
target the concrete defects in the three independent review notes instead of
replacing inherited subsystems.

## 15. Execution instructions

Reuse this source inventory, preserve skipped/blocked outcomes and keep host
and guest evidence separate. Follow the referenced build and guest-testing
procedure, retain exact dependency pins, and do not promote source inspection,
configure attempts or skipped-suite exit status into runtime API validation.
