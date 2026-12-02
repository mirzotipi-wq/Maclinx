# Wave 05 — Original AppKit application and verified packaging

## 1. Investigation

Work packages 41–50 consume Wave 04's Foundation contracts and real framework
link path. Reviewed AppKit lifecycle, windows, table/scroll views, custom drawing,
controls, panels, menus, focus, file selection and property-list documents.

## 2. Findings

AppKit's public table-column header imports the Foundation umbrella. Its header
chain requires the pinned Security, libxpc and CFNetwork public dependencies.
Fetching those existing gitlinks resolved real compiler failures without changing
pins or inventing declarations. A complete guest still remains unavailable.

## 3. Implemented

The original **Maclinx Studio Reference Workload** now has a resizable window,
scrollable track list, multitrack waveform timeline, mixer gain sliders and pan
knobs, menus/shortcuts/context actions, panels, focus handling and project Save/Open.
Its `--smoke` mode has 20 nominal API-state/drawing assertions and a 30-second
watchdog. Normal invocation is interactive.

The shared model provides eight original tracks, immutable snapshots, validated
gain/pan changes, versioned property lists, bounded reads and atomic saves.
Independent waveform helpers provide deterministic sine samples and channel-aware
min/max bins without allocation. A build script creates a genuine Mach-O `.app`.

## 4. Files

`tests/maclinx/appkit/` contains the app, model, standalone model probe, waveform
helpers, tests and public-reference READMEs. `tools/compatibility/studio.py` builds
and packages the app; `guest-probes.json`, the guest builder and host CMake project
provide integration. Packaging regressions live in `runtime/test_studio_package.py`.

## 5. Public references

Apple's public AppKit/Foundation/CoreFoundation contracts and independently
defined signal mathematics informed the code. Specific links are in the AppKit,
PROJECT and WAVEFORM READMEs. No proprietary app design, assets or algorithms were
used. Existing repository signing/verification tools were reused.

## 6. Decisions

Use a compact original API workload, not a commercial workstation. Project
serialization is explicit Foundation code; the app does not claim complete
NSDocument behavior. The timeline animation is a visual fixture at this wave,
not evidence of audio playback. Keep app-helper tests separate from framework
conformance and guest execution.

## 7. Commands

```sh
python3 tools/compatibility/guest.py --probe studio-project --build-dir /tmp/mx-project \
  --guest-root /path/to/guest --link
python3 tools/compatibility/studio.py --build-dir /tmp/mx-studio \
  --guest-root /path/to/guest --signer /path/to/adhoc-sign \
  --signature-checker /path/to/adhoc-sign-check
cmake --build /tmp/maclinx-native --target adhoc-sign adhoc-sign-check --parallel 4
ctest --test-dir /tmp/maclinx-contracts --output-on-failure
```

The shared builder uses the source SDK, x86-64/macOS 11 target, strict warnings,
Foundation/CoreFoundation/AppKit and the identified guest library tree. C++
translation units use the pinned libc++ headers rather than Linux C++ headers.

## 8. Passing evidence

All three app sources compile with warnings as errors, link against the public
Darling release fixture and package successfully. The existing Darlingserver
code-directory/page checker verifies the resulting executable's ad hoc signature.
The standalone project probe also compiles and links after the final review fix.
These remain **older-release link results**, not current-framework behavior.

The host CTest lane passes 19 entries after adding waveform validation. The
waveform program checks 2,080 frame/bin partitions plus independent hand vectors,
extreme indices/rates and invalid-input preservation; normal and ASan/UBSan runs
pass. Packaging regressions cover fresh contents, failed sign/verify, structured
I/O errors and a real checker rejecting unsigned then accepting signed output.

## 9. Failures and corrections

Missing public-header dependencies caused initial compilation failures and were
resolved at their existing pins. Review reproduced false signing claims from a
zero-exit tool, stale resource inclusion and uncaught packaging filesystem errors.
The packager now stages a complete fresh tree, invokes the real verifier and
records filesystem failures in JSON. Failed signing/verification preserves the
previous complete bundle.

## 10. Not executed

No GUI smoke assertion, project-model guest assertion, display interaction or
audio playback executed. The operational matching-guest blocker from Wave 04
remains. No screenshot or visual correctness result is claimed.

## 11. Review and regression controls

App review corrected canceled-Open dirty-state preservation, interactive error
exit status, focus before replacing controls, and weak focus/drawing checks.
Model review added a regular-file check before opening an input stream, plus
directory/FIFO rejection and native attribute-error preservation probes. Byte
limits alone were not described as a deadline. Assertions were not suppressed.

## 12. Limits

Regular-file checks have an acknowledged path race; slow filesystem I/O can still
block. The model's size/schema limits are an original project-format policy,
not restrictions added to Foundation. A verified executable signature does not
establish GUI execution. Host waveform correctness is not CoreGraphics or vDSP
conformance. No live audio or recording is implemented by this wave's GUI alone.

## 13. Dependencies

Further behavior evidence requires a matching installed Maclinx guest and display
backend. Physical audio/latency qualification additionally requires actual audio
services/devices. Existing source gitlinks remain unchanged.

## 14. Next work

Wave 06 fixes concrete CoreAudio lifetime, sample-format, stream-error and
PipeWire clock/stop issues found during reconnaissance. Retain the mature default
PulseAudio path and the separate optional native PipeWire path.

## 15. Execution instructions

Keep listener/base-object, PulseAudio and PipeWire file ownership separate.
Compile changed framework translation units using the established Darwin C++
header path. Exercise portable implementation helpers on Linux with independent
contract tests and sanitizers. Preserve actual backend/guest limitations; do not
interpret requested buffer sizes or success codes as measured audio delivery.
