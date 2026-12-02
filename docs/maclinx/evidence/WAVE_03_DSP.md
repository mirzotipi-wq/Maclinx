# Wave 03: WP021–023 — compiler-generated Mach-O validation

## 1. Investigated

Consumed Wave 2's bounded parser and its explicit classic-symbol/modern-metadata distinction. Read the complete `darling-guest-testing` guide supplied by the integration owner and checked the installed clang, LLD, llvm-readobj and llvm-nm interfaces. Focused on original SDK-free x86_64 objects, synthetic libraries and an executable.

## 2. Discovered

The provisioned Linux toolchain is Debian clang/LLD/LLVM 19.1.7. It produces genuine Mach-O objects and links original dylibs and an executable without a macOS SDK when the inputs need no system interfaces. A C11 TLS object genuinely contains `__thread_data`, `__thread_bss` and `__thread_vars`, and imports `__tlv_bootstrap`; the latter needs a real Darwin TLS runtime. The normal linked outputs contain export tries and bind/rebase metadata that the Wave 2 parser deliberately does not decode. The parser correctly keeps those symbol reports incomplete.

## 3. Implemented

- Four original, header-free C inputs: a core dylib with data/function exports and a constructor; an optional data-export dylib; a constructor-bearing executable with strong and weak data imports; and a TLS object with initialized/zero-initialized variables and an access function.
- `build_macho_fixtures.py`, an opt-in Linux cross-build CLI/library that discovers or accepts explicit tool paths, records versions/commands/results, compiles all four objects, links the two dylibs and executable, inspects each image with the campaign parser, and compares public symbol/section metadata with independent LLVM tooling.
- A JSON report containing build stages, source/artifact hashes, artifact capability states, tool output, 33 checked metadata facts, and explicit guest/framework/TLS-link limitations. Missing tools are blocked with exit 2; a failed compiler/linker/metadata stage fails the report and stops later stages.
- Eleven tests that build real compiler outputs when tools are present, verify emitted constructors/TLS/imports/rpaths and the independent metadata comparison, and exercise missing-tool and failed-compiler reporting.

## 4. Files modified

Only the assigned repository locations were edited:

- `tests/maclinx/runtime/fixtures/core.c`
- `tests/maclinx/runtime/fixtures/optional.c`
- `tests/maclinx/runtime/fixtures/main.c`
- `tests/maclinx/runtime/fixtures/tls.c`
- `tests/maclinx/runtime/fixtures/README.md`
- `tools/compatibility/build_macho_fixtures.py`
- `tests/maclinx/runtime/test_compiled_macho.py`
- `tests/maclinx/runtime/__init__.py` (integration owner requested the package marker so ordinary discovery includes the tests)

No parser, production runtime, framework, CI, submodule, or unrelated source was modified. No commits were made. Generated binaries and reports are outside the checkout.

## 5. Public references and provenance

The fixtures and builder are independently written. Public references consulted:

- https://clang.llvm.org/docs/CommandGuide/clang.html
- https://clang.llvm.org/docs/ClangCommandLineReference.html
- https://lld.llvm.org/MachO/index.html
- https://llvm.org/docs/CommandGuide/llvm-readobj.html
- https://llvm.org/docs/CommandGuide/llvm-nm.html
- https://developer.apple.com/library/archive/documentation/DeveloperTools/Conceptual/DynamicLibraries/100-Articles/RunpathDependentLibraries.html
- Installed LLVM 19 tool `--help`/`--version` output, which fixes the actual supported command interface for this run.

No SDK, Apple framework/system binary, Logic Pro input, external implementation or fixture was copied or inspected. No restricted source or CoreCrypto source was read. Only metadata from the newly compiled originals was inspected; no instruction dumping/disassembly was used.

## 6. Architectural decisions

The executable imports original data symbols so it can link without fabricating a lazy-binding runtime. The linker uses `-undefined error` and `-Z`; no dynamic-lookup relaxation, `-U`, fake libSystem, fake `__tlv_bootstrap`, SDK or framework is supplied. The core library also exposes an original function for symbol-table validation, but calling external functions through a real runtime remains a later milestone.

The TLS object is deliberately not linked. It preserves the compiler's real bootstrap dependency rather than hiding the missing runtime. This yields separate, honest capability states: TLS compiles and has validated metadata; the synthetic dylibs/executable link and have validated metadata; none are guest-executed.

## 7. Commands executed

From the repository root:

```sh
. /workspace/scratch/e9123e96c05b/campaign/env.sh
clang-19 --version
ld64.lld --version
ld64.lld -help
llvm-readobj --help
llvm-nm --help
python3 tools/compatibility/build_macho_fixtures.py --output-dir /workspace/scratch/e9123e96c05b/campaign/wave03-macho
python3 -m unittest discover -s tests/maclinx/runtime -p test_compiled_macho.py -v
python3 -m unittest discover -s tests/maclinx -p 'test_*.py' -v
```

The exact compile/link/readobj/nm commands and tool output are retained in `campaign/wave03-macho/build-report.json`. Compilation targets `x86_64-apple-macosx10.13`, C11, `-ffreestanding -nostdinc -fno-builtin -fno-stack-protector -fno-common`, with warnings treated as errors. Linking specifies `-arch x86_64 -platform_version macos 10.13 10.13 -Z -undefined error -fatal_warnings`; the original dylibs have `@rpath` install names and the executable has `@executable_path/../Frameworks` as its rpath.

