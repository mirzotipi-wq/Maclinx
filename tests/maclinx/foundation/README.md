# Foundation value and document-state contracts

`value_contracts.m` is an original Foundation-only guest program. It checks
public API behavior using synthetic objects and files, with manual reference
counting where ownership is observable. The program does not implement
replacement collections, serialization, undo, or bundle discovery.

## Coverage

| Area | Contract checked |
| --- | --- |
| NSArray / NSMutableArray | Retain/release ownership, independent copied containers, shallow element sharing, mutable-copy changes, nil rejection, and bounds exceptions. |
| NSDictionary / NSMutableDictionary | Copied keys, retained values, copied-container ownership, final release, and nil key/value exceptions. |
| NSString / NSMutableString | UTF-16 units, UTF-8 bytes, supplementary scalar and combining-character ranges, canonical composition, encoding roundtrip, malformed UTF-8 rejection, copied-value stability, zero-length end range, and bounds exceptions. |
| NSData / NSMutableData | Copied source bytes, independent immutable/mutable copies, empty data, writes requesting `NSDataWritingAtomic`, and readback through NSURL. |
| NSURL / NSFileManager | Unicode/space-containing file paths, escaped URL representation, written file size, missing-file NSError, and missing-parent write NSError. |
| Property lists | XML and binary serialization, detected format, all supported scalar/container fixture values, mutable containers and string leaves, unsupported-value validation, and corrupt-input NSError. |
| NSBundle | Metadata initialization, identifier/name, executable/resource URLs, resource contents, and absent-resource lookup in a caller-created bundle. |
| NSUndoManager | Explicit edit groups, undo/redo state, an original saved-state model, unlimited history, new-edit redo invalidation, stack clearing, nested registration disabling, and invalid unbalanced-operation exceptions. |

The Unicode fixture consists of `A`, precomposed e-acute, a supplementary-plane
smiling face, and an `e` plus combining acute. Its six UTF-16 code units and ten
UTF-8 bytes are fixed independently of the framework implementation. No locale,
font, display, network, or application installation is required.

The document fixture is a small value model that registers inverse edits through
`NSUndoManager`. Its dirty flag compares the current value with its saved value.
It tests undo integration with application state; it does not claim coverage of
AppKit `NSDocument`, document windows, autosave, or file coordination.
The file checks validate results and error reporting; they do not measure
crash consistency, persistence after power loss, or concurrent writer behavior.

## Synthetic files and bundle

On guest execution, `mkdtemp` creates a unique
`/tmp/maclinx-foundation-XXXXXX` directory. The program prints `FIXTURE_ROOT`
followed by that directory. All file and bundle operations stay under that root.
It creates an original `.bundle` containing `Contents/Info.plist`,
`Contents/Resources/fixture.txt`, and `Contents/MacOS/MXMetadataOnly`.

`MXMetadataOnly` is an inert text placeholder named by `CFBundleExecutable`.
The test checks executable-file metadata lookup; it never loads or executes the
placeholder. The plist and resource contents are original. Every directory
creation, atomic write, and permission change is checked before dependent
assertions run. The test preserves its own fixture tree for inspection and
host-side cleanup after the guest is shut down, following the guest-testing
guide. An object-only build creates none of these guest files.

## Build and run

From the repository root, with Clang and the pinned source SDK available:

```sh
python3 tools/compatibility/guest.py --probe foundation-values --build-dir /tmp/maclinx-foundation-values
```

This command compiles objects. It does not establish runtime behavior. An
equivalent direct compilation is:

```sh
mkdir -p /tmp/maclinx-foundation-values
clang -target x86_64-apple-macos10.15 \
  -isysroot "$PWD/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk" \
  -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 \
  -fblocks -fobjc-exceptions -fno-objc-arc -std=gnu11 \
  -Wall -Wextra -Werror -c tests/maclinx/foundation/value_contracts.m \
  -o /tmp/maclinx-foundation-values/value_contracts.o
```

