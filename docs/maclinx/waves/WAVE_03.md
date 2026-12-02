# Wave 03 — Compiled runtime contracts and a Linux build boundary

Work packages 21–30 consume Wave 02's metadata, event and measurement tools.

## 1. Investigation

Reviewed the actual loader helpers, source SDK, compiler/linker availability,
Objective-C runtime declarations, pthread/dispatch interfaces and Mach IPC.
The source SDK is a symlink tree into pinned public dependencies; it is not an
installed guest runtime and does not supply all link libraries.

## 2. Findings

The fork's relative submodule URLs resolved against the fork owner and failed.
Explicit upstream URLs restore access without changing gitlink pins. A second
build defect required all guest SDK headers even when `DARLING_BUILD_MACHO=OFF`.
The native-only loader does not need WebKit or other guest framework headers.

## 3. Implemented

- SDK-free original Mach-O executable and dylib fixtures, plus a TLS object.
- Independent LLVM-versus-diagnostics metadata checks, including weak imports,
  constructor sections, install names and `@rpath` dependencies.
- Original Objective-C class/category/protocol, ownership, exception and pthread
  contracts; original dispatch and Mach port/message contracts.
- A staged guest builder and read-only prerequisite reporting.
- A separate fast Linux CMake project compiling actual inherited implementation
  files, and optional audio/numerical/graphics ASan/UBSan instrumentation.
- Corrected the native-only SDK validation boundary in the top-level build.

## 4. Files

`CMakeLists.txt`, `.gitmodules`, `tests/maclinx/CMakeLists.txt`,
`tests/maclinx/runtime/`, `tools/compatibility/build_macho_fixtures.py`,
`guest.py`, `guest-probes.json`, `preflight.py`, and their tests/documentation.

## 5. Public references

The repository's public headers and documented Apple Objective-C, pthread,
dispatch and Mach interfaces supply the contracts. LLVM tools independently
inspect the original outputs. Detailed citations and commands are in the
runtime fixture READMEs and Wave 03 evidence notes. The Darling guest-testing
guide informs source-SDK, installed-library, signing and timeout handling.

## 6. Decisions

Keep inherited runtime implementations. Compile Darwin TLS honestly and retain
its unresolved `__tlv_bootstrap` dependency; do not invent a bootstrap function
to force a successful link. A source SDK is never substituted for an installed
runtime. Guest execution requires an installed guest and explicit `--run`.

## 7. Commands

```sh
cmake -S tests/maclinx -B /tmp/maclinx-contracts -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/maclinx-contracts -j4
ctest --test-dir /tmp/maclinx-contracts --output-on-failure
python3 tools/compatibility/build_macho_fixtures.py --help
python3 tools/compatibility/guest.py --probe runtime-objc --build-dir /tmp/maclinx-objc
python3 tools/compatibility/guest.py --probe runtime-mach --build-dir /tmp/maclinx-mach --link
```

The native loader was configured using Clang 19.1.7, CMake 3.31.10,
`DARLING_ARCHS=x86_64`, `COMPONENTS=core`, `ENABLE_METAL=OFF`, and
`DARLING_BUILD_MACHO=OFF`, with host development dependencies available. Then
`cmake --build <build> --target mldr -j4` completed successfully.

## 8. Passing evidence

All 18 initial CTest entries passed on Linux, including actual loader helpers,
audio ring buffer, mixer, device/listener registries, vDSP and graphics pacing.
The sanitizer variant also passed all 18; its instrumented subset covers audio,
numerical and pacing code, not virtual-memory loader tests. LeakSanitizer was
disabled because the execution environment prohibits its ptrace-based leak
check. ASan and UBSan remained enabled. These are host tests.

The compiled fixture build produced four objects, two dylibs and one executable;
25 command stages and 33 metadata assertions passed. All three framework/runtime
probes compiled to x86-64 Mach-O objects with warnings treated as errors. The
native `mldr` executable compiled and linked through the top-level project.

## 9. Failures

The initial Objective-C object compile failed on an unavailable
`CoreFoundation/CFAvailability.h`. Fetching the existing nested CoreFoundation
gitlink at its exact pin resolved it. Initial native-only configure failed on
unrelated SDK headers; the corrected guard resolved that configuration failure.

## 10. Not executed

No guest probe was executed. The installed guest `usr/lib/libSystem.B.dylib`
does not exist, so framework linking and guest execution remain blocked. The
SDK-free executable is a link/metadata fixture, not proof of constructor or
symbol-binding behavior at runtime. No physical audio/display/GPU was tested.

## 11. Regression control

No inherited test was removed or relaxed. The new host CMake project keeps
assertions enabled even in Release. Initial include-path and endianness build
issues in the new isolated test project were corrected before recording passes.
The full guest build still validates all required SDK headers.

## 12. Limits

Finite contract probes do not establish full runtime compatibility, real-time
behavior, or absence of races. The host tests do not replace the full build.

## 13. Blocking dependencies

A complete configured and installed guest, its libraries and signing/launcher
tools are required for runtime evidence. Additional pinned source dependencies
are required for a full guest build. Toolchain installation in this campaign was
unprivileged and local; no system installation is assumed by the new scripts.

## 14. Next work

Wave 04 uses the working source-SDK compile path to construct Foundation and
CoreFoundation contracts for documents, Unicode, ownership, notifications,
operations and run loops. Preserve mature Foundation implementations unless an
independent test demonstrates a defect.

## 15. Execution instructions

Register new original probes in `guest-probes.json`; compile them with
`guest.py`, retain object/link/run distinctions, and capture precise missing
dependencies. Reuse public layers rather than duplicating functionality in the
reference application. Continue other independent work when execution is blocked.
