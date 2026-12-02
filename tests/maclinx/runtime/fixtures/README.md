# Original Mach-O metadata fixtures

These small C sources exist to validate the Linux cross-build and metadata
diagnostics pipeline. They contain no Apple implementation, external binary,
application-specific code or SDK dependency.

`core.c` supplies data/function exports and a constructor. `optional.c` supplies
an optional data export. `main.c` imports the original libraries, checks their
constructor-dependent state if eventually executed, and guards a weak import.
`tls.c` produces initialized and zero-initialized C11 thread-local storage plus
an access function.

The builder links the two synthetic dylibs and executable with undefined symbols
treated as errors, no standard library search directories, and an explicit
`@rpath` layout. It does not link any macOS framework or system library. The TLS
object remains unlinked because its compiler-emitted `__tlv_bootstrap` import
needs a real Darwin TLS runtime. No replacement bootstrap stub is provided.

From the repository root, with clang, ld64.lld, llvm-readobj and llvm-nm on PATH:

```sh
python3 tools/compatibility/build_macho_fixtures.py --output-dir /tmp/maclinx-macho-fixtures
python3 -m unittest discover -s tests/maclinx/runtime -p test_compiled_macho.py -v
```

The builder emits a JSON build report and preserves command output beside the
generated artifacts. Generated files belong in the chosen output directory and
are not committed. Linux CI can install clang and LLD packages and run the same
commands. Missing tools produce a blocked report and a nonzero builder exit.

Success means that original source compiled/linked and the resulting metadata
matched the documented expectations in both the campaign parser and LLVM tools.
It does not establish loader behavior, constructor execution, TLS isolation,
framework compatibility or application support. Guest execution is explicitly
recorded as not performed.

## Public references

- [Clang command guide](https://clang.llvm.org/docs/CommandGuide/clang.html)
- [LLD Mach-O port](https://lld.llvm.org/MachO/index.html)
- [llvm-readobj guide](https://llvm.org/docs/CommandGuide/llvm-readobj.html)
- [llvm-nm guide](https://llvm.org/docs/CommandGuide/llvm-nm.html)
- [Apple run-path dependent libraries](https://developer.apple.com/library/archive/documentation/DeveloperTools/Conceptual/DynamicLibraries/100-Articles/RunpathDependentLibraries.html)

The installed compiler/linker help is also checked during development because
available command-line options depend on the installed toolchain version.
