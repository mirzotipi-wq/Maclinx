# Wave 04: WP039 — Core Foundation contracts

## 1. Investigated

Read `docs/maclinx/waves/WAVE_03.md`, the repository contributor rules, relevant
public source-SDK headers and public Core Foundation documentation. Focused on
collection ownership/callbacks, string encoding boundaries, binary data,
property-list conversion and deterministic absolute-time conversion.

## 2. Discovered

The prepared source SDK supplies all declarations needed for this original
probe. There were no header blockers. Clang 19.1.7 compiles it directly to a
24,448-byte x86_64 Mach-O object with warnings treated as errors. LLVM and the
campaign parser agree on its object type, architecture and 78 external symbol
names (77 unresolved references plus `_main`). Symbol references do not prove
implementation or runtime behavior.

The installed guest root remains absent. The staged runner's explicit-root
resolution of guest `/usr/lib/libSystem.B.dylib` reports `invalid_root`, so it
blocks linking before calling the linker. The Darwin linker itself is present.

## 3. Implemented

An original C guest probe covering custom array/dictionary callback copying,
ownership, equal keys and hash collisions; normal Create/Get/Retain ownership;
copied mutable string keys; UTF-8/UTF-16 equivalence, an interior NUL, surrogate
boundaries, exact and insufficient buffers, malformed UTF-8; CFData copies and
mutations; XML/binary property-list roundtrips and corrupt-input errors; and
CFDate/CFCalendar conversions in explicit GMT.

The program reports the first failed check in JSON, uses a 30-second watchdog,
and emits its final PASS record only after the behavioral checks actually run.
Documentation records contracts, public references, limitations and staged
build/run instructions.

## 4. Files modified

Only these assigned repository files were added:

- `tests/maclinx/foundation/cf_contracts.c`
- `tests/maclinx/foundation/CF_CONTRACTS.md`

The integration owner independently registered `corefoundation` in the guest
manifest. This agent made no guest-runner, production framework, SDK, submodule,
CI or other repository edits, and made no commits.

## 5. Public references and provenance

Complete API links are in `CF_CONTRACTS.md`. Principal references:

- https://developer.apple.com/library/archive/documentation/CoreFoundation/Conceptual/CFMemoryMgmt/Concepts/Ownership.html
- https://developer.apple.com/library/archive/documentation/CoreFoundation/Conceptual/CFCollections/Articles/custom.html
- https://developer.apple.com/documentation/corefoundation/cfstringgetbytes(_:_:_:_:_:_:_:_:)
- https://www.rfc-editor.org/rfc/rfc3629
- https://developer.apple.com/documentation/corefoundation/cfdatasetlength(_:_:)
- https://developer.apple.com/documentation/corefoundation/cfpropertylistcreatewithdata(_:_:_:_:_:)
- https://developer.apple.com/documentation/corefoundation/cfcalendar
- https://developer.apple.com/documentation/corefoundation/cfcalendarcomposeabsolutetime
- https://developer.apple.com/documentation/corefoundation/cfcalendardecomposeabsolutetime
- Public `CFArray.h`, `CFDictionary.h`, `CFString.h`, `CFData.h`, `CFPropertyList.h`, `CFDate.h`, `CFCalendar.h` and supporting public headers in the repository's source SDK.

All source and synthetic vectors were independently authored. No Apple binary,
application artifact, external test fixture, external implementation, restricted
source or CoreCrypto source was inspected or copied. No instructions were
disassembled. The probe calls inherited APIs instead of replacing their logic.

## 6. Architectural decisions

Use public callback interposition points to observe ownership, never
`CFGetRetainCount` or private object layouts. Compare property-list values and
formats instead of assuming serialization ordering. Use an integer-second date
inside the XML property list to avoid inventing a fractional-precision promise.
Use modern CFCalendar APIs with an explicit Gregorian identifier and GMT, rather
than deprecated Gregorian helpers or host-dependent calendar/time settings.
No guesses, warning suppressions or fake runtime services were needed.

## 7. Commands executed

From `/workspace/scratch/e9123e96c05b/Maclinx`:

```sh
. /workspace/scratch/e9123e96c05b/campaign/env.sh
clang -target x86_64-apple-macos10.15 \
  -isysroot /workspace/scratch/e9123e96c05b/Maclinx/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk \
  -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -fblocks -Wall -Wextra -Werror -std=gnu11 \
  -c tests/maclinx/foundation/cf_contracts.c \
  -o /workspace/scratch/e9123e96c05b/campaign/wave04-cf/cf_contracts.o
llvm-readobj --file-header --sections --symbols /workspace/scratch/e9123e96c05b/campaign/wave04-cf/cf_contracts.o
llvm-nm --format=posix --extern-only --no-sort /workspace/scratch/e9123e96c05b/campaign/wave04-cf/cf_contracts.o
python3 tools/compatibility/guest.py --probe corefoundation \
  --build-dir /workspace/scratch/e9123e96c05b/campaign/wave04-cf-runner --link
```

The direct compiler command was executed with the source's absolute path and
captured by a temporary stdlib orchestration script. Exact argument arrays,
return codes, hashes and parsed metadata are in `wave04-cf/compile-report.json`.
The staged runner's exact command is in `wave04-cf-runner/report.json`.

## 8. Tests passed

Both the direct compile and the staged runner's compile stage passed with
`-Wall -Wextra -Werror`. No compiler warnings were emitted. The actual output is
`MH_OBJECT`, 64-bit little-endian, x86_64 subtype 3. LLVM reports the same format
and all 78 external symbol names agree with the bounded parser. Whitespace
review of the two new source/documentation files found no trailing whitespace.
These are build/metadata checks only; zero guest behavioral checks have run.

## 9. Tests failed

No compiler or metadata validation failed. The staged `--link` command returned
exit 2 with `status: blocked`, which is an unavailable prerequisite, not an API
test failure. Its compile stage remains explicitly passed.

## 10. Tests not executed

Framework linking, signing, guest startup and all Core Foundation behavioral
assertions were not executed. `guest_execution` is `not_performed` and
`behavior_validated` is false. No hardware, application or Apple system binary
was tested.

## 11. Regressions introduced/resolved

No production behavior was changed and no existing test was weakened. This wave
establishes executable test specifications, not a verified Core Foundation bug
or a fix. Root independently fixes the Wave 03 guest-runner review findings;
those changes are outside this agent's files.

## 12. Remaining limitations

The probe is finite: it does not cover exhaustive Unicode normalization,
graphemes, invalid UTF-16 policies, historical calendars, DST, leap seconds,
locale formatting, toll-free bridging, allocator failure injection or all
collection/serialization methods. Callback tests do not prescribe hash/equality
invocation counts. The compiler/parser still classify unresolved references as
metadata; their presence is not semantic evidence.

## 13. Dependencies blocking further progress

The default guest root `/usr/local/libexec/darling` is not a directory. A real
installed libSystem and CoreFoundation framework, their transitive runtime
dependencies, signing tool and coordinated guest launcher are needed for link
and execution. Source headers and the Darwin cross-toolchain are sufficient for
the completed object compile and insufficient for guest validation.

## 14. Next-wave assignments

Root can integrate this probe with the other Foundation contracts, retain its
compiled-only evidence state, and reuse the same source once a real guest is
available. Continue independent AppKit/media/framework work meanwhile. Any later
CF defect should be reduced to the relevant public contract and fixed in its
existing lower-layer implementation.

## 15. How to continue

Review and commit the two assigned files together with root's manifest entry.
Keep generated objects, metadata and logs outside the checkout. When the guest
is ready, follow the already-read Darling guest-testing guide, use the runner's
explicit `--run`, and retain full output and the final contract summary. Report
actual failed assertions without replacing CF APIs with test-specific logic.

Evidence:

- `/workspace/scratch/e9123e96c05b/campaign/wave04-cf/compile-report.json`
- `/workspace/scratch/e9123e96c05b/campaign/wave04-cf/compile.log`
- `/workspace/scratch/e9123e96c05b/campaign/wave04-cf/cf_contracts.readobj.txt`
- `/workspace/scratch/e9123e96c05b/campaign/wave04-cf/cf_contracts.nm.txt`
- `/workspace/scratch/e9123e96c05b/campaign/wave04-cf-runner/report.json`
- `/workspace/scratch/e9123e96c05b/campaign/wave04-cf-runner/compile-0.log`
- `/workspace/scratch/e9123e96c05b/campaign/wave04-cf-runner-cli.json`
