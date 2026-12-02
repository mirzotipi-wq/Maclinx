# Wave 02 — Audio diagnostics (work packages 17–19)

## Investigated / prior-wave inputs

Consumed `wave01-audio.md`: existing HAL tests often measure silent callbacks rather than actual PCM, native PipeWire remains disabled, and there is no validated hardware latency result. Diagnostics therefore analyze supplied WAV samples and monotonic callback records without implying backend execution or compatibility.

## Implemented and modified files

- `tools/compatibility/diagnostics/audio.py`: standard-library-only reusable JSON-compatible measurements.
- `tests/maclinx/diagnostics/test_audio.py`: 19 original unittest cases with generated waveforms/byte containers and callback timestamps.
- This temporary report outside the repository. No framework code or shared CLI changed. No commits/pushes.

Public entry points:

```python
analyze_wav(path, *, expected_tone_hz=None, reference_path=None, max_step=None)
analyze_callbacks(timestamps_ns, *, frame_counts=None, sample_rate=None,
                  requested_buffer_frames=None)
```

Both return dictionaries, with `schema_version=1` and kind `wav_analysis` or `callback_timing_analysis`. `AudioAnalysisError` is a `ValueError` subclass for unsupported/malformed input; OS file errors propagate normally. Root owns CLI integration.

### Work package 17: recorded sample measurements

Reads RIFF/WAVE in bounded blocks, accepting integer PCM 8/16/24/32 and IEEE float32. Integer PCM retains the conventional 16-byte format header; non-extensible IEEE float requires the complete 18-byte WAVEFORMATEX header with cbSize=0. Also accepts WAVEFORMATEXTENSIBLE for those encodings when all container bits are valid. Validates RIFF/chunk lengths, padding boundaries, data alignment, byte rate, format GUID/length, and channel mask consistency; rejects duplicate fmt/data chunks and unsupported encodings. Unknown bounded chunks are skipped. Trailing bytes outside RIFF are reported, never interpreted as samples.

Reports per-channel finite/nonfinite/NaN/infinite/zero counts, exact digital silence (empty input is indeterminate), normalized RMS/DC/peak, integer/float rails and float samples outside the nominal range. Rail samples explicitly do not prove clipping.

### Work package 18: continuity and expected signal

Reports maximum adjacent-sample step and location. Only counts steps exceeding a limit when the caller supplies `max_step`; no arbitrary quality threshold is introduced. Optional reference comparison requires identical sample rate, channels and frame count, compares frame zero to frame zero without resynchronization, and reports RMS/mean/max error and adjacent error steps. Missing finite pairs cannot yield a fabricated measurement.

Optional `expected_tone_hz` performs a sine/cosine/DC least-squares fit and reports fitted amplitude/phase, residual RMS, and interpolated rising-crossing frequency error. The model is explicitly for a single stationary sinusoid plus DC. Numerical rank checks guard singular fits; they are not an audio quality pass criterion. Nonfinite samples suppress the frequency estimate because missing crossings cannot support an accurate whole-window estimate.

### Work package 19: callback timing

Accepts integer nanosecond timestamps from one monotonic clock. Differences are taken before floating conversion, preserving short intervals at large clock epochs. Reports min/max/mean/median/p95/population standard deviation, elapsed span and exact non-increasing interval indices; inputs are not silently sorted.

Requested buffer size/rate/nominal period remain separate from observed callback intervals and optional observed frame counts. There must be exactly N−1 `frame_counts` for N timestamps: entry i is the frames supplied by callback i before interval i→i+1. The final callback has no following interval. Optional effective frame rate is computed only with observed counts and strictly increasing timestamps; requested frames are never substituted. No underrun count, timing pass threshold, clock-drift claim or end-to-end latency measurement is inferred.

## Public references / provenance

Only official contract documentation was used; all code and test signals are original. No external implementation or fixtures were copied. No Logic Pro or restricted Apple material was used.

