# CoreMedia public contracts

`time_contracts.c` is an original public-API test of `CMTime`, `CMTimeRange` and
the existing mapping constructors. It executes the actual production
`CMTime.c`, `CMTimeRange.c` and `CMTimeMapping.c` in a native arithmetic lane,
and is also compiled through the real Darwin source SDK as a guest probe.
No timing framework, rational implementation or successful CF function is
substituted by the native lane.

## Tested scope

| Contract | Original test evidence |
| --- | --- |
| Rational addition/subtraction | Independent signed 128-bit numerator/denominator oracle across integer limits, scales, cancellation and overflow. |
| Integer multiplication | Exact product before scale reduction; positive/negative/zero multipliers including both 32-bit limits. |
| Scale conversion | All six public rounding modes, positive/negative ties, inherited rounding flags and unsigned rounding-carry overflow. |
| Result representation | Same scale/LCM, documented maximum scale, halving on overflow, rounded flag and signed infinity. |
| Time ordering and epochs | Documented special-value order, invalid/indefinite/infinity arithmetic, epoch ordering and duration offsets. |
| Constructors and absolute value | Invalid scales, representable negative integer limit, positive overflow, integer representation of signed floating zero and finite absolute magnitude after scale reduction. |
| Range boundaries | Included start/excluded end, fraction containment, union/intersection, empty clamp, invalid/negative duration and incompatible epochs. |
| Mapping constructors | Source/target preservation, empty source, nonzero duration-epoch rejection. |
| C and C++ public declarations | Independent `time_abi.c` size/alignment/offset/signature checks through the source SDK and C-linkage symbol inspection. |

The numerical oracle uses compiler `__int128` arithmetic, independently of the
production implementation's two unsigned limbs. Its equations combine the
exact rational operands first and round only the result. The timescale and
overflow rules follow Apple's public contracts. The test has 24,724 assertions;
many are repeated boundary combinations rather than independent functions.

The producer uses bounded integer intermediates and remains compilable for
i386, where compiler 128-bit integer types are unavailable. x86-64 C/C++ ABI
checks assert 24-byte `CMTime`, 48-byte `CMTimeRange`, 96-byte `CMTimeMapping`,
four-byte aggregate alignment, field offsets and typed function pointers.
Separate i386 C compilation checks buildability and layout; no i386 execution
qualification is claimed.

## Demonstrated regressions

The same original driver was executed against captured pre-change production
sources and corrected sources. The baseline fails 4,749 assertions; corrected
normal and ASan/UBSan runs pass all 24,724. Representative cases are:

| Inputs | Baseline error | Required result |
| --- | --- | --- |
| `INT64_MIN/1 - INT64_MIN/1` | Negative infinity | Exact zero. |
| `INT64_MAX/2 + 1/2` | A value one second too large, marked rounded | Exact `4611686018427387904/1`. |
| `INT64_MAX/1 - INT64_MAX/2` | Premature scale reduction loses the half unit | Exact `INT64_MAX/2`. |
| `(INT64_MAX/2) * 2` | Positive infinity | Exact `INT64_MAX/1`. |
| `1/50000 + 1/50001` | Uses timescale 1,000,000,000 | Maximum public timescale, value 85,898 with rounded flag. |
| `8198552921648689607/4`, converted to scale 9 | Rounding wraps an unsigned magnitude to zero | Positive infinity; the negative input yields negative infinity. |
| Seconds `-2^63`, preferred scale 1 or 2 | Negative infinity | Representable `INT64_MIN/1`. |
| Clamp a time to an empty range | Returns zero | Invalid time. |
| Mapping duration with nonzero epoch | Returns supplied fields as a mapping | Invalid mapping. |

`CMTimeAbsoluteValue` uses the existing public integer multiplier for the
minimum negative integer, permitting scale reduction when a finite absolute
value can be represented. The new documented `kCMTimeMappingInvalid` constant
has ordinary public C linkage. No other arithmetic API or generic stub surface
was expanded.

## Native arithmetic lane

The only native adapter consists of two declaration-only headers under
`host_shim`: CF declarations needed to compile uncalled serialization, and
`Boolean`/`Float64` scalar declarations. They do not implement CF functions or
replace the actual CMTime structures/functions. Compile with separate function
and data sections, then discard the unused CF serialization at link time:

```sh
clang -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
  -Itests/maclinx/coremedia/host_shim -Isrc/frameworks/CoreMedia/include \
  src/frameworks/CoreMedia/src/CMTime.c \
  src/frameworks/CoreMedia/src/CMTimeRange.c \
  src/frameworks/CoreMedia/src/CMTimeMapping.c \
  tests/maclinx/coremedia/time_contracts.c -Wl,--gc-sections -lm \
  -o /tmp/maclinx-time-contracts
/tmp/maclinx-time-contracts
nm -u /tmp/maclinx-time-contracts
```

The resulting executable has no unresolved CF symbols. Dictionary functions,
CF identity/allocation/ownership, and guest CF behavior are not tested. These
adapters must never be added to a Darwin/framework compilation's include path.
The native driver returns failure when any assertion fails and emits a single
`PASS coremedia-time assertions=24724 failures=0` summary only on success.

Sanitizer builds add `-fsanitize=address,undefined -fno-omit-frame-pointer -g`.
Campaign execution uses `ASAN_OPTIONS=detect_leaks=0:halt_on_error=1` and
`UBSAN_OPTIONS=halt_on_error=1` because its tracing environment prevents the
normal leak-check prerequisite. This is ASan/UBSan evidence, not a leak-check
pass. Ordinary CI need not disable leak detection.

## Real source SDK and guest probe

The guest manifest's `coremedia-time-current-source` probe builds the driver
and all three production sources, links real CoreFoundation/libSystem and uses
ordinary dead stripping. It does not link an invented CoreMedia replacement or
permit unresolved symbols. This current-source executable isolates the tested
time subsystem from separately blocked graphics/framework dependencies.

```sh
python3 tools/compatibility/guest.py --probe coremedia-time-current-source \
  --build-dir /tmp/maclinx-time-objects

python3 tools/compatibility/guest.py --probe coremedia-time-current-source \
  --build-dir /tmp/maclinx-time-link \
  --guest-root /path/to/identified/guest --link
```

`time_abi.c` is compiled separately as C11 and as C++17 (`clang++ -x c++`), with
`-target x86_64-apple-macos11.0`, the real source SDK, blocks and
`-Wall -Wextra -Werror`. The SDK CoreServices subframework search path is needed
by existing headers. Its undefined-symbol inspection must show the ordinary
C names for CMTime functions and `kCMTimeMappingInvalid`, not C++ mangling.
The production units and C ABI probe also compile with
`-target i386-apple-macos10.13`.

The independent x86-64 guest oracle uses compiler 128-bit division support
from the selected real lower runtime; that is separate from production's
portable arithmetic. Source SDK compilation and a linked executable do not
establish that guest calls executed. Run only through an operational,
coordinated Darling guest, with the manifest's required result marker and
external timeout. No guest run was available in this campaign environment.

## Public contracts and provenance

