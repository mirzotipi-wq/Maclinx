# Wave 09 desktop — CoreMedia rational-time correctness

## 1. Investigation

Read AGENTS.md and the published Wave 08 handoff, including its distinction
between direct production-source probes and blocked full graphics frameworks.
Reviewed `CMTime.c`, `CMTimeRange.c`, `CMTimeMapping.c`, their public headers,
existing framework registration and remaining generic time stubs. Assignment
WP087 owns only these timing files and associated original tests. CMCore,
CMAttachment, pixel/media, vDSP and AVFoundation files remain with their owners.

Research covered public result timescales, rational rounding, overflow, epochs,
special values, range boundaries and mapping duration constraints. No restricted
source, external implementation, proprietary app or macOS binary was inspected.

## 2. Findings

Existing arithmetic converted and overflow-checked operands separately before
combining them. This destroyed cancellation and could turn representable
results into infinity. Large least-common-multiple scales used 1,000,000,000
instead of the documented maximum timescale. Multiplication reduced/rounded the
input before multiplying, losing representable products. A scale-conversion
rounding increment could wrap `UINT64_MAX` to zero. The seconds constructor
incorrectly rejected the exactly representable `INT64_MIN` limit.

The range code used special-value ordering as though it established validity,
allowed negative duration ranges to be contained, did not consistently reject
incompatible epochs, and clamped empty ranges to zero despite the documented
invalid result. Mapping constructors accepted nonzero duration epochs despite
an explicit public restriction. These findings were exercised against the
captured original production sources, not inferred from exports.

## 3. Implemented

Addition/subtraction now form an exact signed-magnitude rational numerator,
choose the documented scale and round the combined result. Multiplication does
the same for the exact product. Result-scale halving handles overflow without
pre-rounding operands. Carried rounding flags and documented epoch rules remain.
Portable unsigned limbs retain i386 buildability; no compiler 128-bit type is
used in production.

Scale conversion checks unsigned rounding-carry overflow. The seconds
constructor distinguishes the inclusive negative integer limit from the
exclusive positive limit. Absolute value of `INT64_MIN` delegates to public
integer multiplication so a finite result can use a smaller scale.

Range operations reject invalid duration/scale inputs and incompatible range
epochs; empty clamping returns invalid. Mapping constructors reject nonzero
duration epochs and expose the documented `kCMTimeMappingInvalid` constant.
No new noncontract public API or unrelated generic stub was added.

## 4. Files modified

Production files are `src/frameworks/CoreMedia/src/CMTime.c`, `CMTimeRange.c`,
`CMTimeMapping.c`, and `include/CoreMedia/CMTimeMapping.h`. Tests/documentation:
`tests/maclinx/coremedia/time_contracts.c`, `time_abi.c`, `README.md` and two
declaration-only host headers. Root separately registers CMake and guest probes.

Source locations: `CMTime.c:92` portable division, `:160` rational result
conversion, `:199` seconds construction, `:296` rounding-carry check, `:346`
sum/difference, `:421` multiply, `:487` absolute value. `CMTimeRange.c:32` validity,
`:65` union, `:77` intersection, `:98` containment and `:117` clamp.
`CMTimeMapping.c:22` invalid constant and constructors. Test sections begin at
`time_contracts.c:96` focused regressions, `:117` oracle, `:151` special values
and epochs, `:181` ranges/mappings.

## 5. Public references and provenance

