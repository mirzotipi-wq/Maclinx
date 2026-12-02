# Wave 02: work packages 11–13 — Mach-O metadata diagnostics

## 1. Investigated

Consumed the wave-1 DSP/media findings and the campaign requirement to distinguish symbols from behavior. Inspected existing `tools/darling-tier1-stub-gen` and related stubs at the level of their diagnostic entry points: they already invoke LLVM metadata tools for stub generation, but are not the bounded, JSON-oriented synthetic-input inspection API requested here. The new module does not replace those tools or generate framework stubs.

## 2. Discovered

Modern Mach-O imports/exports can live outside classic symbol tables. Public symbol visibility, undefined weak references, weak dylib load commands, common symbols, and private external symbols need distinct treatment. Universal-file offsets must be bounded to a selected slice, not merely to the outer file. Filesystem existence also cannot establish that a dependency loads or implements an API.

## 3. Implemented

- `inspect_macho(path, arch='x86_64')`, returning JSON-safe metadata or a structured `MachOError` (`code`, `message`, optional absolute file `offset`, `to_dict()`).
- Thin Mach-O 32/64-bit headers in both byte orders; universal fat32/fat64 containers in both byte orders. Explicit architecture requests never silently fall back; `auto`/`None` prefers generic x86_64. x86_64h and unknown x86_64 subtypes remain distinguishable.
- Header, command-count, command-size, alignment, slice-range, overlap, segment/section, symbol/string-table and relevant linkedit bounds checks. Duplicate key commands, unterminated strings, invalid symbol ordinals/sections and table overlap produce categorized errors.
- Dylib dependencies with ordered ordinals, weak/reexport/lazy/upward classification, install name, current/compatibility versions, run paths, classic public import/export metadata, weak references/definitions and common symbols. Private external definitions are excluded from public exports; debug and local symbols are separately counted.
- Metadata for segments/sections, UUID, entry offset, OS/build versions and encryption presence, without examining instructions or validating signatures.
- Explicit unsupported reporting for export tries, chained fixups, bind/rebase opcodes, auxiliary dynamic-symbol tables, relocations, other linkedit contents and unknown commands. Such metadata makes the classic symbol report incomplete. `MH_NLIST_OUTOFSYNC_WITH_DYLDINFO` also marks the table nonauthoritative.
- `resolve_dependency(...)` and `resolve_dependencies(...)`, using a caller-specified guest root, guest absolute loader/executable paths, and ordered explicit rpaths. No host fallback, environment search, inherited run-path guessing, or shared-cache lookup. Guest absolute symlinks are rerooted inside the guest tree. Descriptor-relative directory traversal uses no-follow opens; above-root relative symlinks and cycles are blocked.
- File-size/count resource caps and nonblocking opening so FIFOs are rejected without waiting for a producer.

## 4. Files modified

Only these two new repository files belong to this work package:

- `tools/compatibility/diagnostics/macho.py`
- `tests/maclinx/diagnostics/test_macho.py`

This handoff note is outside the checkout. No commits were made; the integration owner controls commits and the CLI/schema documentation.

## 5. Public references and provenance

The implementation and byte fixtures are independently written. Sources used to establish the public contract:

- https://developer.apple.com/documentation/kernel/mach-o
- https://developer.apple.com/documentation/kernel/nlist
- https://developer.apple.com/documentation/kernel/symtab_command
- https://developer.apple.com/documentation/kernel/dylib_command/1525289-cmd
- https://developer.apple.com/library/archive/documentation/DeveloperTools/Conceptual/DynamicLibraries/100-Articles/RunpathDependentLibraries.html
- Public format declarations in Apple's officially published Mach-O headers were used as API/layout evidence, not as an implementation template. Searches also surfaced implementation snippets; none informed or were copied into this parser.

Some obsolete archive/Markdown documentation URLs returned 404; current documentation/search-index content and the public format contract supplied the relevant definitions. No Logic Pro input, proprietary application binary, restricted Apple implementation, or CoreCrypto source was inspected. No external implementation, comments, or fixtures were copied.

## 6. Architectural decisions

