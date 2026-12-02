# Objective-C runtime contracts

`objc_contracts.m` is an original, standalone guest program. It exercises the
repository's public Objective-C runtime, Foundation, and pthread APIs through an
x86-64 Mach-O executable. It uses manual reference counting deliberately. It
contains no application-specific inputs or production instrumentation.

## Core-only runtime probe

`objc_core_contracts.m` is a separate original fixture for a core installation.
It imports only public Objective-C runtime and C system headers, creates its
own root class and subclass, and requires `-lobjc -lSystem` with no frameworks.
It checks selector identity, dynamic registration and duplicate rejection,
superclass and metaclass identity, typed message dispatch, class initialization
order, inherited method replacement, subclass overrides, protocol construction
and adoption, and instance allocation/disposal. The fixture provides its own
`+initialize` implementation and observes its calls; it does not require
`NSObject`, Foundation ownership, exceptions, a display, or device access.

```sh
python3 tools/compatibility/guest.py --probe runtime-objc-core --build-dir /tmp/maclinx-objc-core
```

This command only compiles a Mach-O object. Linking and running require the
installed guest and the builder's matching runtime identity, as documented by
`python3 tools/compatibility/guest.py --help`. The ten-second alarm fails a
stalled probe; the guest launcher must also retain its external timeout.

The identity covers the selected runtime libraries and startup executables,
including guest `/sbin/launchd`, `/bin/launchctl`, `/usr/libexec/shellspawn`, and
`/usr/libexec/darling-prefsd`. Their bytes, owner, permissions and resolved paths
must match the recorded installation. Missing files or an older identity that
omits these startup executables are rejected; regenerate the identity after an
owned installation. This is local selected-file integrity evidence, not
authenticated build provenance or proof of which files a container loaded.

A passing execution must exit zero and emit one complete JSON summary with
`schema_version: 1`, `probe: "objc_core_contracts"`, `status: "PASS"`, a positive
integer `checks`, and integer `failures: 0`. A compile report is not that
runtime summary. Registered protocols remain until process exit because the
public API provides no protocol disposal function; instances are disposed
before their class pairs.

