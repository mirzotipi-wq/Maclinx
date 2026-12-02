# Production PCM fixed-point contracts

`contracts.cpp` executes the actual `PCMConverter.cpp` on the Linux host. The
host boundary supplies declarations only, with no replacement conversion code.
Original arithmetic vectors cover 120 signed layouts across 8/16/24/32 significant
bits, fraction counts, both byte orders, high/low alignment, padding, extrema,
exact float64 round trips, headroom, integer PCM, and fraction changes. Boundary
vectors cover the float64 values immediately below, at, and above positive and
negative half steps, including range edges, plus NaN, infinity, and overflow
saturation. Unsupported
unsigned, floating-point fraction flags, and fractions consuming the sign bit are
rejected rather than silently treated as ordinary PCM.

Public contract sources:

- https://developer.apple.com/documentation/coreaudiotypes/klinearpcmformatflagssamplefractionshift
- https://developer.apple.com/documentation/coreaudiotypes/klinearpcmformatflagssamplefractionmask

A nonzero fraction count locates the binary point. The ordinary zero-fraction PCM
path keeps its existing behavior. Fixed-point output rounds to the nearest stored
integer (ties upward) and saturates at the actual signed range; no undocumented
32-bit normalized-PCM precision cap is applied. No restricted source, copied code,
third-party fixture, or proprietary application informed this implementation.

Run from an environment with Clang or GCC and their sanitizer runtimes:

```sh
CXX=clang++ bash tests/maclinx/pcm_fixedpoint/run.sh /tmp/pcm-clang
CXX=g++ bash tests/maclinx/pcm_fixedpoint/run.sh /tmp/pcm-gcc
```

The local tracing environment requires `ASAN_OPTIONS=detect_leaks=0`; this is a
local execution override, deliberately not set by the test script or CI. Public
API regression vectors are also in `tests/src/audioconverter_pcm.c`; host execution
of this class test is not a claim of guest API execution.
