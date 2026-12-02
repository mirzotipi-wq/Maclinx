# Studio project model and serialization

`MXStudioProject` is the original Foundation data model for the Maclinx Studio
reference workload. The AppKit controller and the separate project probe use
the same implementation. No framework or submodule is changed by this model.

## Interface and defaults

`StudioProject.h` exposes the following methods:

```objc
- (instancetype)init;
- (NSArray *)tracks;
- (double)duration;
- (double)sampleRate;
- (BOOL)setGain:(double)gain pan:(double)pan
       forTrack:(NSUInteger)index error:(NSError **)error;
- (BOOL)setMediaPath:(NSString *)path
           forTrack:(NSUInteger)index error:(NSError **)error;
- (NSDictionary *)propertyListRepresentation;
- (BOOL)writeToURL:(NSURL *)url error:(NSError **)error;
+ (instancetype)readFromURL:(NSURL *)url error:(NSError **)error;
```

A new project contains eight tracks named `Track 1` through `Track 8`, an
eight-second duration and a sample rate of 48000 Hz. Track frequencies are
`220 + 55 * index` Hz, gains are 0.1, pans are zero and mute flags are false.
Indices begin at zero.

The model belongs to one UI/control thread. Its arrays, dictionaries, strings
and numbers form immutable snapshots. A successful gain/pan edit constructs a
replacement track and array before publishing the change. Previously retained
snapshots remain unchanged. An invalid edit leaves the complete model unchanged.
Consumers using manual reference counting retain a snapshot when keeping it
beyond its normal autorelease/borrowed lifetime. File I/O and model mutation
belong outside an audio render callback.

## Document versions and schema

The reader accepts versions 1 and 2. Projects without media references still
serialize as version 1 with exactly the original fields. A project containing
any media reference serializes as version 2. Removing the final reference
returns the serialized version to 1. A version-2 input with no media references
also normalizes to version 1; no data is discarded by that normalization.

The root is a dictionary containing exactly these five keys. Unknown fields
are rejected so a version-1 reader cannot silently discard later-format data.

| Root key | Type and constraint |
| --- | --- |
| `format` | String equal to `org.maclinx.studio.project` |
| `version` | Integer number equal to 1 or 2; boolean and real values are rejected |
| `duration` | Finite number, 0.01 through 600 seconds inclusive |
| `sampleRate` | Finite number, 8000 through 192000 Hz inclusive |
| `tracks` | Array containing 1 through 64 track dictionaries |

Every track requires these five keys. Version 1 permits exactly these keys;
version 2 additionally permits the optional `mediaPath` described below.

| Track key | Type and constraint |
| --- | --- |
| `name` | String containing 1 through 128 UTF-16 code units |
| `frequency` | Finite number, 1 through 20000 Hz inclusive, strictly below half the project sample rate |
| `gain` | Finite number, 0 through 2 inclusive |
| `pan` | Finite number, −1 through 1 inclusive |
| `mute` | Property-list boolean |

Numeric strings and booleans are not accepted as numeric fields. Public Core
Foundation type queries distinguish booleans from numbers and integer versions
from real versions. Reading validates every field before creating a project,
then copies names and builds fresh immutable containers.

### Optional version-2 media reference

`mediaPath` is an absolute local path string beginning with `/`. It must encode
losslessly as UTF-8, contain 1 through 4096 encoded bytes, and contain no NUL.
Relative paths, URL strings, numbers, booleans and extra keys are rejected. The
byte limit is a format bound, not a promise that an operating system can open a
path of that length. The path is preserved exactly; no expansion, normalization,
file access or resolution occurs while validating the document.

`setMediaPath:forTrack:error:` copies a valid string into a new immutable track
snapshot. Passing nil removes the reference. A failed update leaves the whole
project unchanged; gain/pan edits retain the existing media reference. Earlier
retained arrays, dictionaries and path strings stay unchanged even when a
caller subsequently mutates the string originally supplied to the setter.

A missing file remains a stored reference. It is the audio-loading controller's
job to report a missing, unreadable, unsupported or nonregular file. The model
does not replace missing media with a generated tone. Paths are external
references; the project does not embed, copy or relocate audio. Version-1
readers continue to reject version-2 documents instead of dropping media data.

These bounds are choices of the reference workload's document format. They do
not establish which rates a device supports or qualify audio rendering. The
model stores parameters; it performs no playback or hardware I/O.

## File handling and errors

Reads and writes require file URLs. Reads accept XML and binary property lists.
Before opening an input stream, the reader queries public file attributes and
requires `NSFileTypeRegular`. Directories, FIFOs, devices, sockets and symbolic-link
entries are rejected. Attribute lookup errors pass through unchanged. This path
check has a time-of-check/time-of-use race; a path can change before opening.
Filesystem operations on regular files can still block, so the model provides
no elapsed-time guarantee.

An input stream reads in bounded chunks and rejects a file exceeding 1 MiB,
including a file that grows while being read. At most 1 MiB of input payload is
accumulated before parsing. Native parsing still owns its internal resource use.

