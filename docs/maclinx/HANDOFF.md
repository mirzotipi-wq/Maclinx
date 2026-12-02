# Maclinx Phase 1 handoff

## Start from the published source and its evidence

Repository: `mirzotipi-wq/Maclinx`, default branch `master`.
Campaign baseline: `54f6d47bbcee71b7682c62b6492aa1faf10a6960`.
The commit containing this handoff is the integration source snapshot; inspect
its exact SHA and working-tree state before continuing:

```sh
git status --short
git rev-parse HEAD
git log --oneline --first-parent -12
```

The campaign used the coordinator and three reusable independent workers,
covering 100 distinct packages in ten ordered waves. This is not a claim of 100
spawned agents or 100 runtime-qualified features. Read
[ASSIGNMENTS.json](ASSIGNMENTS.json) for each outcome, and
[the matrix](COMPATIBILITY_MATRIX.md) for contextual capability evidence.
Wave10 records the final original Studio build and verification stages.

Published preintegration gates are exact-source observations:

| Commit | Meaningful change/gate |
| --- | --- |
| `8c19f9e783cf297ee04b3e442d4f9a70dda46e58` | Diagnostics, capability inventory and initial Linux contract infrastructure. |
| `3faa75349f3ffa347359c7b9ed7829669ea77655` | Original Studio model/AppKit workload and verified Mach-O packaging. |
| `c78c8ba2d18074d093f54d328ea3d5b590bd3d0f` | CoreAudio listener, PCM and stream/backend corrections. |
| `ada61c7742fed9ea543b96f49fc722663c2e4f08` | AUv2 ownership/dispatch, original plugins/host and process-local MIDI. |
| `0580950e12460075aee95e96222221d60f79652d` | Pinned loader headers for clean-checkout Linux CI. |
| `856fe179b4fd83f78f5523934def40a6e21d9aad` | Scoped inherited commpage wrapper for host compilers. |
| `9508defcf26b5d2c3ed07f433272955f0c43f7d0` | Graphics/media contracts and Studio graphics; complete fast CI passes 27 entries plus Mach-O/inventory stages. |
| `9a2ba921a18f129ed31931cd2fb84ae4725a5c9b` | Typed DSP, exact media time and PCM extraction; complete fast CI passes 30 entries plus Mach-O/inventory stages. |