The parser is Python stdlib only and opt-in tooling, with no production runtime instrumentation. It consumes metadata without executing an image. The report distinguishes what classic tables say from unsupported dynamic metadata. Dependency resolution deliberately models an explicit direct filesystem lookup rather than asserting equivalence to dyld's complete loading algorithm. An unknown required load command is visible in the report instead of being silently ignored.

## 7. Commands executed

Relevant inspections used scoped `rg`, `git status`, `wc`, and public-documentation searches. Primary validation command, from the repository root:

```sh
python3 -m unittest discover -s tests/maclinx/diagnostics -p test_macho.py -v
```

The final run completed 37 tests successfully in approximately 0.09 seconds in this environment. Earlier baseline had 32 tests; five additional cases cover remaining input-safety risks. A 300-case seeded corruption loop is included in one test. No test reads an external Mach-O binary.

## 8. Tests passed

37 tests passed: all four thin width/byte-order combinations; fat32/fat64 in both byte orders; architecture selection; slice-relative tables; dependency attributes and version values; strong/weak imports, weak-library flags, common/private/local/debug/alias symbols; special library ordinals and flat namespace; zerofill sections; unsupported modern metadata; malformed headers, commands, strings, symbols, segments and universal tables; resource limits; FIFO rejection; deterministic malformed-input robustness; rooted paths and ordered run paths; framework symlinks; host fallback exclusion; symlink traversal/cycle rejection; and missing weak dependencies remaining visible.

## 9. Tests failed

None in the final run. Malformed fixtures are expected to raise categorized errors; these are successful negative tests, not hidden runtime failures.

## 10. Tests not executed

Compiler-emitted Mach-O integration, genuine Mach-O execution, dyld behavior, runtime symbol binding, Objective-C registration, application compatibility, and performance qualification were not tested by these work packages. Wave 3 will add original compiler-generated fixtures using the newly provisioned toolchain. No guest/runtime claim follows from these Python tests.

## 11. Regressions introduced and resolved

No production code changed. Self-review identified potential blocking on FIFO open and missing explicit accounting for private externals; both were corrected and regression-tested before handoff. Tests remained unchanged in purpose and were not weakened to pass.

## 12. Remaining limitations

- Only the selected universal slice receives full load-command/table analysis. Other slices receive header and outer-range checks, explicitly recorded in the result.
- Classic LC_SYMTAB is the only decoded symbol source. No export-trie, dyld opcode, chained-fixup, relocation, shared-cache or archive decoding.
- No cryptographic/signature checks, instruction inspection, loader execution, registration tracing or runtime ABI verification.
- Rooted dependency results concern direct dependencies only. No inherited run-path stack, environment overrides, dyld closures/cache, transitive closure, install-name reexport traversal or symbol binding emulation.
- Reports cap file size at 512 MiB, architecture count at 128, load commands at 65,536 and classic symbols at 1,000,000. Oversized input produces `resource_limit`; it is not silently partially parsed.
- Format strings containing non-UTF-8 bytes use surrogate escaping; normal `json.dumps` preserves these bytes in escaped form.
- A complete classic-table report means the supported metadata was decoded without observed unsupported additions. It does not prove that a library loads or behaves correctly; every symbol report retains this distinction.

## 13. Blocking dependencies

No nonstdlib dependency blocks host diagnostics/tests. Compiler-generated coverage needs the clang19/ld64.lld toolchain being provisioned by the integration owner. Guest execution additionally needs a working Maclinx/Darling loader and runtime; it cannot be replaced by native Linux execution.

## 14. Next-wave assignments

Wave 3 work packages 21–23: build original, compact C Mach-O fixtures covering a dylib export, executable import, constructor metadata, TLS metadata and a weak import. Compare emitted metadata against the analyzer and an independent LLVM metadata tool. Record commands, target triples and tool versions. Keep actual runtime constructor/TLS execution as a separate capability state.

## 15. How the next wave should proceed

Load `/workspace/scratch/e9123e96c05b/campaign/env.sh`, check clang19 and ld64.lld availability, compile/link only independently written source, inspect its public file-format metadata, and use any demonstrated parser failure as a regression fixture. Do not inspect Apple or Logic Pro binaries. The integration owner should review these two files, integrate the CLI/CI, and commit coherent changes before the next wave starts modifying shared diagnostics.