- RIFF boundaries and padding: https://learn.microsoft.com/en-us/windows/win32/xaudio2/resource-interchange-file-format--riff-
- WAV formats/alignment: https://learn.microsoft.com/en-us/windows/win32/api/mmreg/ns-mmreg-waveformatex
- Extensible format metadata: https://learn.microsoft.com/en-us/windows/win32/api/mmreg/ns-mmreg-waveformatextensible
- PCM signedness by width: https://learn.microsoft.com/en-us/windows/win32/medfound/mf-mt-audio-bits-per-sample-attribute
- Monotonic nanosecond timestamps: https://docs.python.org/3/library/time.html#time.monotonic_ns

## Decisions

Use independent offline evidence tooling, with no instrumentation in production callback paths. Keep measurement provenance explicit and avoid automatic pass/fail classifications whose thresholds were not provided. Stream WAV data rather than loading full captures. Reject unsupported formats instead of guessing sample representation.

## Commands and validation results

- Read-only status/tool inventory and official primary-documentation lookup.
- `python3 -m unittest discover -s tests/maclinx/diagnostics -p 'test_audio.py' -v` — initial 16 tests passed.
- Same command after focused edge review — **19 tests passed**, exit 0; reported test runtime 0.049 seconds.
- Same command after peer review of IEEE float format headers — **21 tests passed**, exit 0; reported test runtime 0.063 seconds. Added rejection of incomplete 16/17-byte float format headers and the specified 18-byte header with cbSize=65535 but no extension. Existing integer-width tests still accept conventional 16-byte PCM format headers; valid 18-byte float headers still pass.
- `python3 -m py_compile tools/compatibility/diagnostics/audio.py tests/maclinx/diagnostics/test_audio.py` — passed, exit 0.

Coverage: all four integer widths and positive/negative rails; two-channel sine/silence; wrong-tone frequency; an original ramp with a deliberate jump; exact reference with a corrupted sample; IEEE float NaN/±Inf/outside-range values; empty capture; extensible PCM; odd unknown chunk padding; malformed headers/chunk lengths/alignment/rates; duplicate data and corrupt format extension; mismatched reference dimensions; numerical parameter rejection; large timestamp epoch; uneven intervals; variable frame counts; duplicate/reversed timestamps; empty/single callback; invalid N−1 frame-count correspondence.

Strict `json.dumps(..., allow_nan=False)` checks cover nonfinite audio and abnormal timestamp reports. No framework tests or backend execution were performed by these diagnostics unit tests.

## Failed / unexecuted tests, regressions

No failing tests remain. No audio framework, Mach-O guest, live server, physical output, recording, hardware latency or sustained realtime performance test was executed here. The implementation did not modify existing production audio behavior. Focused self-review corrected an initial one-sample reference reporting zero adjacent error despite no pair, and prevented a frequency estimate from partial/nonfinite sample windows. Peer review identified acceptance of malformed non-extensible IEEE float headers; the reader now requires the complete WAVEFORMATEX header and cbSize=0, following Microsoft's public WAVEFORMATEX contract. All three corrections are regression-tested.

## Limitations / blockers / next tasks

- Supports basic RIFF only: RF64, RIFX, compressed WAV, float64 and reduced-valid-bit PCM are explicitly unsupported. Duplicate data chunks are rejected instead of merged.
- Channel amplitudes are normalized signal values, not sound pressure or hardware gain. Silence and rail detection are exact digital counts.
- Reference comparison does not automatically align delay, resample, or compensate clock drift. This is deliberate; such corrections can hide dropped samples.
- Sine frequency estimation is meaningful only for its documented simple signal assumption. It is not a general pitch detector or spectrum analyzer.
- Timestamp logs must have a single clock source. Supplied frame/rate data are not independently verified by this module.
- Pure diagnostics tests do not establish captured audio, runtime compatibility or hardware performance.

Next: root integrates the existing API into the shared CLI and Linux CI. Wave 06 can feed genuinely captured PCM and callback logs from an original guest workload into these functions, preserving requested settings, observed samples and unavailable hardware measurements as distinct evidence. Reuse actual HAL production paths and private virtual servers; do not relabel generated host fixtures as guest integration.
