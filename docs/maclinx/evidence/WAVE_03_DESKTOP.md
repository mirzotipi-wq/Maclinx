# Wave 03 — WP024–026: original Objective-C/runtime contracts

## 1. Investigated

Read the repository `AGENTS.md` and the coordinator's complete
`campaign/darling-guest-testing.md`. No nested instructions apply to
`tests/maclinx/runtime/`. Inspected the public SDK declaration paths for
Foundation's NSObject, NSAutoreleasePool, NSException and NSString;
`objc/runtime.h`; and pthread/time/errno. Consulted the official public
contract documentation linked in the probe README.

## 2. Discovered

The public source-tree SDK can compile this original Objective-C program once
the pinned CoreFoundation header dependency is present. The first compile
failed at `Foundation/NSObjCRuntime.h:191` importing
`CoreFoundation/CFAvailability.h`. Its symlink resolves to
`src/external/corefoundation/submodules/swift-corelibs-foundation/CoreFoundation/Base.subproj/CFAvailability.h`.
The coordinator fetched the exact nested pin
`bec43f6507ca3f8373b51e97b1cfb80b58ce8845`, after which the same public SDK
compile succeeded. No header workaround, invented declaration, or native
substitute was used.

## 3. Implemented

One original standalone guest probe covers:

- Static image class registration, negative class/selector lookup, dynamic
  subclass registration, method installation/dispatch, instance identity, and
  duplicate class-name rejection.
- Original category dispatch through the class and its dynamic subclass;
  presence checked using both public runtime introspection and NSObject.
- Original protocol registration and adoption through both public runtime and
  NSObject methods, plus a negative unrelated-class check.
- Nested autorelease-pool ownership, explicitly retained survival, and exactly
  one destruction for each tracked object. No assumptions about retainCount.
- NSException identity/name/reason, rethrow, catch/finally ordering, and finally
  on a nonthrowing path.
- Two concurrent pthreads with a mutex/condition rendezvous, isolated TLS,
  protected increments, join result identity, TLS destructor counts, main-thread
  value preservation and explicit clear/key deletion.

Every assertion prints PASS/FAIL, and any failure makes the process exit
unsuccessfully. Selected class/selector observations emit version 1
MACLINX_EVENT JSON. Workers emit start records; the joining thread emits exit
records only after successful joins. Ten-second condition deadlines emit
possible-hang timeout evidence, never a deadlock conclusion. The external
guest wrapper must still use a hard timeout because mutex operations and
other runtime calls may themselves stop progressing.

## 4. Files modified

- `tests/maclinx/runtime/objc_contracts.m`
- `tests/maclinx/runtime/README.md`

These are the only repository files changed by this assignment. The coordinator
owns the generic guest builder and its manifest. No framework/runtime
implementation, dependency, or production logging path was edited.

## 5. Public references and provenance

The README links Apple's official Objective-C Runtime reference,
class_conformsToProtocol reference, Customizing Existing Classes guide,
NSAutoreleasePool documentation, Using Autorelease Pool Blocks, Handling
Exceptions, and the public pthread manuals for key creation/get/set/delete,
condition timed waits, and join. The relevant pages were retrieved and read in
this wave. Their documented behaviors informed the original assertions; no
example code or implementation was copied. All class names, selectors, values,
control flow, and fixtures are newly written synthetic test material. No
proprietary application, restricted Apple source, binary disassembly, or private
API declaration was used.

## 6. Decisions

Use x86-64 Mach-O and manual reference counting, with an explicit ARC compile
guard. Keep public object-level calls alongside lower-level runtime inspection
to expose inter-layer disagreement. Use the existing public method encoding
when installing a dynamic override rather than hard-coding an ABI encoding.
Pthread workers perform only C/pthread operations, so they do not require worker
Cocoa autorelease pools. All worker state remains alive until successful joins;
tracked-object counters have static storage so delayed erroneous deallocation
cannot reference an expired stack frame. Tests remain independent of proprietary
applications and make no performance claim.

## 7. Commands

From `/workspace/scratch/e9123e96c05b/Maclinx`:

```sh
source /workspace/scratch/e9123e96c05b/campaign/env.sh
clang --version
clang -target x86_64-apple-macos10.15 \
  -isysroot "$PWD/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk" \
  -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 \
  -fblocks -fobjc-exceptions -fno-objc-arc -std=gnu11 \
  -Wall -Wextra -Werror -c tests/maclinx/runtime/objc_contracts.m \
  -o /workspace/scratch/e9123e96c05b/campaign/wave03-runtime/objc_contracts.o
llvm-readobj --file-headers --sections \
  /workspace/scratch/e9123e96c05b/campaign/wave03-runtime/objc_contracts.o
llvm-nm -u /workspace/scratch/e9123e96c05b/campaign/wave03-runtime/objc_contracts.o
clang -target x86_64-apple-macos10.15 \
  -isysroot "$PWD/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk" \
  -fuse-ld=lld /workspace/scratch/e9123e96c05b/campaign/wave03-runtime/objc_contracts.o \
  -framework Foundation -lobjc \
  -o /workspace/scratch/e9123e96c05b/campaign/wave03-runtime/objc_contracts
git diff --check
```

## 8. Tests passed

Clang **19.1.7**, target **x86_64-apple-macos10.15**, successfully compiled the
final program with `-Wall -Wextra -Werror`. `llvm-readobj` independently reports
Mach-O 64-bit x86-64, `FileType: Relocatable`. It contains Objective-C class,
category and protocol metadata plus exception tables. Whitespace checks pass.
This is source/ABI-object evidence, not behavioral validation.

Evidence directory: `campaign/wave03-runtime/`:

- `compile-initial.log`: missing CFAvailability header before exact dependency fetch.
- `compile-after-corefoundation.log`: first successful compilation, empty diagnostics.
- `compile-final.log`: final source compilation, empty diagnostics.
- `object-metadata.txt`, `object-imports.txt`: final object's metadata/imports.
- `link-with-source-sdk.log`: real link failure against the header-only SDK.

Final source SHA-256:
`641df81d7335e86033acbc2e7938771eefeaf24310dbab8f443e3d2ebed6f5d0`.
Final object SHA-256:
`f3106de50a6451402114139f26c26bfe771bf9ee1b86cfa10cb91d9ffe418d22`.

## 9. Tests failed

The actual `ld64.lld` invocation exits 1 with:

```text
ld64.lld: error: framework not found for -framework Foundation
ld64.lld: error: library not found for -lobjc
ld64.lld: error: library not found for -lSystem
```

Further unresolved-symbol diagnostics follow from those missing link inputs.
This is a missing installed-guest prerequisite, not evidence that any runtime
assertion failed. The earlier missing-header failure is resolved by the exact
submodule fetch.

## 10. Tests blocked

No installed guest Foundation/Objective-C/system library tree is available.
The `darling` launcher is absent from PATH, and the standard candidate roots
`/usr/local/libexec/darling`, `/usr/libexec/darling`, and
`/opt/darling/libexec/darling` are absent. No linked executable or guest run was
produced. Zero behavioral assertions have been executed in the guest. There is
no native ELF execution offered as substitute evidence.

## 11. Regressions

No production implementation was changed. The initial dependency blocker and
remaining link/runtime blockers were retained as evidence instead of weakening
the probe. No runtime before/after comparison can yet be claimed.

## 12. Risks and limits

This finite two-worker test is not a race detector, fairness test, stress test,
or timing qualification. Logical thread IDs are not kernel IDs. Presence events
are narrower than dispatch/lifetime assertions. A runtime crash, missing final
summary, or timeout is an incomplete/failed probe run, not a classified root
cause. Compiler-generated ABI imports are recorded as metadata; the source
does not call private symbols.

## 13. Blockers

Build and install guest Foundation, objc4, libSystem and their prerequisites,
plus an operational launcher/guest namespace. The generic builder must keep
compile, link, signing, and runtime outcomes separate; metadata compilation
must not promote capability status to behavior-validated.

## 14. Next tasks

The coordinator registers `runtime-objc` in `tools/compatibility/guest.py` with
the Objective-C exception, blocks, and manual ownership flags, and the required
Foundation/objc link inputs. Once the guest prerequisite exists, capture a
baseline complete run using the documented hard timeout and stdin redirection,
then repeat on the changed build before considering any runtime fix validated.

## 15. Handoff

Original probe and documentation are ready. Current strongest evidence is a
clean real Mach-O object compile. Linking is blocked by absent guest libraries;
guest execution is not performed. No commits or pushes made.
