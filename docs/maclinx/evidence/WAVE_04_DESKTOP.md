# Wave 04 — WP031–034 and WP038: Foundation value and document-state contracts

## 1. Investigation

Read `docs/maclinx/waves/WAVE_03.md`, the verified Wave 03 desktop report,
repository instructions, and the previously read guest-testing guide. Inspected
public Foundation declarations for collections, NSString, NSData, NSURL,
NSFileManager, NSPropertyListSerialization, NSBundle, NSError and NSUndoManager.
Targeted implementation inspection covered Foundation's NSUndoManager/NSBundle
and the existing CoreFoundation NSPropertyListSerialization bridge. No
upstream source was edited.

## 2. Findings

**Concrete defect:** Foundation pin
`bc7f2710e891270738013dd4828239a577944a73`,
`src/external/foundation/src/NSUndoManager.m:121–127`, implements
`setLevelsOfUndo:` by removing stack entries while their count is greater than
the assigned number. Assigning zero therefore clears existing undo and redo
history. Apple's public `levelsOfUndo` documentation explicitly defines zero
as unlimited, with no old groups dropped. This is direct source/contract
evidence; guest reproduction remains blocked.

The existing NSBundle methods delegate resource and executable URL discovery to
CoreFoundation. The NSPropertyListSerialization implementation delegates its
modern read/write/validation methods to CFPropertyList. Those layers were
preserved rather than replaced by fixture-side implementations.

## 3. Implemented

An original `foundation-values` guest program now checks collection ownership,
copied keys, shallow copied containers, mutable copies and invalid inputs;
Unicode UTF-16/UTF-8 and composed sequences; immutable/mutable string/data
independence; file URL/read/write/metadata/errors; XML and binary plist
roundtrips and mutable decoding; caller-created bundle metadata/resource
lookup; and NSUndoManager-backed synthetic document state.

The document fixture tests saved-state restoration, redo, new-edit redo
invalidation, nested registration disabling, invalid unbalanced operations,
and preservation of existing history at limit zero. The zero-limit assertion
is strict. It is expected to expose the current source discrepancy once the
guest can run; no test was relaxed or marked as a passing expected failure.

## 4. Files modified

- `tests/maclinx/foundation/value_contracts.m`
- `tests/maclinx/foundation/README.md`

These are the only repository files edited by this assignment. The coordinator
registered the probe in the shared guest manifest. This coordination report and
compiler evidence remain outside the repository.

## 5. Public references and provenance

Official public contracts were retrieved and read:

