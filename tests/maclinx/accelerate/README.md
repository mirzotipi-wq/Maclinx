# Public Accelerate umbrella contracts

The original C and C++ clients include only `<Accelerate/Accelerate.h>` for
the framework API. They check public vDSP scalar/aggregate layouts and typed
function pointers, then call actual vector multiply, reduction and Hann-window
functions. The C++ object must import `_vDSP_vsmul`, `_vDSP_sve` and
`_vDSP_hann_window` with ordinary C linkage.

The umbrella now exposes the repository's typed vDSP header through a relative
header symlink. It reuses the same declarations as the vDSP library; it does
not introduce an independent declaration set. Existing vImage inclusion and
the Accelerate -> vecLib -> vDSP library re-export hierarchy are retained.

```sh
python3 tools/compatibility/guest.py --probe accelerate-umbrella-c \
  --build-dir /tmp/mx-accelerate-c --guest-root /path/to/guest --link
python3 tools/compatibility/guest.py --probe accelerate-umbrella-cpp \
  --build-dir /tmp/mx-accelerate-cpp --guest-root /path/to/guest --link
```

Campaign builds use the real source SDK and a complete current vDSP dylib
linked with ordinary undefined-symbol checking. The surrounding Accelerate
and vecLib re-export images and lower runtime come from the identified public
Darling fixture. Linking those clients is not execution of their assertions.
The numerical host tests independently execute the actual current vDSP source.

## Remaining mathematical API work

The inspected BLAS and LAPACK headers still contain generic `void *name(void)`
declarations, including names whose public contracts require typed scalar,
pointer and matrix arguments. The vMisc header similarly exposes generic
`VV*`/`vv*` names. Export presence is not ABI or numerical compatibility.
Those headers are deliberately not presented as a working typed API through
this change. Full public vecLib header organization remains incomplete.

Before expanding this surface, select documented entry points, preserve the
public C/Fortran integer widths and complex representation, and test both
header calls and linked behavior. Establish separate LP64 and any optional
ILP64 contracts instead of exposing the host library's ABI accidentally.
Matrix multiplication, factorization/solve, vForce special values and error
behavior need independent mathematical oracles. Convolution, correlation,
resampling, real-double FFT and broader complex/vector operations remain
outside the new spectral coverage; inherited implementations and stubs retain
their existing evidence states. No SIMD speed or latency claim is made.

## Public references and provenance

- [Accelerate](https://developer.apple.com/documentation/accelerate).
- [vecLib](https://developer.apple.com/documentation/accelerate/veclib).
- [vDSP programming guide](https://developer.apple.com/library/archive/documentation/Performance/Conceptual/vDSP_Programming_Guide/).
- [BLAS](https://developer.apple.com/documentation/accelerate/blas).
- [LAPACK](https://developer.apple.com/documentation/accelerate/lapack).

The clients and checks are original. No external numerical implementation or
proprietary application material was copied. Detailed spectral definitions,
error bounds and limitations are documented with the vDSP tests.