- Apple [CMTimeAdd](https://developer.apple.com/documentation/coremedia/cmtimeadd(_:_:))
  and [CMTimeSubtract](https://developer.apple.com/documentation/coremedia/cmtimesubtract(_:_:)):
  result scales, overflow, rounding and epochs.
- Apple [CMTimeMultiply](https://developer.apple.com/documentation/coremedia/cmtimemultiply(_:multiplier:)),
  [CMTimeConvertScale](https://developer.apple.com/documentation/coremedia/cmtimeconvertscale(_:timescale:method:))
  and [QuickTime rounding](https://developer.apple.com/documentation/coremedia/cmtimeroundingmethod/quicktime).
- Apple [CMTimeCompare](https://developer.apple.com/documentation/coremedia/cmtimecompare(_:_:)),
  [seconds construction](https://developer.apple.com/documentation/coremedia/cmtimemakewithseconds(_:preferredtimescale:))
  and [absolute value](https://developer.apple.com/documentation/coremedia/cmtimeabsolutevalue(_:)).
- Apple [range constraints](https://developer.apple.com/documentation/coremedia/cmtimerange-api),
  [empty clamping](https://developer.apple.com/documentation/coremedia/cmtimeclamptorange(_:range:))
  and [mapping duration epochs](https://developer.apple.com/documentation/coremedia/cmtimemappingmake(source:target:)).

All added algorithms and fixtures are original. Public equations/contracts and
the repository's existing public declarations informed the work; no external
implementation or restrictive material was used. Outdated comments describing
QuickTime rounding and scale halving as undocumented were updated to reflect
current public documentation.

## 6. Decisions

Repair existing arithmetic at the CoreMedia time layer, preserving API shapes,
epoch handling and special-value ordering. Use two portable limbs for production
and compiler signed 128-bit rational arithmetic as an independent x86-64 test
oracle. The maximum numerator/scale product fits the bounded limb width; no
floating approximation is used for integer arithmetic.

Native compilation uses only declarations for uncalled CF serialization and
ordinary linker section elimination. It supplies no CF implementations and does
not claim dictionary behavior. Real SDK compilation independently checks ABI.
The guest source probe links the actual three production time units against
real lower dependencies, without requiring the separately blocked full graphics
framework. Root approved this explicit isolation.

## 7. Commands

```sh
source $CAMPAIGN/env.sh
clang -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
  -Itests/maclinx/coremedia/host_shim -Isrc/frameworks/CoreMedia/include \
  src/frameworks/CoreMedia/src/CMTime.c \
  src/frameworks/CoreMedia/src/CMTimeRange.c \
  src/frameworks/CoreMedia/src/CMTimeMapping.c \
  tests/maclinx/coremedia/time_contracts.c -Wl,--gc-sections -lm \
  -o /tmp/maclinx-time-contracts
/tmp/maclinx-time-contracts

cmake -S tests/maclinx -B /tmp/maclinx-time-host
cmake --build /tmp/maclinx-time-host --target coremedia_time --parallel 4
ctest --test-dir /tmp/maclinx-time-host -R '^coremedia_time$' --output-on-failure

python3 tools/compatibility/guest.py --probe coremedia-time-current-source \
  --build-dir /tmp/maclinx-time-guest \
  --guest-root /path/to/identified/guest --link
```

Executed argument arrays and source hashes are in
`campaign/wave09-desktop/native-report.json` and `compile-report.json`.
Sanitizers add `-fsanitize=address,undefined -fno-omit-frame-pointer -g` and run
with `ASAN_OPTIONS=detect_leaks=0:halt_on_error=1`,
`UBSAN_OPTIONS=halt_on_error=1`. SDK checks use `-Wall -Wextra -Werror`, blocks,
the actual SDK and existing CoreServices subframework search path.

## 8. Passing evidence

Actual production-source native execution passes **24,724 assertions**, both
normally and under ASan/UBSan. Logs: `campaign/wave09-desktop/native.log` and
`asan.log`. Counts include repeated integer/scale combinations, not thousands
of independent APIs. `nm -u` confirms both native executables have no unresolved
CF functions; no CF implementation was supplied by the test.

All ten strict real-SDK compilations pass: the three production files for
x86-64/macOS 11 and i386/macOS 10.13, the x86-64 driver, independent x86-64 C
and C++ ABI/signature units, and the i386 C ABI unit. All outputs have inspected
Mach-O headers. The C++ unit's undefined symbols retain the actual C names:
CMTimeAdd, CMTimeConvertScale, CMTimeRangeGetIntersection, CMTimeMappingMake and
kCMTimeMappingInvalid. No C++ name mangling was introduced.

Root registers the `coremedia_time` host target and
`coremedia-time-current-source` guest probe. Aggregate CTest and real-source
link results are separate coordinator evidence; no local guest execution or
complete CoreMedia framework link is claimed by these object/native results.

## 9. Failing baseline evidence

The final identical driver against captured original production sources fails
**4,749 of 24,724 assertions**. Logs and commands are in
`campaign/wave09-desktop/baseline-final.log` and `native-report.json`.
`before-report.json` preserves the earlier 24,715-assertion baseline too.

| Reproducer | Observed baseline | Corrected result |
| --- | --- | --- |
| `INT64_MIN/1 - INT64_MIN/1` | Negative infinity | Exact zero. |
| `INT64_MAX/2 + 1/2` | `4611686018427387905/1`, rounded | `4611686018427387904/1`, exact. |
| `(INT64_MAX/2) * 2` | Positive infinity | `INT64_MAX/1`, exact. |
| `1/50000 + 1/50001` | `40000/1000000000` | `85898/2147483647`, rounded. |
| Scale `8198552921648689607/4` to 9 | Zero after unsigned rounding wrap | Positive infinity; negative counterpart also pinned. |
| Seconds `-2^63`, scale 1 or 2 | Negative infinity | `INT64_MIN/1`. |
| Clamp a valid time to empty range | Zero | Invalid. |
| Mapping with nonzero duration epoch | Accepted fields | Invalid mapping. |

The captured source hashes identify the baseline. Its failures are not described
as failures of an executed Darwin guest or original macOS system.

## 10. Not executed

No guest assertion, macOS black-box comparison, current installed framework,
dictionary/CF ownership operation, timebase/clock service, sample-buffer
timeline, audio/video scheduling or hardware timing ran. The existing guest
launcher/setup blocker remains. Native arithmetic is not guest ABI/runtime
evidence; Mach-O compilation is not execution.

## 11. Review and corrections

Reviewed limb bounds, sign/cancellation handling, denominator limits, rounded
flag propagation and the signed 64-bit boundary before final compilation.
The independent integer oracle differs structurally from the portable limb
implementation. A concrete quotient/remainder derivation produced the final
unsigned-carry regression: `(4*2^64 - 1)/9` yields quotient `UINT64_MAX` and
remainder 3 when rescaled by 9/4, exposing the previous wrap-to-zero branch.

The coordinator independently checked the public contracts and arithmetic
bounds: at most 96 numerator bits plus 31 scale bits, denominator below 2^62,
and shifted remainder below 2^63. No overflow issue was found; the independent
oracle also stays inside signed 128-bit bounds. The new public invalid-mapping
constant has exactly one source definition and no generic-stub collision.
No existing assertion was removed or weakened. No production logging,
test-only runtime branch, source dependency workaround or unrelated edit was
introduced. Native declaration adapters are isolated from SDK/framework builds.

## 12. Remaining limitations

This repair does not implement the remaining generic ratio/float multiplier,
range mapping, time description or mapping/range serialization stubs. Every
malformed flag combination and every nonnumeric range combination remains
outside the qualified subset. Existing comments claim historical observations
for NaN construction, unknown rounding methods and empty-range containment;
those paths are preserved, not newly reproduced or endorsed by this campaign.

CMTime's rational integer form has no negative-zero representation; the test
checks that `-0.0` construction produces ordinary integer zero. No realtime
performance claim follows from exact arithmetic. i386 evidence is compilation,
not execution. Leak detection is disabled in the traced local environment; no
successful leak-check claim is made.

## 13. Dependencies and blockers

No submodule, external library, native service or dependency pin was changed by
this assignment. Production remains dependent on existing CoreFoundation for
dictionary helpers and libSystem for ordinary math/runtime support. Native
arithmetic links only the real production units and host runtime/math library.
The guest oracle needs real compiler 128-bit division helpers from its selected
lower runtime; production has no such dependency on i386.

Full current CoreMedia linkage still depends on the graphics stack described
in Wave 08. The current-source time probe deliberately isolates the tested
units without unresolved-symbol allowances. A coherent runnable guest is
required before its public-API assertions can be counted as guest behavior.

## 14. Next work

Integrate the bounded host and guest-source probes into the coordinator's
matrix, preserve source identities, and run the guest probe once installation
permits it. Treat CF dictionary behavior, remaining time stubs and clock/media
scheduling as separate work with their own public contracts and fixtures.
Perform the assigned independent read-only review of Wave 09 vDSP changes.

## 15. Instructions for continuation

Read `tests/maclinx/coremedia/README.md` before interpreting native evidence.
Do not introduce host CF adapters into guest builds. Preserve the original
rational oracle, negative/overflow tests and exact epoch/rounding assertions.
Separate arithmetic execution, C/C++ SDK ABI compilation, current-source linking
and actual installed-framework execution in capability records.

Final key source SHA256 (complete manifest:
`campaign/wave09-desktop/source-hashes.json`):

| File | SHA256 |
| --- | --- |
| `CMTime.c` | `92862c8873141bcc843eb1a920dac76d0a0949632c14d38de00a822d5c3d26a6` |
| `CMTimeRange.c` | `b415e64e41ad6df6fc4efec07da9130135a6e5119ee5f8ab4ba7007b0d9ca387` |
| `CMTimeMapping.c` | `3268ec847c4a163a0d915e572417992af4de75e99e10c1c718bae37ddd74a136` |
| `CMTimeMapping.h` | `ef4dfc48d379c1283a584989ff1e079b22a7228b72f8b9ddb27368245a9fa2c3` |
| `time_contracts.c` | `8ff8e28bc54a93679f80c006ded9d642191acd57bf2d7b017de1b417a3a34fb0` |
| `time_abi.c` | `fec1ae805575909081a5e60a69dc03ed0769315afe1d01d9cf89511a9145c3f0` |

No commit or push was made by this worker.
