# Engineering roadmap from measured blockers

The next major result should be execution of the existing original probes in
a coherent current installation. Adding exports before that would leave the
largest uncertainty unresolved. This roadmap ranks concrete gates and retains
the automated inventory's dependency/readiness estimates as supporting data.

## Ordered gates

| Priority | Work | Completion evidence |
| --- | --- | --- |
| 1 | Finish the complete pinned Linux build and install a matching launcher, server, loader and lower runtime in an owned test environment. | Exact source revision, successful configure/build/install logs, a bounded original guest program reaches its assertions, clean owned-process teardown. |
| 2 | Run the compiled Objective-C, Mach, dispatch and Foundation/CF probes. | Required assertion summaries and nonzero failure propagation; class/category/protocol, ownership, exception, IPC and scheduling results attributed to the installed commit. |
| 3 | Publish the demonstrated Foundation undo fix in its owning dependency and then advance the gitlink. | Original zero-limit-history regression passes in the guest; dependency commit is accessible before the parent pin changes. |
| 4 | Rebuild the complete current IOSurface/OpenGL/CoreVideo/CoreMedia stack. | Missing newer runtime/logging exports resolved by matching current dependencies; every owner rebuilt after private pixel-layout changes; normal undefined-symbol checking retained. |
| 5 | Run AUv2, converter/AV reader and process-local MIDI probes. | Exact PCM data, frame/byte counts, callback errors/retry, disposal, packet ownership and timestamps pass through installed public APIs. |
| 6 | Exercise Studio under an actual display and isolated sound server. | Window/control/document assertions, project reload, imported waveform data, AU render/export and virtual MIDI results; API failures remain visible. |
| 7 | Qualify output and capture independently of API success. | Loopback/captured samples, continuity, underruns, clock drift and measured latency with named device/server/rate/buffer conditions. |
| 8 | Add hardware/interprocess MIDI and broader numerical/media contracts. | Typed ABI and independent tests for each added subset; no promotion from generic export presence. |

The default PulseAudio path can run over pipewire-pulse. Native PipeWire needs
separate self-stop/disconnection, rate-epoch, real-time scheduling and hardware
clock work before changing the default. Begin with a deterministic virtual
server/loopback test, then physical hardware at 44.1/48/88.2/96 kHz and the
requested buffer-size matrix where supported. A rejected configuration is a
reported outcome; do not count it as measured latency.

## Numerical and media follow-ups

Keep the existing independent DFT/window and rational-time oracles. Add real
double transforms, convolution/correlation and resampling contracts only with
explicit normalization, stride, aliasing and boundary rules. Establish public
typed vForce/BLAS/LAPACK interfaces before connecting a licensed host backend;
C/Fortran integer width and complex representation must not accidentally inherit
an incompatible host ABI. Measure numerical residuals and exceptional values
before optimizing with SIMD.

For media extraction, first execute the current WAV/FLAC and short callback-error
fixtures. Then add separate discontinuity, priming/gapless metadata, layout,
resampling and cancellation/concurrent-owner tests. The current continuous
interleaved subset should fail unsupported configurations explicitly rather
than relabeling compressed packets or silently dropping input errors.

## Automated prioritization

```sh
python3 tools/compatibility/compat.py --output /tmp/maclinx-priorities.json inventory --rank
python3 tools/compatibility/compat.py inventory --help
```

The ranking uses transitive dependent counts and declared audio/startup value,
documentation, test readiness, implementation complexity and regression risk.
These factors are engineering estimates; the score is neither a compatibility
percentage nor a performance measurement. Runtime loader/Foundation/dyld/ObjC
appear high because they block many downstream contracts. A concrete build
failure or reproducible defect takes precedence over a generic high score.

After each gate, add the exact command, revision, execution context, assertion
summary and named measurements to the inventory. Compare evidence changes,
not raw symbol totals. Preserve failed/skipped/blocked outcomes and the prior
source identities. Continue using the existing three-worker ownership/review
pattern or an equivalent explicit work-package process.
