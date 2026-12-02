# vDSP periodic windows and complex FFT contracts

This workload executes the actual Maclinx vDSP C sources. Its Linux results are
CPU implementation evidence; the source-SDK Mach-O builds and eventual guest
execution are separate stages. It does not replace or simulate Accelerate with
a private test implementation. The independent numerical oracle lives only in
the test executable.

## Implemented public subset

The float and double forms of `vDSP_hann_window`, `vDSP_hamm_window` and
`vDSP_blkman_window` now generate periodic windows. Their phase denominator is
the requested length N. The half-window flag writes ceil(N/2) values from the
same full window, leaving the rest of the caller's array alone. The normalized
Hann form uses the public function documentation's coefficient 0.8165; exact
bit identity with an Apple implementation is unmeasured. No alternative
normalization or symmetric N-minus-one convention is silently substituted.

`vDSP_fft_zip`, `vDSP_fft_zop` and their double forms implement one-dimensional
split-complex, radix-2 transforms. The new double setup/destroy functions own
precomputed double weights. The float entry points reuse the existing float
radix-2 engine. A larger setup may transform a smaller vector. A forward
transform has a negative exponent; an inverse has a positive exponent and no
1/N scaling. A forward/inverse pair therefore returns N times its input.

The public header provides typed signatures, double complex types, FFTSetupD,
the public window flag values and C linkage for C++ callers. The matching
twelve generic stubs are removed. Other unimplemented entries retain their
existing status; adding C linkage does not implement them.

## Memory, strides and lifetime

The kernels allocate no storage and take no locks. Only setup creation allocates
FFT weight arrays. Setup contents are immutable while used, but callers must
keep the setup alive and serialize its destruction against every active use.
No end-to-end realtime deadline, SIMD speed or guest allocator guarantee is
claimed.

Positive and negative nonzero strides address individual float or double
elements. In-place transforms support separate arrays or interleaved real and
imaginary components whose actual scalar slots are distinct. The range checker
guards signed-index multiplication, byte-span overflow and address wrapping;
it does not establish that arbitrary caller pointers refer to live allocations.
Capacity, alignment and lifetime remain the caller's responsibility.

Out-of-place calls preserve the input and write only output scalar slots. This
implementation supports disjoint input/output backing spans and exact matching
input/output descriptors with the same stride; the latter reuses the in-place
kernel. Other partial or shared-backing input/output layouts are unsupported
and leave the arrays unchanged. This includes disjoint scalar slots whose
input/output backing spans overlap. Use the explicit in-place API or distinct
backing storage for this bounded subset. The exact-alias convenience and
defensive rejection policy are not claims about undocumented Apple behavior.

The new void entry points defensively leave output unchanged for null pointers,
invalid directions, zero strides, unrepresentable ranges, overlapping split
scalar slots or transforms larger than their setup. Window functions likewise
perform no writes for zero length, invalid flags, null output or unrepresentable
output range. These invalid-input policies have no public error return and are
not an asserted macOS quirk. Stale/forged setup handles are outside the contract.

Both setup families retain the bounded exponent range 0 through 30; allocation
failure returns NULL. Exponent zero is a one-element complex transform, not a
zero-element transform. Radix 3 and radix 5 setups are rejected. Double real
FFT, 2D/batched FFT, temporary-buffer FFT and DFT setup/execute APIs remain
unimplemented. The inherited float real-FFT arithmetic and its factor-of-two
packing are preserved; the new complex validation does not qualify malformed
input behavior in that older path.

## Independent tests

`vDSPSpectralTest.c` contains:

- Four-point hand vectors for all four window choices, plus zero, singleton,
  odd, even and larger lengths through 1024. Independent sine-squared
  identities provide the matrix oracle, with leading/trailing guards and
  half-window tail checks. Tolerances are 2e-7 for float and 3e-15 for double.
- A direct long-double O(N squared) DFT for both signs on lengths 1 through 256.
  Inputs are original exact binary fractions. The test has no radix-2 stages,
  FFT weight table or bit reversal shared with the implementation. Its absolute
  bounds are 8e-7 times N for float and 2e-14 times N for double.
- Independent zero, complex constant, impulse, shifted impulse and complex
  single-bin spectra at length 1024, using a larger setup.
