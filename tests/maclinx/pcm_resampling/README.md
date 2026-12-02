# Production PCM resampling contracts

This Linux host lane compiles the actual `PCMConverter.cpp`, including its
private streaming resampler. The shims provide declarations only. It does not
execute the AudioConverter C dispatch wrappers, a Mach-O guest, or hardware.

## Public contract and provenance

Apple's public documentation specifies linear interpolation for the Linear
complexity and identifies Normal as the default algorithm:

- https://developer.apple.com/documentation/audiotoolbox/kaudioconvertersamplerateconvertercomplexity_linear
- https://developer.apple.com/documentation/audiotoolbox/kaudioconvertersamplerateconvertercomplexity_normal
- https://developer.apple.com/documentation/audiotoolbox/kaudioconvertersamplerateconvertercomplexity

The implementation and impulse/ramp fixtures are original. No restricted
implementation, third-party source, application traffic, or Apple binary was
used. Tests check mathematical interpolation in the stream interior. Endpoint
silence extension and rounded stream-length accounting preserve this project's
existing conventions; they do not claim a measured Apple endpoint waveform.
Mastering and MinimumPhase remain unsupported and now fail without changing
state instead of falsely accepting a selection that still executes Normal.

## Coverage

- The 48-to-96 kHz interior impulse has exact half-sample values and no sidelobes.
- One-frame and uneven input/output partitions give identical samples.
- Original ramps at 48-to-32/44.1/96 kHz verify interpolation and output counts.
- Reset, algorithm changes, and rejected selections preserve the stated state.
- Normal continues to use its existing sinc kernel.
- Empty and single-frame streams terminate with finite endpoints.

Before the repair the production source returned `-0.205336079, 0.634319603,
0.634319603` at output indices 61, 63, 65 for an impulse at input index 32.
After the repair it returns `0, 0.5, 0.5`. The same test fails before the change
and passes afterward under AddressSanitizer and UndefinedBehaviorSanitizer.

Include `pcm_resampling/contracts.cmake` from the host suite to register the
`audio_pcm_resampling` target. A standalone equivalent from the repository root:

```sh
c++ -std=c++14 -Wno-multichar -D_Nonnull= -D_Nullable= \
  -Itests/maclinx/pcm_resampling/host_shim \
  -Itests/maclinx/audiounit/host_shim -Isrc/CoreAudio/include \
  -Isrc/CoreAudio/include/AudioToolbox -Isrc/CoreAudio/AudioToolbox \
  tests/maclinx/pcm_resampling/contracts.cpp \
  src/CoreAudio/AudioToolbox/PCMConverter.cpp \
  -fsanitize=address,undefined -fno-omit-frame-pointer -o /tmp/pcm-resampling
/tmp/pcm-resampling
```

The local traced environment cannot run leak scanning; the recorded local run
uses `ASAN_OPTIONS=detect_leaks=0`. This exception is not set in the target or CI.

## Rate and size bounds

The `audio_pcm_rate_bounds` target executes `rate_bounds.cpp` against the same
production converter. It covers directional errors for nonfinite and negative
rates, preserved zero-rate passthrough, int64 frame/count representation limits,
callback requests clamped before integer conversion, and UInt32 byte-size
results. Large absolute rates with an ordinary ratio remain supported; these
are implementation representation limits, not measured Apple rate limits.
The sanitizer lane also enables `float-cast-overflow` for this target.

The original `1e100`-to-`1` input/output rate case triggered an out-of-range
floating-to-UInt32 conversion before repair. It now returns the existing input
sample-rate error before requesting input. A supported `1e12`-to-`1` case
exercises the bounded request, and ordinary 48-to-44.1-kHz byte-size calculations
retain their existing rounding order.

Public API vocabulary and errors:

- https://developer.apple.com/documentation/coreaudiotypes/audiostreambasicdescription/msamplerate
- https://developer.apple.com/documentation/audiotoolbox/1559930-audio-converter-errors
