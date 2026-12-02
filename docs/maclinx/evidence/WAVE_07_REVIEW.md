# Wave 07 independent original AU/host review

Read-only review of `tests/maclinx/audiounit/OriginalAU.cpp`, `OriginalAUHost.cpp` and `plugin_host.cpp`, their public headers, the production `OriginalDSP` path they call, and relevant source SDK typedefs. No DSP-owned file was edited by this worker. No guest assertion was executed.

## Actionable source finding

**P2 — transient registration failure becomes permanent.** `MXAURegisterOriginals` uses `std::call_once` and returns normally from its lambda even when an `AudioComponentRegister` result is null. The once flag therefore records completion after a partial registration failure, and every later `MXAUHostCreate` fails for that process without retrying the missing registration. The public wrapper can return null on allocation failure. A registration-only mutex plus retrying only null entries preserves existing successful IDs/order without duplicating registrations. Finding sent to the DSP owner and root; resolution is recorded by the owner/integration report.

## Required evidence boundaries

1. `AudioUnitScheduleParameters` is exercised as direct preparation immediately before the next explicit Render. Apple's documented pre-render-notification workflow is not implemented or tested by these fixtures. Adding render notifications would require care: the current instance atomic guard rejects reentrant calls, including ScheduleParameters if called from a future notification while Render owns that guard. Keeping this bounded subset is acceptable when explicitly documented; it is not full scheduling conformance. Source: https://developer.apple.com/documentation/audiotoolbox/audiounitscheduleparameters(_:_:_:).md

2. Optional `--play` copies already rendered PCM into fixed-format IOProc buffers, increments a counter there and stops after all frames are copied. That evidence establishes callback buffers filled. It does not establish drain completion, audible playback, measured latency or real-time AU rendering. Recommended output label: `callback_frames_filled`, with no device-output claim. The host correctly leaves fixed PCM metadata unchanged and returns noErr as required by the IOProc contract. Source: https://developer.apple.com/documentation/coreaudio/audiodeviceioproc.md

3. The original adapter uses a nonspinning atomic guard and fixed scratch storage, and its Engine has no explicit allocation/blocking-lock path. The common framework dispatch still obtains the manager mutex in `instanceInterface`; no-lock claims must remain scoped to the original kernel/adapter rather than the full public call path.

## Checks with no additional blocking finding

- Public selector signatures match the source SDK typedefs, including Float32 SetParameter, const event arrays, Render flags/timestamp arguments and UInt32 MIDI arguments.
- The 4096-frame bound precedes frame-byte multiplication. Effects receive one stereo interleaved float32 scratch buffer, verify callback byte count/channel/pointer metadata before consuming it, propagate input callback errors and respect OutputIsSilence. The output path checks required capacity before processing.
- Scheduling validates the complete bounded batch and available capacity before inserting events. The atomic instance guard prevents concurrent state changes between validation and insertion. Unsupported ramp events are rejected and no CanRamp capability is advertised.
- Host input contexts remain alive for synchronous AudioUnitRender and are cleared afterward. The host is explicitly single-owner, with serialized render/disposal requirements. The optional HAL path retains callback context if stop or IOProc destruction fails.
- Host creation reports the originating API failure and disposes any created units. Rendering errors propagate through the chain; an unsuccessful chain does not copy partially rendered internal buffers into the final output.

These are source/contract review findings. Actual framework execution, device rendering and backend behavior remain pending the guest environment.

## Coordinator resolution

The registration helper now retries missing registrations under a setup-only mutex. The optional HAL summary reports requested state and callback frames filled, without claiming drain or audible playback. PLUGINS.md records the pre-render notification gap and the registry mutex in public dispatch. Final strict source compilation/link evidence is in WAVE_07_BUILD.json; no guest assertion ran.
