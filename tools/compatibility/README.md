# Compatibility diagnostics

Run these tools explicitly against original test programs, generated PCM and
captured test logs. They require Python 3.10 or newer and its standard library.
No installed Maclinx is needed to analyze a file. Analysis alone cannot establish
that a macOS application runs.

From the repository root:

```sh
python3 tools/compatibility/compat.py inventory --rank
python3 tools/compatibility/compat.py inventory --check-paths
python3 tools/compatibility/compat.py --output probe.json macho build/probe --arch x86_64
python3 tools/compatibility/compat.py macho build/probe --root /path/to/guest-root \
  --guest-path /Applications/Probe.app/Contents/MacOS/Probe
python3 tools/compatibility/compat.py --output events.json events build/probe.log
python3 tools/compatibility/compat.py compare events before.json events.json
python3 tools/compatibility/compat.py audio build/captured.wav --tone 440 --reference build/reference.wav
python3 tools/compatibility/compat.py callbacks build/callbacks.json
python3 tools/compatibility/compat.py compare inventory before-capabilities.json \
  tools/compatibility/inventory/capabilities.json
```

`--output` belongs before the subcommand. Errors return exit status 2 and a JSON
diagnostic on stderr. A successful analysis means the input was analyzed, not
that the input demonstrates correct runtime behavior. The default output is
JSON on stdout. No generated output file is committed by these commands.

## Evidence boundaries

The Mach-O analyzer reads metadata, load commands and symbol tables. It does not
inspect instructions. Architecture choice is explicit. Dependency resolution
uses a supplied guest filesystem root; absent guest libraries never silently
resolve against Linux system libraries. Unsupported metadata encodings remain
visible. An export is availability evidence, not implementation validation.

Captured-log recognition identifies actionable diagnostics without modifying
runtime code. It includes line evidence and recognition confidence. An absent
diagnostic is not success; disappearance between logs is not proof of a fix.
A timeout is possible hang evidence, not proven deadlock. Versioned
`MACLINX_EVENT` records can carry initialization spans, thread lifecycle and
class/selector introspection from original probes; see `diagnostics/events.py`
for the exact schema. Probe-reported timing remains labeled as such.

WAV analysis measures the supplied PCM: per-channel level, clipping/nonfinite
samples, optional tone fit, caller-selected continuity thresholds and reference
error. It cannot establish that a physical device produced that PCM. Reference
comparison is index aligned; it does not conceal drift by resynchronizing audio.
The native capture fixture and generated-signal approach described in Darling's
[guest-testing guide](https://github.com/darlinghq/darling-skills/blob/master/darling-guest-testing/SKILL.md)
should be used for backend validation.

Callback input is an object containing monotonic integer `timestamps_ns` and
optionally `frame_counts`, `sample_rate`, `requested_buffer_frames`. There are
N−1 frame counts for N timestamps: count i describes work at callback i leading
to interval i→i+1. Requested buffer size is never substituted for measured frame
counts. Callback jitter is not end-to-end latency. No hardware performance or
sustained stability qualification is inferred from a short synthetic series.

## Inventory and priorities

`inventory/capabilities.json` is a curated, source-backed subsystem inventory.
It deliberately separates implementation status from contextual validation.
All evidence paths are repository relative; `--check-paths` checks they exist
after required submodules are initialized. It does not reinterpret a CMake file
as proof of compilation.

Priority factors are explicit ordinal engineering estimates from 0 to 5.
The score is `(3 × transitive dependents + 4 × audio importance + 4 × startup
importance + 2 × documentation + 2 × test readiness + maturity) / (1 +
complexity + regression risk)`. Dependents are counted once across diamond
paths. Unknown dependencies and cycles are rejected. The score orders work;
it is neither a probability nor a compatibility percentage.

Run regressions with:

```sh
python3 -m unittest discover -s tests/maclinx -p 'test_*.py' -v
```

Provenance: original implementations using public format/API documentation and
the existing repository's diagnostic conventions. No proprietary application,
restricted Apple source or external copied implementation is an input.