- [Arrays](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/Collections/Articles/Arrays.html), [Dictionaries](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/Collections/Articles/Dictionaries.html), and [Copying Collections](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/Collections/Articles/Copying.html).
- [NSMutableArray addObject:](https://developer.apple.com/documentation/foundation/nsmutablearray/add(_:)?language=objc), [NSMutableDictionary setObject:forKey:](https://developer.apple.com/documentation/foundation/nsmutabledictionary/setobject(_:forkey:)?language=objc), and documented invalid-argument exceptions.
- [Characters and Grapheme Clusters](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/Strings/Articles/stringsClusters.html), defining UTF-16 indexing and composed character boundaries.
- [NSData writeToURL:options:error:](https://developer.apple.com/documentation/foundation/nsdata/write(to:options:)?language=objc), and the documented NSData file-reading methods.
- [Reading and Writing Property-List Data](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/PropertyLists/ReadWritePlistData/ReadWritePlistData.html), [NSPropertyListSerialization](https://developer.apple.com/documentation/foundation/propertylistserialization?language=objc), and its data creation method/error contract.
- [Bundle Structures](https://developer.apple.com/library/archive/documentation/CoreFoundation/Conceptual/CFBundles/BundleTypes/BundleTypes.html) and [NSBundle executableURL](https://developer.apple.com/documentation/foundation/bundle/executableurl).
- [Registering Undo Operations](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/UndoArchitecture/Articles/RegisteringUndo.html), [Performing Undo and Redo](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/UndoArchitecture/Articles/PerformingUndo.html), and [levelsOfUndo](https://developer.apple.com/documentation/foundation/undomanager/levelsofundo).

All fixture objects, text, byte values, plist content, bundle identifiers and
test code are original. No external implementation or example was copied. No
proprietary application, private API declaration, restricted Apple source,
binary disassembly or native framework substitute was used.

## 6. Decisions

Use the mature Foundation API surface directly. Keep the fixture Foundation-only:
the document state object exercises NSUndoManager without pretending to be
AppKit NSDocument. Use an independently known Unicode fixture: six UTF-16 units,
ten UTF-8 bytes, one surrogate pair and one combining sequence. Avoid private
class-name or retainCount assumptions.

The coordinator approved creating a unique temporary directory within the guest
and populating an original bundle. The program prints `FIXTURE_ROOT`; fixture
files are preserved for host cleanup after guest shutdown. NSBundle checks only
metadata lookup of an inert executable-name placeholder and resource data. It
never executes or loads that placeholder. Directory creation, writes and
permission changes are checked before dependent assertions.

## 7. Commands

```sh
source /workspace/scratch/e9123e96c05b/campaign/env.sh
clang -target x86_64-apple-macos10.15 \
  -isysroot "$PWD/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk" \
  -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 \
  -fblocks -fobjc-exceptions -fno-objc-arc -std=gnu11 \
  -Wall -Wextra -Werror -c tests/maclinx/foundation/value_contracts.m \
  -o /workspace/scratch/e9123e96c05b/campaign/wave04-values/value_contracts.o
llvm-readobj --file-headers --sections \
  /workspace/scratch/e9123e96c05b/campaign/wave04-values/value_contracts.o
llvm-nm -u /workspace/scratch/e9123e96c05b/campaign/wave04-values/value_contracts.o
python3 tools/compatibility/guest.py --probe foundation-values \
  --build-dir /workspace/scratch/e9123e96c05b/campaign/wave04-values/staged --link
git diff --check
```

## 8. Passing evidence

Direct Clang **19.1.7** compilation succeeds with the source SDK,
`x86_64-apple-macos10.15`, and `-Wall -Wextra -Werror`. Diagnostics are empty.
Independent LLVM metadata identifies a **Mach-O 64-bit x86-64 relocatable**.
The coordinator's staged builder also reports `compile-0: passed`, return code
zero. Whitespace validation passes. No extra header dependency was needed
beyond the exact pins fetched for Wave 03.

Evidence is in `campaign/wave04-values/`: `compile-initial.log`,
`object-metadata.txt`, `object-imports.txt`, `staged-cli.json`, and
`staged/report.json` with its compile log.

Source SHA-256:
`8c13d000935304a6281dc4859641864b83562576c8a2bc596089611aa2948f11`.
Direct object SHA-256:
`f2d29925b8070643cabfbdd262ed5e9267279cc080004e09fa2b334e069981ce`.

Independent review subsequently found that the empty substring and empty NSData
assertions could accept `nil`, because messaging nil returns zero for length.
Both now require a nonnil object and zero length. The corrected source compiles
with the same strict flags (`compile-review.log`, empty diagnostics); metadata
and the hashes above were refreshed. Earlier staged reports describe the
pre-review source, so their source hashes remain distinct.

## 9. Failing evidence

No compilation assertion failed. The strict undo-zero-limit regression has
not executed, so it is recorded as a source-confirmed discrepancy with a
compiled reproducer, not a measured runtime failure. No Foundation behavior
pass is claimed.

## 10. Blocked execution

The staged builder exits **2**, status `blocked`, after successful compilation.
The link prerequisite resolver cannot find guest `/usr/lib/libSystem.B.dylib`
because `/usr/local/libexec/darling` is not a directory; the record has
`invalid_root` / `Dependency root is not a directory`. The Darwin linker is
available. Guest Foundation and objc/system link inputs and an operational guest
remain prerequisites.

The report explicitly contains `guest_execution: not_performed` and
`behavior_validated: false`. No guest file, bundle or document-state operation
has executed, and no native execution is substituted.

## 11. Regression control

The new test preserves the documented unlimited-history requirement even though
source inspection predicts a failure in the inherited dependency. Existing
tests and upstream dependency pins remain unchanged. No production Foundation
behavior was modified.

## 12. Risks and limits

Finite tests do not establish broad Foundation completeness. No locale-sensitive
collation, concurrent collection mutation, archive security, display, NSDocument
window, autosave or performance claim is made. Bundle metadata lookup is not
dynamic loading. NSError checks test failure reporting without relying on
undocumented exact messages. The saved-state comparison belongs to this original
fixture and is not presented as an NSDocument implementation.

## 13. Dependency blockers

A complete installed guest is required to run the compiled contracts. The
NSUndoManager defect requires a separately publishable Foundation dependency
commit, followed by an explicit parent repository pin update. No unpublished
gitlink, local dependency edit or patch-generating build overlay was introduced.

## 14. Next tasks

Once guest prerequisites exist, run the probe unchanged to capture the baseline
zero-limit failure and other contract outcomes. Publish the narrow dependency
fix at the Foundation layer, update the pin, and rerun the same fixture before
claiming the undo behavior corrected. Keep the compile/link/run stages and
baseline/changed logs distinct.

## 15. Handoff

`foundation-values` is registered and compiles through both the direct source
SDK command and the common staged builder. Original tests and documentation are
ready. Current strongest evidence is object compilation plus the precise
NSUndoManager source/contract discrepancy. No commits or pushes made.

Coordinator integration update: after this assignment's default-root checks,
the coordinator acquired and verified public Darling v0.1.20260608 release
libraries and linked the six Wave 03–04 probes. Those are older-release link
results, not current Maclinx behavioral results. Launcher/environment attempts
did not execute any guest contract. See `docs/maclinx/waves/WAVE_04.md` for the
release digest, exact staging context and runtime blocker.