After a compatible guest is installed, request linking, signing, and guest
execution explicitly:

```sh
python3 tools/compatibility/guest.py --probe foundation-values --build-dir /tmp/maclinx-foundation-values \
  --guest-root /usr/local/libexec/darling --link --run
```

Required guest libraries include Foundation, libobjc, and libSystem. The builder
uses the source SDK for compilation and the installed guest for link inputs.
It retains logs and runs through `darling shell` with closed stdin and a hard
timeout. Coordinate guest use with other workers. A native Linux rewrite is not
a substitute for this Mach-O guest execution.

Each assertion prints `PASS <contract>` or `FAIL <contract>`. The final line is
`PASS foundation-values assertions=<n> failures=0` on successful completion;
any failure produces a failing summary and nonzero exit status. A crash,
timeout, partial capture, or missing summary is not a pass. Compare complete
baseline/changed-build logs alongside their build identity and guest context.

## Strict regression awaiting a Foundation dependency fix

`undo.zero_limit_preserves_existing_history` creates both undo and redo history,
then assigns `levelsOfUndo = 0`. Apple's documented zero limit means unlimited
history. At the currently inspected Foundation pin,
`src/external/foundation/src/NSUndoManager.m` implements `setLevelsOfUndo:` by
trimming both stacks while their counts exceed the numerical limit, including
zero. This discards existing history.

The regression remains strict and is expected to expose that source-level
discrepancy when a guest becomes available. It has not yet been reproduced by
guest execution. Fixing the pinned dependency requires a separately publishable
Foundation commit and a parent-repository pin update; this probe does not alter
that dependency or apply a build-time patch overlay.

## Public references and provenance

All fixtures and probe code were independently written. Only public API
declarations and documentation inform the expected behavior. No proprietary
application, restricted source, external implementation, or external test
fixture was copied.

- [Arrays: Ordered Collections](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/Collections/Articles/Arrays.html), [Dictionaries: Collections of Keys and Values](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/Collections/Articles/Dictionaries.html), and [Copying Collections](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/Collections/Articles/Copying.html): ownership, copying, and mutability.
- [NSMutableArray addObject:](https://developer.apple.com/documentation/foundation/nsmutablearray/add(_:)?language=objc) and [NSMutableDictionary setObject:forKey:](https://developer.apple.com/documentation/foundation/nsmutabledictionary/setobject(_:forkey:)?language=objc): nil rejection, copied keys, and retained values.
- [Characters and Grapheme Clusters](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/Strings/Articles/stringsClusters.html): NSString UTF-16 indexing, surrogate pairs, and composed-character boundaries.
- [NSString](https://developer.apple.com/documentation/foundation/nsstring) and [NSData](https://developer.apple.com/documentation/foundation/nsdata): encoding, value copies, byte operations, and file read/write errors.
- [NSData writeToURL:options:error:](https://developer.apple.com/documentation/foundation/nsdata/write(to:options:)?language=objc) and [NSFileManager](https://developer.apple.com/documentation/foundation/filemanager): file operations and error reporting.
- [Reading and Writing Property-List Data](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/PropertyLists/ReadWritePlistData/ReadWritePlistData.html) and [NSPropertyListSerialization](https://developer.apple.com/documentation/foundation/propertylistserialization?language=objc): XML/binary representations, supported values, mutability options, and errors.
- [Bundle Structures](https://developer.apple.com/library/archive/documentation/CoreFoundation/Conceptual/CFBundles/BundleTypes/BundleTypes.html) and [NSBundle executableURL](https://developer.apple.com/documentation/foundation/bundle/executableurl): macOS bundle directories and executable/resource metadata.
- [Registering Undo Operations](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/UndoArchitecture/Articles/RegisteringUndo.html), [Performing Undo and Redo](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/UndoArchitecture/Articles/PerformingUndo.html), and [levelsOfUndo](https://developer.apple.com/documentation/foundation/undomanager/levelsofundo): inverse edits, grouping, redo, and unlimited history.
