# Wave 02 — Reusable compatibility diagnostics

Work packages 11–20 consume Wave 01's source inventory and execution limits.
Implementation owners used separate contexts and disjoint files.

## Investigation, implementation and modified files

The inherited runtime emits several formats, including framework-prefixed audio
stubs. Mach-O symbol tables describe availability rather than behavior. PCM
files and callback intervals provide different measurements; neither requested
buffer settings nor successful API returns establish physical audio output.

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

The inventory contains 37 representative subsystems, not an exhaustive API count.

## Public references and decisions

Public Mach-O metadata, Apple dynamic-library documentation, Microsoft RIFF/
WAVEFORMATEX documentation and existing diagnostic conventions informed the
original implementations. Details and references are in
[Mach-O evidence](../evidence/WAVE_02_DSP.md),
[event evidence](../evidence/WAVE_02_DESKTOP.md), and
[audio evidence](../evidence/WAVE_02_AUDIO.md).

No proprietary application or restricted-source inputs were used. Diagnostics
are offline and opt-in; no production debug paths were added. High validation
states require contextual evidence; performance qualification additionally
requires named measurements, units and conditions. Compilation context cannot
support execution claims.

## Commands, tests, failures and corrections

`python3 -m unittest discover -s tests/maclinx -p 'test_*.py'` passed **98 tests**
at integration. The CLI validated checked-out evidence paths and produced ranked
JSON. `git diff --check` passed.

Independent review reproduced and corrected: missing framework-prefixed audio
stub recognition; stale fingerprints concealing changed failures; malformed
float WAV extensions accepted; source-only entries claiming validation;
non-integer schema versions; and recursive graph checking failing on a valid
1,100-node chain. Original regressions pin these corrections. A test-discovery
package-name collision was also fixed. No production runtime changed.

These are host-tool tests. No guest API, real audio backend, display or GPU was
executed. Corruption fixtures are independently generated. Passing diagnostic
tests must not be promoted into framework runtime-validation records.

## Limitations, blockers and next assignments

Mach-O export tries, bind opcodes and chained fixups remain explicitly unparsed.
Filesystem lookup is not full dyld or shared-cache emulation. WAV comparisons
need matching formats and aligned frame indices. Incomplete logs cannot prove
a fix from silence. Priority factors are declared engineering estimates.

Wave 03 must compile original Mach-O fixtures and compare emitted metadata with
LLVM, create ObjC/Mach/dispatch probes, record prerequisites and integrate real
production helper tests into a fast Linux lane. Do not fabricate runtime
symbols to force links; retain distinct compilation, linking and execution
evidence. Runtime installation, backend servers and hardware qualification
remain separate blockers.
