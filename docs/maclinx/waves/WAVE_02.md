# Wave 02 — Reusable compatibility diagnostics

Work packages 11–20 consume Wave 01's source inventory and execution limits.
Implementation owners used separate contexts and disjoint files.

## 1. Investigation

Reviewed captured runtime diagnostics, Mach-O metadata, PCM/timing measurements
and capability evidence requirements using Wave 01's source inventory and
execution limits.

## 2. Findings

The inherited runtime emits several formats, including framework-prefixed audio
stubs. Mach-O symbol tables describe availability rather than behavior. PCM
files and callback intervals provide different measurements; neither requested
buffer settings nor successful API returns establish physical audio output.
The inventory contains 37 representative subsystems, not an exhaustive API count.

## 3. Implemented

Implemented bounded thin/universal Mach-O metadata and rooted resolution,
captured-event classification with evidence and observation deltas, WAV and
callback-interval analysis, contextual capability validation, dependency graphs,
transparent priorities and inventory comparisons. A JSON CLI exposes these
offline tools, with original regression tests.

## 4. Files

- `tools/compatibility/diagnostics/macho.py`: bounded thin/universal metadata in
  both byte orders, architecture selection, dependencies/rpaths, classic public
  imports/exports and weak references, rooted resolution and structured errors.
- `diagnostics/events.py`: dyld/ObjC/stub/IPC/thread/crash classification, line
  evidence, original-probe initialization/thread records and observation deltas.
- `diagnostics/audio.py`: integer PCM/float32 WAV measurements, tone/reference/
  continuity analysis and callback interval/frame-count reports.
- `inventory/model.py`: capability states, contextual validation, dependency
  graph, transparent priorities and inventory comparisons.
- `compat.py`, README and `tests/maclinx`: usable JSON CLI and original tests.

## 5. Public references

Public Mach-O metadata, Apple dynamic-library documentation, Microsoft RIFF/
WAVEFORMATEX documentation and existing diagnostic conventions informed the
original implementations. Details and references are in
[Mach-O evidence](../evidence/WAVE_02_DSP.md),
[event evidence](../evidence/WAVE_02_DESKTOP.md), and
[audio evidence](../evidence/WAVE_02_AUDIO.md).

No proprietary application or restricted-source inputs were used.

## 6. Decisions

Diagnostics are offline and opt-in; no production debug paths were added. High
validation states require contextual evidence; performance qualification
additionally requires named measurements, units and conditions. Compilation
context cannot support execution claims.

## 7. Commands

Commands included `python3 -m unittest discover -s tests/maclinx -p 'test_*.py'`,
CLI validation of checked-out evidence paths and ranked JSON output, and
`git diff --check`.

## 8. Passing evidence

`python3 -m unittest discover -s tests/maclinx -p 'test_*.py'` passed **98 tests**
at integration. The CLI validated checked-out evidence paths and produced ranked
JSON. `git diff --check` passed.

## 9. Failures

Independent review reproduced: missing framework-prefixed audio
stub recognition; stale fingerprints concealing changed failures; malformed
float WAV extensions accepted; source-only entries claiming validation;
non-integer schema versions; and recursive graph checking failing on a valid
1,100-node chain. A test-discovery package-name collision was also identified.

## 10. Not executed

These are host-tool tests. No guest API, real audio backend, display or GPU was
executed. Passing diagnostic tests must not be promoted into framework
runtime-validation records.

## 11. Regression control

The independently reproduced issues listed above were corrected and pinned by
original regressions. The test-discovery package-name collision was also fixed.
Corruption fixtures are independently generated. No production runtime changed.

## 12. Limits

Mach-O export tries, bind opcodes and chained fixups remain explicitly unparsed.
Filesystem lookup is not full dyld or shared-cache emulation. WAV comparisons
need matching formats and aligned frame indices. Incomplete logs cannot prove
a fix from silence. Priority factors are declared engineering estimates.

## 13. Blocking dependencies

Runtime installation, backend servers and hardware qualification remain
separate blockers. Passing host diagnostics does not supply those prerequisites
or establish guest API execution.

## 14. Next work

Wave 03 must compile original Mach-O fixtures and compare emitted metadata with
LLVM, create ObjC/Mach/dispatch probes, record prerequisites and integrate real
production helper tests into a fast Linux lane.

## 15. Execution instructions

Do not fabricate runtime symbols to force links. Retain distinct compilation,
linking and execution evidence, keep skipped/blocked results visible, and do
not promote host diagnostic tests into framework runtime-validation records.
