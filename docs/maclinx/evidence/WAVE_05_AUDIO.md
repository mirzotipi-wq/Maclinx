# Wave 05 — Studio project model and serialization (WP047)

## 1. What was investigated

Read `docs/maclinx/waves/WAVE_04.md`, applicable root AGENTS.md instructions and public Foundation/CoreFoundation contracts for property lists, numeric type identity, streams, file attributes and atomic writes. Used the previously read Darling guest-testing guidance. Checked public source-SDK header availability. Coordinated the model interface and defaults with the desktop worker before implementation. No upstream implementation or submodule was modified.

## 2. What was discovered

The source SDK supports the required Foundation interfaces and public CF type queries. Strict compilation produces actual x86-64 Mach-O objects. The default `/usr/local/libexec/darling` directory is still absent. Root separately linked the model/probe against the identified older public Darling release, preserving that evidence level separately from current Maclinx behavior.

Peer review found a real resource-policy gap: a byte cap alone permits a synchronous stream open on a FIFO or device. The reader now checks public file attributes and accepts only regular files before constructing the input stream. The check is explicitly subject to a path race and does not promise bounded filesystem latency.

## 3. What was implemented

`MXStudioProject` supplies the exact coordinated GUI interface: init; tracks; duration/sampleRate double getters; validated gain/pan update; immutable property-list snapshot; atomic writeToURL; and class readFromURL. Defaults are eight named tracks, 8 seconds, 48000 Hz, frequencies 220+55*index Hz, gain0.1, pan0 and mute false.

The version-1 schema checks exact root/track keys, format identifier, integer version, numeric types, finite values and bounds. It accepts 1–64 tracks, names of 1–128 UTF-16 units, duration0.01–600s, rate8000–192000Hz, frequency1–20000Hz strictly below Nyquist, gain0–2, pan−1–1 and boolean mute. CF type identity prevents booleans from passing as numbers; real versions are rejected.

An update constructs replacement immutable containers before changing the current project. Invalid updates preserve all state; retained snapshots survive later edits. Reads validate all data before constructing a new model. File-URL and regular-file checks precede stream creation; native attribute errors are preserved. Streaming accumulates at most1MiB and observes one extra byte to detect oversize input. XML/binary input is supported; output is XML through NSDataWritingAtomic. Native stream/parser/serializer/write errors pass through.

The original probe covers defaults, updates, snapshots, independent loaded instances, replacement and reload, native errors, malformed/truncated/empty/oversized files, strict schema/type/number bounds, valid min/max imports, Unicode names, nil/network URLs, directory rejection and an original mkfifo fixture rejected without a setup open.

## 4. Which files were modified

- `tests/maclinx/appkit/StudioProject.h`
- `tests/maclinx/appkit/StudioProject.m`
- `tests/maclinx/appkit/StudioProjectProbe.m`
- `tests/maclinx/appkit/PROJECT.md`

Root owns manifest, GUI/build integration, packaging and commits. No framework, submodule or CMake changes were made by this worker. This note is an outside-checkout handoff artifact.

## 5. Public references used

All implementation, schema choices and fixtures are original. No proprietary application documents, restricted source, external implementation code or disassembly were used.

- Property-list types/encoding: https://developer.apple.com/documentation/foundation/propertylistserialization
- Atomic writing: https://developer.apple.com/documentation/foundation/nsdata/writingoptions/atomic
- Bounded read/error contract: https://developer.apple.com/documentation/foundation/inputstream/read(_:maxlength:)
- Boolean type identity: https://developer.apple.com/documentation/corefoundation/cfbooleangettypeid()
- Floating-number type query: https://developer.apple.com/documentation/corefoundation/cfnumberisfloattype(_:)
- File attributes and symlinks: https://developer.apple.com/documentation/foundation/filemanager/attributesofitem(atpath:)
- Named FIFO creation: https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man2/mkfifo.2.html

## 6. Architectural decisions

Use one Foundation model shared by GUI and probe. Keep native property-list parsing and filesystem replacement at their established layers; add only the reference application's document schema and input policies. Use public CoreFoundation queries instead of private NSNumber class names. Snapshot publication and mutations belong to one UI/control thread, outside render callbacks. Reading returns a separate autoreleased model; the GUI replaces its current model only on success and uses the loaded track count rather than assuming eight.

The regular-file rule applies to reads. Atomic output remains delegated to NSData, including native errors for invalid destinations. No asynchronous I/O system or elapsed-time guarantee was added.

