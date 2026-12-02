# Wave 03 — Runtime contracts and preflight (WP027–029)

## 1. What was investigated

Read root AGENTS.md and the complete darling-guest-testing guide saved by root. No nested instructions were found in the owned tests/tools paths. Inspected the source SDK layout, existing guest compiler runner, Linux toolchain, selected installed guest-root paths and Git submodule metadata. Reviewed public Mach, dispatch, pthread, Git and pkg-config contracts. No restricted implementation source or application materials were used.

## 2. What was discovered

Clang 19.1.7 can compile both new probes to Mach-O objects using the repository's source SDK and strict warnings. Installed guest libraries remain absent at the assumed default `/usr/local/libexec/darling`. Source headers and source submodule initialization therefore cannot establish guest linkage or execution.

The real preflight recorded 158 top-level gitlinks: 24 initialized at their index pins and 134 uninitialized. All twelve selected runtime source prerequisites were initialized at their pins. Optional source inventory includes metadata only; missing components are not instructions to initialize restricted or optional repositories.

## 3. What was implemented

**WP027 — Mach:** An original own-process port/message probe covers receive-right allocation, make-send, three bounded inline FIFO payload round trips, COPY_SEND user-reference preservation, zero-timeout receive on an empty port, receive-right removal and dead-name conversion, dead-name deallocation, and independent receive-right destruction. Receive buffers reserve maximum public trailer storage. All message waits are bounded, and a 30-second process watchdog provides an independent hang limit.

**WP028 — Dispatch/TLS:** An original C callback probe covers empty/nonempty/reused groups; semaphore consumption, timeout and signal; serial queue FIFO/context values; private concurrent queue barrier order; two pthread-specific values with main-thread isolation and exit destructors; and queue retention by pending work, followed by finalizer delivery. It does not assume dispatch work uses a fixed thread or that concurrency implies simultaneous execution. Waits have three-second deadlines; pthread_join is bounded by the 30-second watchdog. Semaphores are restored before disposal.

Each probe emits one JSON PASS/FAIL summary. A contract failure exits 1; the watchdog emits FAIL and exits 124. Exit 0 is reserved for all checks completing.

**WP029 — Preflight:** `collect_preflight(repo_root, *, guest_root=None, search_path=None, command_timeout=5.0, tool_names=DEFAULT_TOOLS, required_submodules=RUNTIME_SUBMODULES, pkg_modules=PKG_MODULES)` returns schema-version-1 `runtime_preflight` JSON. It reports Linux/architecture, selected executable paths, source SDK header presence, selected guest-root files, exact top-level index/HEAD pins, and selected audio/display pkg-config metadata. Required checks determine PASS/BLOCKED; optional unavailable entries remain explicit. The default guest root is labeled `assumed_default`, and callers can supply it explicitly. Guest symlinks use the existing rooted resolver, never the host root. External command timeout/failure is BLOCKED. Tool output and environment contents are not disclosed.

Standalone preflight exits 0 for selected checks passing, 1 for BLOCKED, 2 for invalid input/reporting errors. It does not initialize, build, install or launch anything.

## 4. Which files were modified

- `tests/maclinx/runtime/mach_ipc.c`
- `tests/maclinx/runtime/dispatch_contracts.c`
- `tools/compatibility/preflight.py`
- `tests/maclinx/test_preflight.py`

No framework edits, CMake edits, commits or pushes were performed by this worker. Test-only temporary Git fixture repositories contain original local commits and are removed after each test; the project repository was not committed.

## 5. Public references used

All implementation and test structure is original. References establish contracts, not implementation templates.

- Mach public API surface: https://developer.apple.com/documentation/kernel/mach
- Mach port rights/messages/reference counts/timeouts: https://www.gnu.org/software/hurd/gnumach-doc/mach.pdf
- Serial FIFO and pending-work ownership: https://developer.apple.com/documentation/dispatch/dispatch_queue_create
- Group completion/timeouts: https://developer.apple.com/documentation/dispatch/dispatch_group_wait
- Semaphore count/timeouts: https://developer.apple.com/documentation/dispatch/dispatch_semaphore_wait
- Concurrent barriers: https://developer.apple.com/documentation/dispatch/dispatch_barrier_async_f
- Queue-specific context: https://developer.apple.com/documentation/dispatch/dispatch_queue_set_specific
- Finalizer lifetime/context: https://developer.apple.com/documentation/dispatch/dispatch_set_finalizer_f
- pthread-specific values/destructors: https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man3/pthread_key_create.3.html
- Git stage/index metadata: https://git-scm.com/docs/git-ls-files
- pkg-config development metadata: https://www.freedesktop.org/wiki/Software/pkg-config/

## 6. Architectural decisions

Keep probes as original guest programs calling public lower-level APIs. Keep prerequisite detection outside production runtime paths. Reuse `diagnostics.macho.resolve_dependency` for guest-root path semantics. Do not treat file presence, source pins, pkg-config metadata or cross-compilation as runtime validation. No arbitrary timing-performance pass threshold was introduced; deadlines detect incomplete tests only.