- Separate forward and inverse comparisons, followed by the documented N-scale
  round trip. Normalized round-trip bounds are 2e-6 times (1+log2N) for float
  and 2e-14 times (1+log2N) for double.
- Different input/output strides, negative strides, exact aliasing, in-place
  interleaved scalar slots, input preservation, guard regions and stride gaps.
- Local defensive policies for null/invalid directions and strides, oversized
  exponents, invalid radices, overlapping scalar slots, partial aliases,
  LONG_MIN/LONG_MAX and numeric address-wrap boundaries.

The final normal and ASan/UBSan runs pass 141,295 checks, with maximum observed
absolute errors of 6.10351562e-05 for float and 3.13649876e-13 for double. Counts
cover repeated numerical and guard assertions, not separate implemented APIs.
Final source identity and any subsequent review corrections are recorded in the
wave evidence. The unchanged `vDSPTest.c` remains the inherited float real-FFT
and vector regression workload; its results are recorded separately.

`header_linkage.cpp` is compiled as C++ and linked against C-compiled production
objects, checking both unmangled linkage and basic typed call behavior. It does
not infer C++ linkage from symbol inventory alone.

From this vDSP directory, a normal native build is:

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror -pedantic -Iinclude \
  tests/vDSPSpectralTest.c src/fft.c src/fft_double.c src/windows.c \
  -lm -o /tmp/vdsp-spectral
/tmp/vdsp-spectral
```

The sanitizer build adds `-g -O1 -fsanitize=address,undefined
-fno-omit-frame-pointer -fno-sanitize-recover=undefined`. Local recorded runs
disable only LeakSanitizer with `ASAN_OPTIONS=detect_leaks=0`; UBSan uses
`halt_on_error=1`. No warning is suppressed. Two inherited forced-vectorization
pragmas in extrema.c were removed because they failed strict GCC/Clang builds;
the arithmetic was not changed. Optimization remains enabled.

## Public references and provenance

Implementation and fixtures are original work from public API contracts and
Fourier/window mathematics. Existing Maclinx real-FFT code is retained and
reused. No external implementation, restricted Apple source, CoreCrypto,
proprietary binary, application fixture, disassembly or instruction inspection
was used. No new dependency is introduced; the existing C math runtime suffices.
The SDK header mirror was consulted only for public type, enum and declaration
facts, not implementation.

- [Hann window](https://developer.apple.com/documentation/accelerate/vdsp_hann_window.md) and [double Hann](https://developer.apple.com/documentation/accelerate/vdsp_hann_windowd): coefficient, periodic phase and half-window count.
- [Hamming window](https://developer.apple.com/documentation/accelerate/vdsp_hamm_window.md) and [Blackman window](https://developer.apple.com/documentation/accelerate/vdsp_blkman_window.md): public mathematical definitions.
- [Complex in-place FFT](https://developer.apple.com/documentation/accelerate/vdsp_fft_zip.md) and [double form](https://developer.apple.com/documentation/accelerate/vdsp_fft_zipd.md): typed arguments and setup reuse.
- [Complex out-of-place FFT](https://developer.apple.com/documentation/accelerate/vdsp_fft_zop.md) and [double form](https://developer.apple.com/documentation/accelerate/vdsp_fft_zopd): separate input/output strides.
- [Double FFT setup](https://developer.apple.com/documentation/accelerate/vdsp_create_fftsetupd.md): radix-2 support, setup capacity and NULL on failure.
- [Fourier data packing and scaling](https://developer.apple.com/documentation/accelerate/understanding-data-packing-for-fourier-transforms.md): complex inverse scale and distinct real packing.
- [Stride conventions](https://developer.apple.com/documentation/accelerate/controlling-vdsp-operations-with-stride): scalar addressing and negative strides.
- [Public Apple SDK vDSP declarations, mirrored](https://github.com/phracker/MacOSX-SDKs/blob/master/MacOSX10.9.sdk/System/Library/Frameworks/Kernel.framework/Versions/A/Headers/vecLib/vDSP.h): double public types, extern C and enum values only.

No claim is made for vector/matrix completeness, BLAS/LAPACK, vForce, other FFT
families or a working installed Accelerate guest. Root's umbrella/header and
framework links are separately reported integration stages.
