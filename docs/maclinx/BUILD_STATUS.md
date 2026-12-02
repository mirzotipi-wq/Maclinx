# Build and validation status

This campaign begins at `54f6d47bbcee71b7682c62b6492aa1faf10a6960` on `master`.
Results are scoped to the commands and execution contexts below. A working
diagnostic tool or original application helper does not validate a whole framework.

## Reproducible fast Linux lane

Requires a Linux C/C++ compiler, CMake 3.19+, Python 3.10+, and pthreads. LLVM
Clang/LLD/readobj/nm additionally enable real synthetic Mach-O compilation and
metadata comparisons. The loader tests need three pinned interface-header
submodules (`architecture`, `cctools`, `xnu`); framework implementation submodules
are not needed for this lane.

```sh
git submodule update --init --depth 1 -- src/external/architecture src/external/cctools src/external/xnu
cmake -S tests/maclinx -B /tmp/maclinx-contracts -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/maclinx-contracts --parallel 4
ctest --test-dir /tmp/maclinx-contracts --output-on-failure
python3 tools/compatibility/build_macho_fixtures.py --output-dir /tmp/maclinx-macho
python3 tools/compatibility/compat.py inventory --rank
```

The first published fast-lane run at `ada61c77` exposed a clean-checkout failure:
`tests/mldr/segment_mapping.c` could not include `mach-o/loader.h`. Initializing
only the three pinned header dependencies above fixed it in an isolated detached
checkout. All 74 Ninja build actions and all 25 CTest entries then passed with
ASan/UBSan enabled (`ASAN_OPTIONS=detect_leaks=0` because this container blocks
the LeakSanitizer tracing prerequisite). The optional real signing-checker
Python test was skipped in that isolated checkout; it was run separately in
the Wave 07 integration environment. CI now initializes these dependencies and
CMake diagnoses missing loader headers during configuration. This result does
not imply a full Darling package build or guest execution.

For the instrumented audio/numerical/graphics subset, configure a separate build
with `-DMACLINX_SANITIZERS=ON`. Virtual-memory loader tests intentionally retain
their normal execution environment. In this campaign's ptraced environment,
LeakSanitizer's leak scan was unavailable; runs used `ASAN_OPTIONS=detect_leaks=0`
while keeping address/undefined-behavior instrumentation. The CI workflow does
not disable leak checking.

`.github/workflows/maclinx-contracts.yml` runs these commands on Ubuntu Linux,
collecting JUnit, CTest logs and Mach-O metadata even on failure. The existing
full DEB/source workflow remains enabled with its original approval/default-branch
policy. The fast lane is a separate contract gate, not a replacement full build.

## Native-only top-level build

The campaign provisioned Clang/LLD 19.1.7, CMake 3.31.10 and required Linux
development libraries locally, without changing system installations. The host
was Debian 13, x86-64; the isolated contract lane also used GCC 14.2.0.

```sh
cmake -S . -B /tmp/maclinx-native \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  -DDARLING_ARCHS=x86_64 -DCOMPONENTS=core -DENABLE_METAL=OFF \
  -DDARLING_BUILD_MACHO=OFF
cmake --build /tmp/maclinx-native --target mldr darling adhoc-sign adhoc-sign-check --parallel 4
```

With host development packages and the required pinned build-tool submodules
available, **configuration and all four targets completed**. The local package
extraction used an explicit `CMAKE_PREFIX_PATH` and `LIBXML2_LIBRARY` because it
was not a system-wide dependency installation.

Two source fixes made this path usable: `.gitmodules` now resolves the same 158
gitlinks from explicit upstream Darling repository URLs rather than nonexistent
fork-relative repositories; and native-only configuration no longer demands
unrelated Darwin framework SDK headers. Full Mach-O configuration retains that
SDK validation.

## Source SDK and guest probes

The headers are at
`Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk`. Its symlinks
require the exact referenced source submodules, including the nested
CoreFoundation `swift-corelibs-foundation` pin. AppKit's Foundation umbrella also
requires the existing Security public-header dependency. No SDK declarations
were guessed to suppress missing-header errors.