## 7. Commands executed

From the repository after sourcing `/workspace/scratch/e9123e96c05b/campaign/env.sh`:

```sh
clang -target x86_64-apple-macos11.0 -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -isysroot Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk -std=gnu11 -fblocks -fobjc-exceptions -fno-objc-arc -Wall -Wextra -Werror -c tests/maclinx/appkit/StudioProject.m -o /workspace/scratch/e9123e96c05b/campaign/runtime/StudioProject.o
clang -target x86_64-apple-macos11.0 -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -isysroot Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk -std=gnu11 -fblocks -fobjc-exceptions -fno-objc-arc -Wall -Wextra -Werror -c tests/maclinx/appkit/StudioProjectProbe.m -o /workspace/scratch/e9123e96c05b/campaign/runtime/StudioProjectProbe.o
file /workspace/scratch/e9123e96c05b/campaign/runtime/StudioProject.o /workspace/scratch/e9123e96c05b/campaign/runtime/StudioProjectProbe.o
git diff --check -- tests/maclinx/appkit/StudioProject.h tests/maclinx/appkit/StudioProject.m tests/maclinx/appkit/StudioProjectProbe.m tests/maclinx/appkit/PROJECT.md
```

Both compiler commands were rerun after the peer-review regular-file fix. New-file whitespace was also checked directly, avoiding reliance on unstaged/ignored file visibility. Public source lookups, SHA256 capture and an explicit default-root existence check were performed.

## 8. Tests passed

Final model and probe compilation each exited0 with Clang19.1.7, real source headers and all strict flags retained. `file` independently identified both outputs as 64-bit x86-64 Mach-O objects. Whitespace checks passed. Root reported successful older-release linkage before the final review patch and will relink the updated objects. These are compile/link observations only; no guest assertion passed in this worker's execution.

## 9. Tests failed

No compile failed and no compiler warning was suppressed. No actual model/GUI behavior was executed, so no behavioral PASS/FAIL result is available. The regular-file issue was a source-review defect, corrected before handoff, with executable pending regressions.

## 10. Tests that could not be executed / environment

The standard installed guest root is absent. Root's private identified release supplies explicit link inputs and packaging evidence. The last execution blocker recorded in Wave04 was the launcher's installation/privilege environment; this worker did not perform another guest launch or claim that blocker was resolved. Atomic file replacement, schema rejection, FIFO rejection, reload correctness and GUI error presentation remain unexecuted contracts.

## 11. Regressions introduced and resolved

Independent review found the FIFO/device open hazard in synchronous byte-bounded reads. Added NSFileManager attribute validation, preserving its native NSError and returning `MXStudioProjectNotRegularFile` (code7) for other types. Added directory/FIFO rejection and native missing-file attribute error comparisons. Model and probe recompiled successfully. Numerical validation and ownership passed the peer's source review; no inherited assertion was relaxed.

## 12. Remaining limitations

The file-type precheck is subject to time-of-check/time-of-use changes. Attribute lookup and regular-file I/O can still block; the1MiB input bound does not bound elapsed time or Foundation parser resource use. The probe has a30s watchdog to bound a test process. Atomic-writing semantics are delegated to Foundation and do not promise power-loss durability. Snapshot API usage follows manual reference counting and one owning control thread. No playback, device support, render throughput or audio quality is established by this data model.

## 13. Dependencies and useful existing tests

Foundation, CoreFoundation and objc; the source SDK and Darwin-target Clang for compilation. The probe uses public mkdtemp/mkfifo and a uniquely owned fixture directory with @finally cleanup. Root registers model+probe under `studio-project`, with success marker `PASS studio-project assertions=`. Existing Foundation value/resource probes cover related native serialization and ownership behavior. No third-party dependency was added.

## 14. Recommended next-wave assignments

Root integrates and relinks the final model into the already packaged Studio workload. Subsequent audio work should consume retained validated snapshots without reading files or mutating model containers on the callback thread. Preserve pending model regression tests when guest execution becomes available.

## 15. How the next wave should perform those tasks

Use the shared staged guest builder with both project source files and explicit Foundation/CoreFoundation/objc dependencies. Record the identified link-input release separately from current-source object evidence. Require exit0 plus the final probe marker for runtime validation. Keep stdout unbuffered and the outer kill timeout; if a forced kill prevents fixture cleanup, remove only the exact private directory printed by that probe. Fix native parser/filesystem defects at their responsible layer if an executed contract demonstrates one.