Writes serialize an immutable snapshot as an XML property list, then call
`NSData` with `NSDataWritingAtomic`. The serialized XML must also fit within
1 MiB. XML escaping can expand a valid path substantially, so a compact binary
input may be valid while its XML export is too large. That export returns
`MXStudioProjectFileTooLarge` before touching the destination. The Foundation contract writes an auxiliary
file and replaces the destination on completion. This delegates filesystem
semantics to Foundation; it makes no extra claim about power-loss durability.

An optional NSError output is cleared at entry. Validation errors use
`MXStudioProjectErrorDomain` with these codes:

| Code | Meaning |
| --- | --- |
| `MXStudioProjectInvalidValue` (1) | Invalid gain, pan, media path or track index supplied to the editor |
| `MXStudioProjectUnsupportedVersion` (2) | A well-typed project version other than 1 or 2 |
| `MXStudioProjectInvalidDocument` (3) | Invalid structure, field type, bounds or encoding |
| `MXStudioProjectFileTooLarge` (4) | Input or serialized XML exceeds 1 MiB |
| `MXStudioProjectInvalidURL` (5) | Missing or non-file URL |
| `MXStudioProjectReadFailure` (6) | Stream unavailable, or stream failure without a native NSError |
| `MXStudioProjectNotRegularFile` (7) | Input attributes do not identify a regular file |

Native file-attribute, stream, property-list parser/serializer and file-write errors are passed
through. A stream error is retained across stream closure so its lifetime is
preserved. Callers check the returned BOOL/object before replacing their current
project or presenting the error. A failed read returns nil and does not change
any existing project instance.

## Original probe

`StudioProjectProbe.m` covers defaults, valid edits and numeric boundaries,
unchanged state after invalid edits, retained snapshots, separate loaded
instances, save/reload equivalence, replacement of an existing document and
optional error outputs. It checks native write/parser error domain and code
preservation.

Media cases cover version-1 preservation, rejection of a media field in version
1, missing Unicode references through XML and binary roundtrips, copied mutable
input, immutable earlier snapshots, gain/pan retention, reference removal,
4096-byte acceptance, over-limit UTF-8 (including multibyte text), embedded NUL,
relative/URL/wrong-type rejection, unknown version-2 keys and normalization of
version 2 without references. The unknown-version fixture is now 99, preserving
the earlier unsupported-version rejection assertion while admitting version 2.
An additional 64-track binary fixture repeats an absolute 4096-byte path rich
in XML escapes. Its XML expansion exceeds 1 MiB; the writer must reject it and
preserve exact bytes at an existing destination, with or without an error output.

Generated malformed documents cover missing/extra fields, foreign formats,
unknown versions, boolean/real versions, wrong numeric types, nonfinite and
out-of-range values, empty/excessive track arrays, name bounds, numeric mute,
Nyquist-boundary frequency, malformed XML, truncated binary data, empty input
and oversized input. Positive binary fixtures exercise minimum/maximum project
bounds and a Unicode name, then save and reload through XML.
Directory and original named-FIFO fixtures must be rejected before stream opening;
the FIFO is created with `mkfifo` and never opened by fixture setup.

The probe creates a directory atomically with `mkdtemp`, writes only original
fixtures within it, and removes it in `@finally`. It prints
`PROJECT_FIXTURE_DIR <path>` for cleanup after a hard kill. A checked unbuffered
stdout setup preserves assertion context. A 30-second watchdog exits 124 on
incomplete progress; ordinary failures exit 1. Success requires exit 0 and:

```text
PASS studio-project assertions=<count> failures=0
```

## Build and evidence

The model and probe require Foundation, CoreFoundation and objc. With the
source SDK and Darwin toolchain available, root registers both source files in
the shared builder:

```sh
python3 tools/compatibility/guest.py --probe studio-project --build-dir /tmp/maclinx-studio-project
python3 tools/compatibility/guest.py --probe studio-project --build-dir /tmp/maclinx-studio-project --guest-root /path/to/identified/guest --link
```

Strict x86-64 Mach-O object compilation with Clang19 and the source SDK is the
initial evidence. Root's identified public Darling release can supply separate
link evidence. Guest execution remains a separate stage; no model assertion,
atomic-replacement behavior, GUI interaction or audio behavior is claimed from
compilation/linking alone.

## Public sources and provenance

The model, schema and all fixtures were written originally from public
contracts. No application files, proprietary material, restricted source or
external implementation code were used.

- [Property-list serialization and supported value classes](https://developer.apple.com/documentation/foundation/propertylistserialization)
- [Atomic NSData writing](https://developer.apple.com/documentation/foundation/nsdata/writingoptions/atomic)
- [Bounded NSInputStream reads and failure return values](https://developer.apple.com/documentation/foundation/inputstream/read(_:maxlength:))
- [CFBoolean type identity](https://developer.apple.com/documentation/corefoundation/cfbooleangettypeid())
- [CFNumber floating-point type query](https://developer.apple.com/documentation/corefoundation/cfnumberisfloattype(_:))
- [Lossless NSString encoding](https://developer.apple.com/documentation/foundation/nsstring/data(using:allowlossyconversion:))
- [File attribute lookup and symbolic links](https://developer.apple.com/documentation/foundation/filemanager/attributesofitem(atpath:))
- [Creating an original FIFO fixture](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man2/mkfifo.2.html)