The core fixture was written from Apple's public contracts for
[class allocation](https://developer.apple.com/documentation/objectivec/objc_allocateclasspair(_:_:_:)),
[method addition](https://developer.apple.com/documentation/objectivec/class_addmethod(_:_:_:_:)),
[method replacement](https://developer.apple.com/documentation/objectivec/class_replacemethod(_:_:_:_:)),
[typed message dispatch](https://developer.apple.com/documentation/uikit/managing-functions-and-function-pointers),
[class initialization](https://developer.apple.com/documentation/objectivec/nsobject-swift.class/initialize()),
[protocol construction](https://developer.apple.com/documentation/objectivec/objc_allocateprotocol(_:)),
[protocol adoption](https://developer.apple.com/documentation/objectivec/class_addprotocol(_:_:)),
[instance disposal](https://developer.apple.com/documentation/objectivec/object_dispose),
and [class disposal](https://developer.apple.com/documentation/objectivec/objc_disposeclasspair(_:)).
Only public documentation and source SDK public declarations informed it;
no external implementation or restricted source was used.

## Coverage

| Area | Observable assertions |
| --- | --- |
| Image registration | The original class is found by name, and an unused class name returns `Nil`. |
| Dynamic registration | Allocate/register a subclass, add an override using the declared method's type encoding, instantiate it, dispatch the override, and reject a duplicate name. |
| Categories | Both public runtime introspection and `respondsToSelector:` find a category method; direct and inherited dispatch return the original fixture's value. |
| Protocols | Find the original protocol by name; check adoption through both `class_conformsToProtocol` and `conformsToProtocol:`; reject adoption by an unrelated class. |
| Missing selectors | Public runtime lookup and object introspection both reject a selector the fixture does not implement. No undefined message is sent. |
| Autorelease ownership | Draining an inner pool releases its object while preserving an outer-pool object and an explicitly retained object; all three are destroyed exactly once after their respective final releases. No `retainCount` assumption is used. |
| Exceptions | Raise a named `NSException`, preserve its identity/name/reason, rethrow it, check catch/finally ordering, and check `@finally` on a normal path. |
| Threads and TLS | Start two joinable pthreads, publish readiness under a mutex/condition variable, release both only after both TLS values are installed, check initial null and isolated per-thread values, count protected increments, check join results and TLS destructors, preserve the main thread's value, then clear/delete the key. |

The pthread workers use only C/pthread operations, so they do not create Cocoa
objects requiring worker autorelease pools. Their IDs in event records are
fixture-local logical IDs, not kernel thread IDs. The exit record is emitted by
the joining thread after `pthread_join` succeeds. It therefore describes an
observed termination, rather than a worker's intention to return.

This finite probe does not establish broad runtime completeness, absence of
races, fairness, scheduler latency, throughput, or real-time performance.

## Compile, link, and run

The campaign guest builder keeps the stages separate:

```sh
python3 tools/compatibility/guest.py --probe runtime-objc --build-dir /tmp/maclinx-objc
```

The default is object compilation only. Once a compatible Maclinx installation
is available, request linking and guest execution explicitly:

```sh
python3 tools/compatibility/guest.py --probe runtime-objc --build-dir /tmp/maclinx-objc \
  --guest-root /usr/local/libexec/darling --link --run
```

For a direct object-only build, run from the repository root with Clang on
`PATH`:

```sh
mkdir -p /tmp/maclinx-objc
clang -target x86_64-apple-macos10.15 \
  -isysroot "$PWD/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk" \
  -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 \
  -fblocks -fobjc-exceptions -fno-objc-arc -std=gnu11 \
  -Wall -Wextra -Werror -c tests/maclinx/runtime/objc_contracts.m \
  -o /tmp/maclinx-objc/objc_contracts.o
```

Use the source-tree SDK, including the exact pinned header submodules. The
`build/Developer` copy is not a substitute. A missing header is a blocked build;
do not add guessed declarations or import Linux framework substitutes to make
the command pass. The x86-64 UNIX conformance define must not be reused for an
i386 build.

Linking requires a Darwin-compatible linker and installed guest Foundation,
Objective-C runtime, and system libraries. The linker must see the installed
guest tree as an additional sysroot, because the source SDK does not provide
every link stub. Link with `-framework Foundation -lobjc`; preserve the Objective-C
exception and manual ownership compile flags. Use the guest builder for linker
selection, stage reporting, and signing requirements.

Run a linked executable only through the Maclinx/Darling guest. A direct
equivalent command is:

```sh
timeout -s KILL 120 darling shell \
  /Volumes/SystemRoot/tmp/maclinx-objc/runtime-objc \
  </dev/null > /tmp/maclinx-objc/guest.log 2>&1
```

Record the actual exit status and inspect the complete log. Never pipe the
`darling shell` process into a log filter. Coordinate installation/restarts and
guest execution with other users of that guest. If the wrapper times out,
follow the guest-testing cleanup procedure for that run before another run.
Do not execute an ELF/native rewrite as evidence of guest behavior.

The condition waits have ten-second deadlines. Those deadlines and the external
wrapper timeout bound a stalled test; they do not prove a deadlock. The
condition timeout emits a `MACLINX_EVENT` timeout record and exits unsuccessfully.
An externally killed process may have only partial output.

## Output and interpretation

Each assertion prints `PASS <contract>` or `FAIL <contract>`. A normal completion
prints `PASS runtime-objc assertions=<n> failures=0` or a corresponding failure
summary. Any failed assertion or synchronization operation makes the process
exit nonzero. A crash, timeout, missing final summary, or incomplete capture
cannot be treated as a passing test.

Selected observations additionally use the version 1 offline event format:

```text
MACLINX_EVENT {"version":1,"event":"objc_class","name":"MXRuntimeProbe","registered":true}
MACLINX_EVENT {"version":1,"event":"objc_selector","class":"MXRuntimeProbe","selector":"categoryMarker","available":true}
MACLINX_EVENT {"version":1,"event":"thread_start","thread_id":1,"name":"objc-contract-worker"}
MACLINX_EVENT {"version":1,"event":"thread_exit","thread_id":1,"name":"objc-contract-worker"}
```

These lines illustrate the schema, not recorded guest results. Use
`tools/compatibility/diagnostics/events.py` through the compatibility CLI to
analyze an actual captured log. Class or selector presence alone is weaker than
the adjacent dispatch/lifetime assertions. The event parser deliberately leaves
behavioral validation unassessed. Establish a behavioral result from the
process status, complete assertion summary, build identity, and guest context.

Keep baseline and changed-build logs and commands separately. Absence of a
previous log event is not proof that the underlying failure was fixed.

## Public contracts and provenance

The fixture and constants were independently written for Maclinx. No external
implementation, application binary, proprietary test input, or restricted Apple
source was used. The source-tree public SDK headers supply the declarations;
the following public documentation supplies the expected behavior:

- [Objective-C Runtime](https://developer.apple.com/documentation/objectivec/objective-c-runtime), including class lookup, method lookup/addition, protocol lookup, and dynamic class registration.
- [class_conformsToProtocol](https://developer.apple.com/documentation/objectivec/class_conformstoprotocol(_:_:)), for class/protocol adoption.
- [Customizing Existing Classes](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/ProgrammingWithObjectiveC/CustomizingExistingClasses/CustomizingExistingClasses.html), for category methods being available to a class and its subclasses.
- [NSAutoreleasePool](https://developer.apple.com/documentation/foundation/nsautoreleasepool) and [Using Autorelease Pool Blocks](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/MemoryMgmt/Articles/mmAutoreleasePools.html), for deferred releases and nesting.
- [Handling Exceptions](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/Exceptions/Tasks/HandlingExceptions.html), for catching, rethrowing, and `@finally` behavior.
- Apple's public manuals for [pthread_key_create](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man3/pthread_key_create.3.html), [pthread_getspecific](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man3/pthread_getspecific.3.html), [pthread_setspecific](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man3/pthread_setspecific.3.html), and [pthread_key_delete](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man3/pthread_key_delete.3.html), for per-thread values and destructor behavior.
- Apple's public manuals for [pthread_cond_timedwait](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man3/pthread_cond_timedwait.3.html) and [pthread_join](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man3/pthread_join.3.html), for synchronization, timeout results, and termination.