```sh
python3 tools/compatibility/preflight.py --help
python3 tools/compatibility/guest.py --list
python3 tools/compatibility/guest.py --probe runtime-objc --build-dir /tmp/mx-objc
python3 tools/compatibility/guest.py --probe runtime-objc --build-dir /tmp/mx-objc \
  --guest-root /path/to/darling/guest-root --link
```

The builder checks fresh x86-64 Mach-O outputs, captures full command logs and
records source/artifact hashes. Its current deployment target is macOS 11.0,
matching the public release libraries used for link checks. `--run` additionally
requires signing and an operational guest; a required final assertion summary
must accompany exit zero. No run is implied by compilation or linking.

## Public-release link fixture

The public Darling release `v0.1.20260608` provided real link libraries when no
installed guest tree was available. The downloaded `debs_20260608.zip` asset
has SHA-256
`27469ef3932da2e91dd7fb34b70e3628a3e54b7af9fb5480051f44af35eca1fd`,
matching GitHub's published digest. Selected `0.1.20260609~noble` packages were
extracted privately. The guest root is the extracted `usr/libexec/darling`.

This permits actual framework links. It **does not test the current checkout's
framework implementations**. The release identity must accompany every such
link result. See [Wave 04](waves/WAVE_04.md) for the six initial linked probes.

## Remaining execution and full-build blockers

The default installed guest root and launcher are absent. The release launcher
requires a setuid-root installation. An explicitly bounded experiment combining
the current locally built native launcher/loader and the older release server
failed during group-privilege setup and timed out. No contract program reached
execution; no leftover experiment processes remained. This mixed-version attempt
is not a current guest-runtime conformance test.

A full `DARLING_BUILD_MACHO=ON` configure was attempted and failed on uninitialized
source dependencies, including libkqueue, libtrace, libstdcxx, libxpc, copyfile,
Libinfo, libnotify, syslog, keymgr, libunwind, coretls, removefile, the crypto
libraries, configd, ICU, libresolv, usertemplate, bsm, zlib, libedit, ncurses and
vim, followed by unresolved SDK framework header roots. These are source/build
prerequisite failures, not evidence that their APIs are incorrect. The full
package build was not completed in this workspace.

No physical audio device, display session or GPU execution was available for
qualification. Sample settings, calculated callback periods, successful return
codes and host-generated PCM are kept distinct from captured guest audio and
measured end-to-end latency.

## Evidence discipline

The wave reports record before/after failures, commands, reviewed corrections,
source identities and unexecuted tests. `ASSIGNMENTS.json` records completion,
partial evidence or blockers per work package. The capability inventory retains
source status separately from scoped validation records. Future contributors
should add evidence at the next actual stage instead of promoting a compile
result into a runtime claim.

## Wave 06 targeted framework build

All 19 current default CoreAudio translation units compiled and linked into an
x86-64 Mach-O dylib with no undefined symbols, using the identified release's
real lower-layer libraries. [The command record](evidence/WAVE_06_BUILD.json)
contains reproducible argument arrays, source hashes and the resulting hash.
This manual source-list build is not a top-level package build. Changed C++
units pass a separate `-Wall -Wextra -Werror` compile; unchanged source warnings
were retained during the complete source-list link. The optional native PW
backend has five strictly compiled objects and host-helper tests, without a
full native-PW framework link or live server result.

The current base HAL driver and inherited latency/UID probes compile and link.
At the Wave 06 gate the rate-follow probe compiled; older-release AudioToolbox link inputs lacked
AudioQueueAllocateBuffer/AudioQueueEnqueueBuffer. These are present in current
source. Wave 07 resolved this link by building all 32 current AudioToolbox units
and actual generated native FFmpeg bridges. All ten current CoreMIDI units also
compile/link. Their explicit current-source replacements are held in an
isolated link fixture with the identified older lower libraries; this remains
link evidence, not a runnable current installation. No guest or audio service
executed. Exact commands and hashes are in [Wave 07 evidence](evidence/WAVE_07_BUILD.json).

## Wave 08 graphics and CI integration