## 7. Commands executed

Commands run from the repository, with `/workspace/scratch/e9123e96c05b/campaign/env.sh` sourced before compiler/preflight/guest-runner commands:

```sh
clang --version
clang -target x86_64-apple-macos10.15 -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -isysroot Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk -std=c11 -Wall -Wextra -Werror -c tests/maclinx/runtime/mach_ipc.c -o /workspace/scratch/e9123e96c05b/campaign/runtime/mach_ipc.o
clang -target x86_64-apple-macos10.15 -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -isysroot Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk -std=c11 -Wall -Wextra -Werror -c tests/maclinx/runtime/dispatch_contracts.c -o /workspace/scratch/e9123e96c05b/campaign/runtime/dispatch_contracts.o
python3 -m unittest discover -s tests/maclinx -p 'test_preflight.py' -v
python3 tools/compatibility/preflight.py --output /workspace/scratch/e9123e96c05b/campaign/wave03-preflight.json
python3 tools/compatibility/guest.py --probe runtime-mach --build-dir /workspace/scratch/e9123e96c05b/campaign/wave03-mach --link
python3 tools/compatibility/guest.py --probe runtime-dispatch --build-dir /workspace/scratch/e9123e96c05b/campaign/wave03-dispatch --link
git diff --check -- tests/maclinx/runtime/mach_ipc.c tests/maclinx/runtime/dispatch_contracts.c tools/compatibility/preflight.py tests/maclinx/test_preflight.py
```

## 8. Tests passed

Nine focused preflight tests passed, exit 0, final reported runtime 0.584 seconds. They cover available prerequisites without runtime claims, missing/nonexecutable tools, source/installed path separation, absolute guest symlinks, default-root labeling, optional versus required package failures, real temporary Git pin/missing/mismatch states, rejection of inherited parent-repository metadata, bounded tool failure without output disclosure, unsupported hosts, and invalid parameters.

Both standalone strict C11 Mach-O object compilations passed. Both probes also compiled successfully through root's shared guest runner, which recorded commands, source/object hashes and compile logs. `git diff --check` passed. These are compilation results, not executed contract-test passes.

## 9. Tests failed

No focused host unit test failed. No guest behavioral test ran, so there is no guest PASS/FAIL observation. Preflight's BLOCKED exit is an expected availability result, not a test assertion failure.

## 10. Tests that could not be executed / environment

Both shared-runner link requests stopped at their prerequisite guard: `ld64.lld` exists, but `/usr/local/libexec/darling/usr/lib/libSystem.B.dylib` does not. The linker was not invoked against fabricated stubs. Shared reports record `behavior_validated=false` and `guest_execution=not_performed`; CLI exit 2.

Actual preflight status: BLOCKED, exit 1. Required blockers at capture time: `darling` executable; installed dyld, libSystem.B, libdispatch and libsystem_pthread; pkg-config metadata for libpulse, libavcodec, libavformat, libavutil, libswresample, libswscale, x11, xext, xrandr, xcursor, xfixes, cairo, fontconfig and freetype2. dbus-1 metadata was found. Optional PipeWire/Wayland metadata availability is included in the JSON.

Reports: `campaign/wave03-preflight.json`, `campaign/wave03-mach/report.json`, `campaign/wave03-dispatch/report.json`.

## 11. Regressions introduced and resolved

No production runtime was changed. Focused review preserved semaphore balance before disposal and made preflight reject a nested path that could otherwise borrow its parent repository's Git metadata. Root owns full-suite integration; this worker did not rerun optional unrelated framework tests.

## 12. Remaining limitations

No linked guest executable, actual Mach IPC, dispatch runtime, TLS runtime, device I/O or performance qualification has been observed. The source probes cover selected contracts, not exhaustive IPC descriptors, cross-process transport or dispatch APIs. Preflight inventories top-level gitlink/index/HEAD metadata only; it does not inspect dirty files, nested submodules, tool versions, Mach-O symbols or server connectivity. Selected development metadata does not establish a complete build dependency set.

## 13. Dependencies and useful existing tests

Python standard library plus existing rooted Mach-O path resolution; Git for real metadata fixtures. Guest objects need source SDK headers and Clang's Darwin target. Linking/execution need installed guest libraries and the shared runner's linker/signer/launcher prerequisites. No new third-party source or dependency was introduced.

## 14. Recommended next-wave assignments

Root can integrate the reusable preflight API into the shared CLI and CI report lane. Preserve object-compilation evidence while reporting link/guest execution blocked. Continue production-layer work using existing host contract tests where a guest runtime is unavailable.

## 15. How the next wave should perform those tasks

Use the shared guest manifest/runner to reproduce compile/link/run stages independently. Once a real installed guest exists, rerun both probes with the documented outer kill timeout and closed stdin, and retain logs plus the JSON summaries. Diagnose any failing public contract at its actual lower layer. Do not satisfy availability checks with placeholder binaries or reinterpret source-fixture tests as guest runtime success.
