# Studio waveform helpers

`StudioWaveform.h` and `StudioWaveform.c` provide original, allocation-free C
helpers for the Maclinx Studio reference workload. They generate synthetic
samples and reduce an interleaved sample buffer to a selected channel's min/max
envelope. They do not call CoreGraphics, vDSP, an audio device or a playback API.

## Interface

```c
double MXStudioSampleAt(double frequency, double sampleRate, uint64_t sampleIndex);

int MXStudioWaveformBins(const float *samples, size_t frames, size_t channels,
                        size_t channel, size_t bins, float *mins, float *maxs);
```

The header uses only standard integer/size declarations and provides C++ linkage
guards. The implementation needs the C math library for `sin`.

### Sample generation

`MXStudioSampleAt` generates a unit-amplitude sine at the specified sample index:
`sin(2 * pi * frequency * sampleIndex / sampleRate)`. Its sampling rate must be
finite and positive, and frequency must be finite and within
`0 <= frequency <= sampleRate / 2`. Invalid arguments return NaN. Zero frequency
and index zero return zero. It keeps no phase or other mutable state.

The function reduces the index/frequency product modulo the sampling rate using
binary doubling. It never converts the entire integer index to double, avoiding
loss of low index bits above `2^53`, and never forms a potentially overflowing
frequency/index product. Subtraction before modular addition also handles finite
rates near `DBL_MAX`. Work is bounded by the 64 index bits.

Results use ordinary double arithmetic and the platform's `sin`; bit-for-bit
cross-platform identity and a universal numerical error bound are not promised.
Nonintegral frequencies can accumulate floating-point rounding during modular
reduction at large indices. This is a deterministic preview helper, not a
claim of a sample-accurate playback engine, band-limited synthesis, or real-time
scheduling performance. Normal IEEE floating-point behavior is required; do not
compile away finite/NaN handling with fast-math assumptions.

### Waveform bins

Input contains `frames * channels` floats in frame-major, interleaved order.
`channel` selects a zero-based channel. For example, stereo input is
`L0, R0, L1, R1, ...`; selecting channel 1 reads only the right values.

Bin `b` contains the half-open frame range:

```text
[floor(b * frames / bins), floor((b + 1) * frames / bins))
```

The implementation obtains these boundaries with quotient/remainder arithmetic
instead of multiplying a bin index by the frame count. Every frame belongs to
one bin, the bins preserve order, and their sizes differ by at most one frame.
For ten frames and four bins, boundaries are `0, 2, 5, 7, 10`.

| Input condition | Result |
|---|---|
| Valid nonempty input, `1 <= bins <= frames` | Return 1 and write each bin's minimum and maximum. |
| Zero frames, zero channels, zero bins, or an out-of-range selected channel | Return 0 without changing either output. |
| More bins than frames | Return 0; no empty-bin interpolation or duplicated samples. |
| Null pointer, overflowing element/byte dimensions, or unrepresentable address range | Return 0 without reading samples or writing outputs. |
| Input/output overlap, or overlapping min/max output ranges | Return 0; adjacent ranges in the same allocation are allowed. |
| NaN or infinity in the selected channel | Return 0 without changing either output. |
| Nonfinite values in an unselected channel | Ignore those values; only the selected channel contributes. |

The caller supplies actual valid float arrays of the declared lengths. Integer
range checks do not discover the allocation size behind an arbitrary pointer.
Overlap checks use the integer address representation available on the Linux
and Darwin targets. The helper scans the selected channel for finite values
before writing any bin. It uses constant auxiliary storage and linear work in
the frame/bin counts. It does not normalize amplitudes, mix channels, calculate
RMS, interpolate, or assume samples lie within `[-1, 1]`.

## Original compact preview

The native test generates an original two-cycle, 32-frame preview with:

```c
float samples[32], mins[8], maxs[8];
for (uint64_t frame = 0; frame < 32; ++frame)
    samples[frame] = (float)MXStudioSampleAt(2, 32, frame);
int valid = MXStudioWaveformBins(samples, 32, 1, 0, 8, mins, maxs);
```

The first four min/max pairs follow elementary sine values; the remaining four
repeat them. The test compares against independently written quarter/eighth
angle constants. The GUI can generate a denser buffer using the same public
helper and choose no more bins than frames. Label this as an original signal
preview: drawing it does not establish playback or physical audio output.

## Validation

From the repository root:

```sh
gcc -std=c11 -Wall -Wextra -Werror -pedantic \
  tests/maclinx/appkit/StudioWaveform.c tests/maclinx/appkit/test_waveform.c \
  -lm -o /tmp/maclinx-waveform
/tmp/maclinx-waveform

gcc -std=c11 -Wall -Wextra -Werror -pedantic -g -O1 \
  -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer \
  tests/maclinx/appkit/StudioWaveform.c tests/maclinx/appkit/test_waveform.c \
  -lm -o /tmp/maclinx-waveform-sanitized
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 /tmp/maclinx-waveform-sanitized
```

Both GCC 14.2.0 runs passed **93,697 checks** in Wave 05. These include 2,080
small frame/bin partitions with independently calculated boundaries; hand-built
multichannel extrema; one-frame and one-bin cases; output guards; all invalid
dimension/finite/overlap policies; adjacent output spans; large uint64 indices;
extreme finite rates; and the original compact preview. The check count includes
individual bin comparisons, not that many distinct test scenarios. The harness
does not use `assert`, so `NDEBUG` cannot remove its checks.

AddressSanitizer and UndefinedBehaviorSanitizer reported no errors for these
runs. LeakSanitizer was disabled because of the execution environment's leak
inspection restriction; no claim of leak checking is made. The helper itself
does not allocate storage.

Clang 19.1.7 also compiled both C files with the repository source SDK,
`-target x86_64-apple-macos11.0 -D__DARWIN_ONLY_UNIX_CONFORMANCE=1`, and the same
strict C11 warning flags. LLVM and the campaign parser identify both outputs as
x86_64 `MH_OBJECT`: helper 4,064 bytes and test 24,984 bytes in the recorded build.
The helper exports the two declared functions and imports only `sin`. These
object results establish compilation and metadata, not guest execution.

For root's host CMake integration, use the two C files in a `maclinx_test`
target, link `m`, and pass that target through `maclinx_instrument`.

## Provenance and limits

All code, signal values and fixtures are original. Binning and input policies
are this reference application's explicit contracts, not inferred macOS APIs.
The mathematical expected values and small bounded partition formulas were
written independently of the implementation. No external implementation,
proprietary application input, Apple binary or restricted source was used.

Relevant public tool/library documentation:

- [POSIX sin](https://pubs.opengroup.org/onlinepubs/9799919799/functions/sin.html)
- [POSIX isfinite](https://pubs.opengroup.org/onlinepubs/9799919799/functions/isfinite.html)
- [GCC instrumentation options](https://gcc.gnu.org/onlinedocs/gcc/Instrumentation-Options.html)
- [Clang command guide](https://clang.llvm.org/docs/CommandGuide/clang.html)

Native passes validate this original helper in the host environment. They do not
validate CoreGraphics rendering, AppKit, Accelerate/vDSP, audio frameworks,
devices, guest runtime behavior or third-party application compatibility.
