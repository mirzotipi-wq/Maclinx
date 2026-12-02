# CI follow-up: portable commpage feature check

## Change and scope

`src/startup/mldr/include/sys/commpage.h` is now a small owned host compatibility wrapper around the same SDK header to which its former symlink resolved. When the compiler supplies `__has_feature`, the wrapper forwards to the inherited header unchanged, preserving Clang's AddressSanitizer `address_space(1)` type. When the operator is absent, the wrapper defines a zero-valued feature-query fallback only while including that header, then removes the fallback. A separate compile check confirms it does not escape the wrapper. No CMake, loader logic, submodules, or public ABI changes.

Ownership correction: the first attempted direct guard edit followed the original mldr/SDK symlinks into `src/external/xnu/bsd/sys/commpage.h`. Before integration, that exact delta was fully reverted and the fix moved to the owned mldr wrapper. The XNU source and gitlink are unchanged. All verification below was rerun against the final owned wrapper. The original pre-fix failure log remains valid against the restored inherited header.

Clang documents checking for the feature-query operator before using it in its [AddressSanitizer conditional-compilation documentation](https://clang.llvm.org/docs/AddressSanitizer.html#conditional-compilation-with-has-feature-address-sanitizer).

## Reproduction and verification

Executed from `$REPO` after sourcing `$CAMPAIGN/env.sh`.

| Check | Actual result |
| --- | --- |
| Before change: real header, GCC14 with `-U__has_feature` | Compile fails at the original feature expression: missing binary operator before `(`. |
| GCC14.2 normal, existing CPU-capability test with actual production decoder | Build and execution pass; `cpu_caps_x86: OK`. |
| GCC14.2 ASan + UBSan, same sources | Build and execution pass. |
| Clang19.1.7 normal, same sources | Build and execution pass. |
| Clang19.1.7 ASan + UBSan, same sources | Build and execution pass. |
| GCC14.2 with `-U__has_feature`, normal and ASan + UBSan | Both builds and executions pass. The expected GCC14 warnings about undefining a known builtin (at the command line and when the scoped fallback is removed) are retained in the logs. |
| Clang ASan LLVM IR from the real header's `COMM_PAGE_READ` macro | Volatile load retains `ptr addrspace(1)` and has no ASan report call. Ordinary pointer-read control has `__asan_report_load8`. |
| Scoped `git diff --check` and XNU source diff | Pass; XNU has no remaining change. |
| Missing-operator fallback scope | Compile passes with a post-include error guard checking that `__has_feature` is still absent. |

Six test executables were compiled and run, with no sanitizer diagnostics. Strict ordinary compiler commands use `-Wall -Wextra -Werror`; the two deliberate builtin-undefining runs omit `-Werror` so the intentional builtin-undefining warnings are visible rather than treated as test failures.

Representative exact command (substitute `clang` for the Clang run):

```sh
gcc -std=c11 -O1 -g -Wall -Wextra -Werror \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  -Isrc/startup/mldr -Isrc/startup/mldr/include \
  tests/mldr/cpu_caps_x86.c src/startup/mldr/cpu_caps_x86.c \
  -o $CAMPAIGN/ci-gcc-feature/gcc-asan-ubsan
ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  $CAMPAIGN/ci-gcc-feature/gcc-asan-ubsan
```

For the missing-operator runs the command adds `-U__has_feature` and omits `-Werror`. All exact compiler commands and exit codes are in `ci-gcc-feature/after.log`; the pre-fix failing command is in `ci-gcc-feature/before.log`. The original small header and read fixtures, emitted LLVM IR, checked function excerpts, and reproducible `verify.py` script are in the same directory.

## Limits

GCC13 is not installed locally. The GCC14 missing-builtin case reproduces the reported parser failure and verifies the same absent-operator path, but is not an actual GCC13 CI run. Root owns the subsequent CI confirmation. The CPU-capability test includes the header but does not execute a commpage read; the Clang IR check verifies retained instrumentation behavior without dereferencing a reserved address. This fix does not establish a GCC-specific exemption for arbitrary commpage reads. LeakSanitizer is disabled consistently with the campaign's ptrace-restricted environment; ASan/UBSan remain enabled. No complete loader launch or guest execution was attempted for this bounded preprocessing fix.

## Source identity

Final SHA256:

```text
bc641903ce2f3477cda56c3ca217ce5e4201c5e0664b9aa53d09445d8285f3e9  src/startup/mldr/include/sys/commpage.h
```

No commit or push was performed by this worker.
