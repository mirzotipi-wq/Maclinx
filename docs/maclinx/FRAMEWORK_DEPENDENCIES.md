# Framework dependency and blocker map

This is an engineering dependency graph from scoped source inspection. It is not
a binary-import inventory for any proprietary application, nor a replacement for
the project's actual CMake target dependencies. The machine-readable graph is
[`capabilities.json`](../../tools/compatibility/inventory/capabilities.json).

## Layering

```mermaid
flowchart TD
    App["Original Mach-O workload"] --> UI["AppKit and graphics"]
    App --> Audio["Audio Unit and AudioToolbox"]
    App --> MIDI["CoreMIDI"]
    UI --> Foundation["Foundation and CoreFoundation"]
    Audio --> HAL["CoreAudio HAL"]
    HAL --> PA["PulseAudio or pipewire-pulse"]
    HAL --> PW["Native PipeWire bridge"]
    Foundation --> Runtime["Objective-C, dyld and Darwin runtime"]
    Audio --> Runtime
    MIDI --> Runtime
    Runtime --> Linux["Linux services and darlingserver"]
```

Native PipeWire remains opt-in. A working Linux host helper does not prove
the guest path through these layers. CoreMIDI's Linux transport and cross-process
service boundary need their own validation; the graph does not imply they work.

## Representative subsystems

| Capability | Dependencies | Current implementation strategy |
| --- | --- | --- |
| `runtime.loader` | No framework predecessor recorded | Preserve inherited loader; pin general slice selection and malformed-input behavior with synthetic tests. |
| `runtime.dyld` | `runtime.loader` | Diagnose synthetic strong/weak imports and constructors before changing mature binding code. |
| `runtime.mach` | `runtime.loader` | Retain libsystem_kernel to darlingserver layering; run standalone message and lifecycle probes. |
| `runtime.objc` | `runtime.dyld`, `runtime.mach` | Use original Objective-C probes and explicit class/selector diagnostics. |
| `runtime.dispatch` | `runtime.mach` | Exercise bounded queue/group/TLS probes; classify timeouts without claiming proven deadlock. |
| `foundation.cf` | `runtime.objc`, `runtime.dispatch` | Keep existing CF implementation and bridge identity; test documented collection and run-loop contracts. |
| `foundation.ns` | `foundation.cf` | Build a compact original API contract program before selecting a framework fix. |
| `graphics.cg` | `foundation.ns` | Preserve Onyx2D; validate pixels and geometry in original waveform workloads. |
| `graphics.text` | `graphics.cg` | Execute existing font and glyph tests before adding font behavior. |
| `graphics.ca` | `graphics.cg` | Use existing layer machinery and explicit transaction/lifecycle probes. |
| `desktop.appkit` | `foundation.ns`, `graphics.cg`, `graphics.text`, `graphics.ca` | Build original timeline/mixer workload and run focused control/resize/document probes. |
| `audio.hal` | `foundation.cf`, `runtime.dispatch` | Repair demonstrated property and stream failures while retaining existing device registry. |
| `audio.listeners` | `audio.hal` | Pin remove-versus-delivery ownership with deterministic concurrency tests. |
| `audio.pulse` | `audio.hal` | Use existing Pulse path; reject invalid formats and propagate stream failures. |
| `audio.pipewire` | `audio.hal` | Keep explicit opt-in until device configuration, clock units and stop lifecycle are repaired. |
| `audio.pcm` | `audio.hal` | Preserve native converter; compare deterministic PCM and rate-conversion output. |
| `audio.files` | `audio.pcm` | Use original PCM fixtures and existing native-file path before compressed formats. |
| `audio.queues` | `audio.pcm`, `audio.pulse` | Exercise queue lifecycle and measured PCM capture with explicit backend prerequisites. |
| `audio.au` | `audio.pcm`, `foundation.ns` | Fix registry ownership/lock ordering and validate independent plugin dispatch. |
| `audio.musicdevice` | `audio.au` | Route documented selectors through existing AU component dispatch with sentinel plugin tests. |
| `audio.graph` | `audio.au` | Preserve graph calls through public AudioUnit properties; test original effect chain. |
| `midi.services` | `foundation.cf`, `runtime.mach` | Replace selected generic stubs with documented ABI and original virtual routing tests. |
| `midi.linux` | `midi.services` | Add a native Linux transport only after virtual endpoint and packet semantics are validated. |
| `graphics.cv` | `foundation.cf`, `graphics.cg` | Test existing buffer ownership; implement bounded missing planar storage only with contract tests. |
| `graphics.displaylink` | `graphics.cv` | Correct documented repeated-start/stop errors and pin callback lifecycle. |
| `graphics.imageio` | `graphics.cg` | Reuse existing codec paths; preserve explicit metadata limitations. |
| `graphics.ci` | `graphics.cv`, `graphics.cg` | Validate BGRA/orientation CPU subset and leave unsupported filters explicit. |
| `graphics.gl` | `runtime.loader` | Run existing host pacing regression and later software-Mesa guest pixel readback. |
| `graphics.metal` | `runtime.objc`, `graphics.cv` | Preserve inherited Indium/mslc backend; initialize pinned dependencies and measure real GPU output. |
| `dsp.vdsp` | `runtime.dyld` | Expose correct C/C++ public headers and extend existing FFT/window kernels with independent oracles. |
| `dsp.vforce` | `runtime.dyld` | Select a documented typed subset over existing math layer; generic exports stay stubbed. |
| `dsp.blas` | `runtime.dyld` | Resolve public C/Fortran ABI and host bridge before introducing a licensed backend. |
| `dsp.lapack` | `dsp.blas` | Build on a validated BLAS backend; do not count generic symbol scaffolding as algorithms. |
| `media.time` | `foundation.cf`, `runtime.mach` | Run original rational-time edge cases against existing arithmetic; preserve Mach clock layering. |
| `media.buffers` | `graphics.cv`, `media.time` | Validate documented attachment-sensitive image format matching through direct and sample-buffer APIs. |
| `media.av` | `audio.files`, `audio.queues`, `media.buffers`, `foundation.ns` | Correct PCM output-settings behavior over AudioConverter; never relabel stored compressed packets as PCM. |
| `studio.reference` | `desktop.appkit`, `graphics.ca`, `audio.au`, `audio.files`, `audio.queues`, `audio.musicdevice`, `midi.services` | Execute the compiled original Studio workload, then qualify display and actual captured PCM. Its app-owned effect chain is not an AUGraph, and its small original DFT preview does not invoke vDSP. |

## Prioritization

The prioritizer counts transitive dependents once, combines declared audio/startup
importance and documentation/test readiness, and divides by complexity and
regression risk. All factors are ordinal engineering estimates, not compatibility
percentages. The formula and input factors are exposed in each JSON result.

```sh
python3 tools/compatibility/compat.py inventory --rank
```

Measured blockers must be interpreted with the ranking: obtaining a matching
operational guest enables many tests at once, while bounded host-testable defects
can be fixed independently. An exported symbol or changed state label does not
automatically count as progress. Use the comparison command to review evidence
changes and their actual context.