The latter two runs are [46789057497](https://github.com/mirzotipi-wq/Maclinx/actions/runs/46789057497)
and [46791377563](https://github.com/mirzotipi-wq/Maclinx/actions/runs/46791377563).
They are Linux host/fixture gates, not guest execution. Check the workflow's
head SHA when reading newer results. The separate full Darling source/DEB
workflow must be assessed independently.

## Final integration snapshot

The commit containing this handoff has 32 locally passing CTest entries and
151 passing Python tests with real signing verification enabled. Its original
ten-source Studio app strictly compiles/links and packages with a verified ad
hoc page signature. The six-source public-engine CLI and two-source project
probe also link. All 100 individual package outcomes and all ten 15-field wave
reports are reconciled; guest/hardware acceptance remains explicitly open.

The signed app executable SHA256 is
`795d47e1950c48f7c5074c4bfebfbe2500a5309b34e7b95d3dfeb9f644556b86`.
Exact commands, source hashes, current link replacements and native logs are in
[WAVE_10_BUILD.json](evidence/WAVE_10_BUILD.json). Native helper PCM is separately
identified and must not be reported as guest AU or audible output.

## Reproduce the fast Linux gate

```sh
git submodule update --init --depth 1 -- \
  src/external/architecture src/external/cctools src/external/xnu
cmake -S tests/maclinx -B /tmp/maclinx-contracts \
  -DCMAKE_BUILD_TYPE=Debug -DMACLINX_SANITIZERS=ON
cmake --build /tmp/maclinx-contracts --parallel 4
ctest --test-dir /tmp/maclinx-contracts --output-on-failure
python3 tools/compatibility/build_macho_fixtures.py --output-dir /tmp/maclinx-macho
python3 tools/compatibility/compat.py --output /tmp/maclinx-priorities.json inventory --rank
```

LLVM Clang/LLD/readobj/nm enable the compiled Mach-O fixture comparison. The
fixture builder accepts versioned Ubuntu linker names. The optional real
signature regression needs `adhoc-sign` and `adhoc-sign-check` on PATH or
`MACLINX_ADHOC_SIGN`/`MACLINX_ADHOC_SIGN_CHECK` pointing to the actual built tools.
The campaign built them at `src/buildtools/adhoc-sign` and
`src/adhoc-sign-tests/adhoc-sign-check` inside its native build tree.

Local ASan/UBSan evidence disabled only the unavailable LeakSanitizer tracing
prerequisite; ordinary CI retained leak checking. Do not copy that exception
into another environment unless the same prerequisite is actually unavailable.

## Build original guest probes and Studio

Read `AGENTS.md`, the matching public Darling guest-testing guide and
[BUILD_STATUS.md](BUILD_STATUS.md). The real source SDK is a symlink tree into
pinned source dependencies. It does not supply guest link libraries.

```sh
python3 tools/compatibility/preflight.py --help
python3 tools/compatibility/guest.py --list
python3 tools/compatibility/guest.py --probe coremedia-time-current-source \
  --build-dir /tmp/mx-time --guest-root /path/to/actual/guest --link
python3 tools/compatibility/guest.py --probe av-reader-pcm \
  --build-dir /tmp/mx-reader --guest-root /path/to/actual/guest --link
python3 tools/compatibility/guest.py --probe studio-integration \
  --build-dir /tmp/mx-integration --guest-root /path/to/actual/guest --link
python3 tools/compatibility/studio.py --build-dir /tmp/mx-studio \
  --guest-root /path/to/actual/guest \
  --signer /path/to/adhoc-sign --signature-checker /path/to/adhoc-sign-check
```

Use `--run` only with an operational matching guest. The builder uses closed
stdin, an external kill timeout, full logs, fresh artifact hashes, signature
verification and mandatory assertion summaries. No proprietary app is a test
input. The Studio README and integration README describe its controls,
offline/device boundaries and limits.

## Exact link-fixture boundary

The campaign privately extracted public Darling `v0.1.20260608` libraries.
Its release archive SHA256 is
`27469ef3932da2e91dd7fb34b70e3628a3e54b7af9fb5480051f44af35eca1fd`.
An isolated copy replaced complete current CoreAudio, AudioToolbox, CoreMIDI
and vDSP targets plus four real generated native FFmpeg bridges. Replacement
hashes and source commands are recorded with the final evidence.

Foundation/CoreFoundation, Cocotron/AppKit, graphics/media and the lower runtime
in that fixture were older release libraries. Selected current-source tests
embedded the relevant new owners rather than claiming the whole installation
was current. In particular, the 20-source reader test did not link old
AVFoundation class definitions. Complete graphics framework failures remain
visible; no unresolved-symbol allowance or successful stub was added.

This fixture is **link evidence only**. No guest API assertion ran. Recreating
a mixed fixture is not the next runtime qualification step; build and install
a coherent current runtime instead.

## Next engineering actions

Follow the ordered gates in [ENGINEERING_ROADMAP.md](ENGINEERING_ROADMAP.md).
First obtain a matching full runtime and execute the already prepared original
probes. Then qualify Studio's display/audio behavior with captured PCM and
named measurements. Keep the independent numeric tests as regression gates.
Do not promote copied playback frames, requested buffers, successful API returns
or native helper PCM into audible guest-output evidence.

The Foundation undo zero-limit regression needs a published dependency fix.
CoreMIDI hardware/interprocess routing, wider numerical APIs, AV discontinuities/
layout/resampling, current graphics service dependencies and real-time backend
lifecycle remain separate work. [KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md)
records concrete gaps, including the unimplemented split-view workload scope.

## Continuing the ownership and publication process

Keep desktop/model, application audio-engine, numerical helper/probe and
coordinator build/docs ownership separate. Every change needs contract evidence,
independent review where practical and the same 15-field wave closeout. All
submodule pins were retained; never publish a dirty or inaccessible gitlink.

Shell fetch succeeded but shell push lacked credentials. Publication therefore
used the authenticated GitHub Git Data API: create a tree from committed blobs,
verify its SHA equals the local committed tree, create a child of the observed
master head, and update the ref with an expected-parent lease and no force.
After fetching the new commit, a soft reset was used only after tree equality
to align API author metadata while preserving later-wave working edits. No
upstream maintainer messages or pull-request comments were sent.

All new test applications, signals, plugins and helper algorithms are original.
Public references and retained licenses are in PUBLIC_SOURCE_REGISTRY and the
specialist reports. No Logic Pro binaries/assets/imports or restricted Apple
implementation source were used, and no claim that Logic Pro runs is supported.