All seven current CoreVideo, seven IOSurface and ten CoreMedia units compile.
Whole-framework links remain blocked by newer Darwin IOSurface service,
logging and OpenGL exports missing from the older lower-runtime fixture. The
current-source display-link and CPU pixel/media probe executables do link; the
latter uses ordinary dead stripping to exclude unused GPU entry points. All
five Studio sources strictly compile and link. No GPU, display, guest callback
or pixel-rendering result is implied. [Wave 08](waves/WAVE_08.md) records exact
scope, source hashes, failed dependencies and reproducible commands.

The published Wave08 head `9508defcf26b5d2c3ed07f433272955f0c43f7d0`
subsequently passed the complete [Linux contract workflow](https://github.com/mirzotipi-wq/Maclinx/actions/runs/46789057497):
all 27 host entries, original Mach-O fixture build/inspection and inventory
validation. The versioned Ubuntu linker discovery correction is therefore
verified on the actual CI runner. The separate older full Darling run completed
source/DSC packaging while its DEB build was still running at this observation;
no completed full-package result is inferred from the fast lane.

## Wave09 numerical and media integration

All 30 integrated host entries pass with the configured sanitizer subset.
The 151 Python tests also pass with the actual signer/checker regression enabled
after correcting a local tool path. Actual vDSP source passes 141295 spectral
checks and the inherited numerical driver. Actual CoreMedia rational units
pass 24724 checks; the same driver records 4749 baseline failures. These counts
are repeated numerical/boundary assertions, not numbers of supported APIs.

All 8 current vDSP production units strictly compile and link to a real Mach-O
dylib; all 32 current AudioToolbox units compile and link with inherited warnings
retained. C/C++ public Accelerate umbrella clients link against the current
vDSP replacement through real re-export libraries. Current-source timing and
selected 20-source AV reader/asset/composition/time executables also link.
The latter excludes old AVFoundation class definitions and retains real lower
AVFAudio, media and FFmpeg dependencies. No guest API assertion ran.
See [Wave09](waves/WAVE_09.md) and its exact build/source evidence.

The published Wave09 head `9a2ba921a18f129ed31931cd2fb84ae4725a5c9b`
also passed the complete [Ubuntu contract workflow](https://github.com/mirzotipi-wq/Maclinx/actions/runs/46791377563),
including all 30 host entries, original Mach-O fixtures and inventory validation.
This is exact published-source CI evidence, distinct from the unexecuted guest
and the separate full package workflow.

## Wave 10 final integration gate

All **32 integrated CTest entries** pass locally, including **151 Python tests**
with the actual signer and page-signature checker enabled. The new shared
application mix/meter helper passes 41,216 checks and the callback-copy helper
passes 49,735 checks, each normally and under ASan/UBSan. Local leak scanning
remains disabled only for the unavailable tracing prerequisite; CI retains its
normal settings. The original Mach-O fixture builder passes all 25 stages and
33 metadata checks. All eight current vDSP units additionally compile strictly
for i386; no i386 link/execution claim follows.

The full ten-source Studio app, six-source genuine engine CLI and two-source
project probe strictly compile against the source SDK and link using normal
undefined-symbol checking. The app is packaged, ad hoc signed and verified with
the actual code-directory/page checker. The signed executable SHA256 is
`795d47e1950c48f7c5074c4bfebfbe2500a5309b34e7b95d3dfeb9f644556b86`.
The source hashes, exact commands, linker inputs and artifact metadata are in
[WAVE_10_BUILD.json](evidence/WAVE_10_BUILD.json).

No Studio/engine/model guest assertion, audible playback, captured device PCM,
GUI or GPU result is implied. The link fixture combines hash-verified current
CoreAudio, AudioToolbox, CoreMIDI, vDSP and four native FFmpeg bridges with the
identified older lower libraries. It is not a supported runnable installation.

The final source's fast Linux CI result is attached to the published commit and
must be read by its exact head SHA. The preceding exact-source Wave 9 run is
already green as recorded above. At the last recorded full-build observation,
run 46785166423 had successfully produced source/DSC artifacts while Build DEBs
job 143133136802 remained in progress. No successful complete current package
build is claimed. See the final wave and handoff for the ordered runtime gates.