## 8. Tests passed

The standalone builder returned exit 0: **25 subprocess stages and 33 metadata checks passed**. It produced:

| Artifact | Bytes in observed run | Proven state |
|---|---:|---|
| `core.o` | 792 | Compiles; metadata checked |
| `optional.o` | 440 | Compiles; metadata checked |
| `main.o` | 896 | Compiles; metadata checked |
| `tls.o` | 1,000 | Compiles; TLS sections and unresolved bootstrap checked |
| `libMaclinxFixtureCore.dylib` | 8,464 | Links against original code; metadata checked |
| `libMaclinxFixtureOptional.dylib` | 8,288 | Links against original code; metadata checked |
| `maclinx-metadata-fixture` | 8,648 | Links against the two original libraries; metadata checked |

The **11 new Python tests passed** in approximately 0.66 seconds. They check actual compiler/linker outputs rather than byte fixtures alone. Parser and LLVM symbol/section names agree for all seven artifacts. LLVM independently exposes the optional import's `WeakRef` flag. The executable's dependency paths resolve within the explicit generated filesystem root.

After adding the discovery package marker, the full campaign discovery run passed **118 tests** in 1.508 seconds, including these 11 tests and the concurrently integrated preflight coverage.

## 9. Tests failed

None in the final targeted run. The missing-tool case intentionally returns blocked/exit 2. The noncompiler executable supplied as a compiler intentionally fails at compilation and prevents linking; that negative test passes because the failure remains visible.

## 10. Tests not executed

Guest execution, runtime constructor ordering, live weak-symbol binding, TLS isolation/destruction, actual framework linking, Mach IPC, Foundation/Objective-C startup, system-library linking and application compatibility were not exercised. The report explicitly records `guest_execution.status = not_performed`, `framework_linking.status = not_attempted`, and `tls_link.status = not_attempted`.

## 11. Regressions introduced/resolved

No production code changed, and no parser fix was required for the compiler-generated objects. All original tests retained their intended requirements. No debug probes, hidden success stubs or suppressed link failures were added.

A separate read-only review of the integration owner's `guest.py` found three issues and sent them to that owner: a zero-exit compiler can reuse stale arbitrary output or throw an unstructured missing-output error; the executable hash is captured before signing changes the bytes; and the libSystem prerequisite check follows guest absolute symlinks against the host root. The first issue was reproduced in temporary directories with `/bin/true` as the explicit compiler override: a fresh directory produced no JSON after FileNotFoundError, while a stale text file was incorrectly labeled a successfully compiled Mach-O object. These are guest-runner review findings, not evidence that a guest probe was run. Root owns their fixes.

## 12. Remaining limitations

- LLVM cross-checking covers image architecture, section names, external symbol names and weak-reference flags. Dependency/rpath commands are checked with the campaign parser and explicit-root resolver; llvm-readobj's selected interface does not provide a full independent dyld run-path simulation.
- The builder never executes generated code, even if a `darling` command later appears on PATH.
- TLS remains object-only until a real runtime supplies `__tlv_bootstrap`.
- The synthetic executable avoids system/library function calls. General system startup, lazy-binding helper behavior and external function calls need a built runtime.
- Modern export/bind/rebase encodings are retained as unsupported in parser results; linked images are not called complete symbol analyses.
- The real-tool test class reports an explicit skip if tools are unavailable. CI can require the standalone builder, whose missing-tool result is nonzero, to prevent such a skip from becoming a false cross-build success.

## 13. Dependencies blocking further progress

A working Maclinx/Darling loader/runtime installation is required for guest execution. Real libSystem/TLS/binding services are required before extending the linked fixture to those interfaces. Existing framework tests additionally need generated SDK headers and linked framework builds; this SDK-free fixture does not establish that those prerequisites are ready.

## 14. Next-wave assignments

Integrate the builder/tests into Linux validation as appropriate, then reuse its exact artifacts and metadata evidence when the runtime becomes available. Continue Foundation/media work independently rather than waiting for full runtime execution. Preserve the distinction between host test behavior, Mach-O compilation/linking, guest runtime execution and framework contracts.

## 15. How to continue

The integration owner should review and commit the eight source/documentation files. Keep binary outputs untracked. When guest runtime testing becomes possible, follow `darling-guest-testing` for one-owner execution, `timeout -s KILL`, `</dev/null`, captured output and cleanup. Run the original executable with both optional-library-present and optional-library-absent cases, then add proper linked TLS tests using the real runtime. Never promote metadata/link states to guest-validated states without those results.

Evidence locations:

- `/workspace/scratch/e9123e96c05b/campaign/wave03-macho/build-report.json`
- `/workspace/scratch/e9123e96c05b/campaign/wave03-macho/metadata/*.readobj.txt`
- `/workspace/scratch/e9123e96c05b/campaign/wave03-macho/metadata/*.nm.txt`
- `/workspace/scratch/e9123e96c05b/campaign/wave03-macho-cli.json`