- Apple [CMTimeAdd](https://developer.apple.com/documentation/coremedia/cmtimeadd(_:_:))
  and [CMTimeSubtract](https://developer.apple.com/documentation/coremedia/cmtimesubtract(_:_:)):
  scales, result rounding/overflow, nonnumeric values and epochs.
- Apple [CMTimeMultiply](https://developer.apple.com/documentation/coremedia/cmtimemultiply(_:multiplier:)):
  integer multiplication, scale reduction and rounded-flag propagation.
- Apple [CMTimeConvertScale](https://developer.apple.com/documentation/coremedia/cmtimeconvertscale(_:timescale:method:))
  and [rounding modes](https://developer.apple.com/documentation/coremedia/cmtimeroundingmethod),
  including the public [QuickTime rule](https://developer.apple.com/documentation/coremedia/cmtimeroundingmethod/quicktime).
- Apple [CMTimeCompare](https://developer.apple.com/documentation/coremedia/cmtimecompare(_:_:)),
  [seconds constructor](https://developer.apple.com/documentation/coremedia/cmtimemakewithseconds(_:preferredtimescale:))
  and [absolute value](https://developer.apple.com/documentation/coremedia/cmtimeabsolutevalue(_:)).
- Apple [CMTimeRange overview](https://developer.apple.com/documentation/coremedia/cmtimerange-api)
  and [clamping](https://developer.apple.com/documentation/coremedia/cmtimeclamptorange(_:range:)):
  duration constraints, epochs, half-open ranges and empty-clamp behavior.
- Apple [mapping constructor](https://developer.apple.com/documentation/coremedia/cmtimemappingmake(source:target:))
  and [mapping API](https://developer.apple.com/documentation/coremedia/cmtimemapping-api).

All algorithms and vectors added here are original. No external implementation,
restricted source, proprietary app or binary inspection was used. Existing
source comments claim historical black-box quirks for NaN construction, unknown
rounding modes and empty-range containment. Those paths were left unchanged;
this campaign neither reproduced nor newly endorses their historical evidence.
QuickTime rounding and constructor scale halving are now publicly documented,
so their outdated undocumented-behavior comments were corrected.

## Limits

This is a bounded repair of existing arithmetic and range/mapping constructors.
It does not qualify the entire CoreMedia framework, arbitrary malformed flag
combinations, every nonnumeric range combination, dictionary roundtrips,
timebase/clock synchronization, sample-buffer timing, realtime deadlines or
hardware. Existing ratio/float multiplication, range mapping and description/
serialization generic stubs were not implemented by this assignment. No
macOS black-box execution was used to infer undocumented behavior.

## Sample-buffer timestamp and iteration guest probe

`samplebuffer_contracts.c` is an original fixture for
`CMSampleBufferGetPresentationTimeStamp` and
`CMSampleBufferCallForEachSample`. It checks the earliest presentation time
across explicit entries (including mixed scales and a negative timestamp),
shared timing, missing timing, single-sample callback views, callback order,
early-stop error propagation and the cannot-subdivide result without sample
sizes. It also checks each child's distinct sample size, duration, presentation
and decode timestamps, boolean attachment and dynamically allocated `CFData`
attachment. The fixture releases its own data references before iteration,
retains all three callback children, releases the parent, and checks the same
child properties again before releasing each child. Attachment checks compare
contents only; dictionary identity and mutation sharing are outside this
contract. Callback indices are checked before indexing the fixture arrays.
Its public contract sources are linked in the fixture.

The manifest name is `coremedia-samplebuffer`. It compiles only the original
fixture and requires installed **CoreMedia and CoreFoundation** for linking
and execution. There are no fake CF objects, native adapters or source-linked
replacement frameworks in this probe. CoreMedia is outside the `core` build;
the required core-runtime CI set remains `runtime-mach`, `runtime-dispatch`,
`runtime-objc-core` and `corefoundation`.

```sh
python3 tools/compatibility/guest.py --probe coremedia-samplebuffer \
  --build-dir /tmp/maclinx-samplebuffer-objects

python3 tools/compatibility/guest.py --probe coremedia-samplebuffer \
  --build-dir /tmp/maclinx-samplebuffer-link \
  --guest-root /path/to/identified/guest --link
```

The fixture counts every assertion and always emits one JSON summary with
`schema_version: 1`, `probe: "samplebuffer_contracts"`, `status`, `checks` and
`failures`. Passing requires a successful guest process and exactly one valid
summary with `status: "PASS"`, a positive integer `checks` and integer
`failures: 0`. A failing assertion emits a `FAIL` line, sets the summary status
to `FAIL` and returns a nonzero exit code. The original human-readable success
line alone no longer qualifies as execution evidence.

`tests/maclinx/runtime/test_samplebuffer_probe.py` uses original success and
failure strings to test the actual runner classifier. It rejects missing or
mistyped fields, another probe's identity, zero checks, nonzero failures,
duplicate or malformed summaries, an assertion failure adjacent to a success
summary, and a failed process carrying a success summary. These are host
classification tests, not executions of CoreMedia.

The fixture passes strict `-Wall -Wextra -Werror` x86-64 Darwin object
compilation through the actual source SDK. This establishes declaration and
object compatibility only; no sample-buffer guest execution or framework-link
success is claimed here. Runtime assertions require a coordinated installed
guest with both real frameworks and the runner's normal runtime identity,
signing and bounded execution checks. The fixture does not qualify the entire
sample-buffer API, allocation-failure handling or hardware behavior.
