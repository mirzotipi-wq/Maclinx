# Wave 08 — public image-buffer and video-format contracts

## 1. Investigated

Read `docs/maclinx/waves/WAVE_07.md`, the existing CoreMedia video-format and
sample-buffer path, CoreVideo pixel-buffer/attachment storage, public headers
and existing repository pixel-buffer tests. Checked the Wave 01 finding against
current official Apple contracts. Inspected the already implemented managed
allocation, IOSurface association and retain/release machinery before editing.
Also independently reviewed the audio engineer's display-link lifecycle changes.

## 2. Discovered

CMVideoFormatDescriptionMatchesImageBuffer compared only dimensions and subtype.
CreateForImageBuffer copied all propagating attachments, excluded common local
keys and omitted row bytes. The common-key getter and clean-aperture/presentation
dimension getters remained generic pointer-returning stubs. Video format
creation shallow-copied extensions despite the documented immutable deep-copy
contract. Casting pixel dimensions to int32 could discard high bits.

CVPixelBufferCreateWithPlanarBytes remained a stub. Managed planar buffers
reported only plane zero's stride and exposed luma bytes as a descriptor through
GetBaseAddress. Ceiling division and alignment expressions could wrap near
SIZE_MAX. The IOSurface creation branch retained its requested allocation size
even after adopting the actual surface geometry. CVBufferCopyAttachments
returned an empty dictionary for no attachments and treated invalid modes as
local, contrary to its documented NULL result. Integration review then found
the CM bridge delegated directly to that newer CV copy API even though the CM
API specifies an empty dictionary. Its inherited tests correctly captured the
CM result and were retained unchanged.

## 3. Implemented

- Typed common-key, clean-aperture and presentation-dimension APIs, removing only
  their corresponding generic stubs. Public CM common-key names alias CV keys.
- A retryable shared immutable array of the eleven documented common keys.
  CreateForImageBuffer reads those keys through CVBufferCopyAttachment regardless
  of propagation mode, excludes unrelated objects, and includes pixel row bytes.
- Positive finite integral encoded dimensions are checked before int32
  conversion. Pixel buffers use their public subtype; the existing OpenGL image
  class uses codec zero. Other image classes remain outside this supported set.
- Video extensions must be dictionaries of property-list objects, then become
  immutable deep copies. A CFSet value is rejected with InvalidParameter;
  allocation/copy failure returns AllocationFailed. Audio-format creation is
  unchanged.
- Matching checks common-key equality and absence on either side, dimensions,
  subtype and an optional numeric BytesPerRow extension. The existing sample
  constructor already delegates to this public matcher, so it inherits the fix.
- Clean aperture respects the origin convention and signed center offsets;
  presentation dimensions apply aperture and pixel aspect ratio independently,
  changing width only for aspect ratio. Derived nonfinite/unrepresentable
  geometry falls back defensively to the encoded rectangle.
- Private checked layout arithmetic now serves actual managed allocation,
  external-plane validation and aggregate planar row coverage. Existing format
  tables and requested alignment policy are preserved.
- Caller-owned planar buffers copy address/geometry arrays, retain no ownership
  of the pixels, and invoke the supplied planar release callback once on final
  release with the original descriptor, size, count and copied plane addresses.
  Separate planes with NULL descriptor and zero contiguous size are supported.
- Managed planar buffers expose no fabricated descriptor; clients use locked
  plane getters. Whole-image row bytes cover all planes. IOSurface-backed size
  comes from IOSurfaceGetAllocSize after adopting actual surface geometry.
- Empty/invalid-mode CopyAttachments returns NULL. Empty propagation safely
  returns before calling CFRelease. Existing attachment ownership/lock machinery
  remains intact.
- The CM attachment bridge copies the public borrowed CVBufferGetAttachments
  view with the requested allocator, or creates an empty dictionary with it.
  Allocation failures remain NULL. Callers must serialize mutation around this
  borrowed-view copy; no concurrent-writer atomic snapshot is claimed. The
  inherited store-backed CM quirk and legacy assertions remain unchanged.

## 4. Files modified

Owned CoreMedia files:

- `src/frameworks/CoreMedia/include/CoreMedia/CMFormatDescription.h`
- `src/frameworks/CoreMedia/include/CoreMedia/CoreMedia.h`
- `src/frameworks/CoreMedia/src/CMCore.c`
- `src/frameworks/CoreMedia/src/CoreMedia.c`
- `src/frameworks/CoreMedia/src/CMAttachment.c` (root enum fixes preserved; this
  agent owns the final public-view snapshot correction)

Owned CoreVideo files:

- `src/frameworks/CoreVideo/include/CoreVideo/CVImageBuffer.h`
- `src/frameworks/CoreVideo/src/CVInternal.h`
- New `src/frameworks/CoreVideo/src/CVPixelBufferLayout.h`
- `src/frameworks/CoreVideo/src/CVPixelBuffer.c`
- `src/frameworks/CoreVideo/src/constants.c`

Original fixtures and documentation:

- `tests/maclinx/graphics/pixelmedia_contracts_host.c`
- `tests/maclinx/graphics/pixelmedia_contracts.c`
- `tests/maclinx/graphics/PIXELMEDIA.md`

Root owns CMake, guest manifest and complete framework links. Display-link
production/probe files belong to the audio engineer and were only reviewed.
No CMTime, GPU/codec backend, unrelated shared implementation or submodule was
edited. No commits were made by this agent.

## 5. Public references and provenance

All implementation and test logic is original. Expectations come from public
API contracts and independently calculated arithmetic/geometry. No restricted
Apple source, CoreCrypto, proprietary application/data, external implementation,
disassembly or instruction inspection was used. The public SDK header mirror
was used only to confirm public alias/declaration facts, not implementation.

- [CMVideoFormatDescriptionCreate](https://developer.apple.com/documentation/coremedia/cmvideoformatdescriptioncreate(allocator:codectype:width:height:extensions:formatdescriptionout:).md): property-list contents and deep copying.
- [CreateForImageBuffer](https://developer.apple.com/documentation/coremedia/cmvideoformatdescriptioncreateforimagebuffer(allocator:imagebuffer:formatdescriptionout:)): selected attachments and row bytes.
- [Common image keys](https://developer.apple.com/documentation/coremedia/cmvideoformatdescriptiongetextensionkeyscommonwithimagebuffers().md) and [matching](https://developer.apple.com/documentation/coremedia/cmvideoformatdescriptionmatchesimagebuffer(_:imagebuffer:)).
- [Clean aperture](https://developer.apple.com/documentation/coremedia/cmvideoformatdescriptiongetcleanaperture(_:originisattopleft:).md) and [presentation dimensions](https://developer.apple.com/documentation/coremedia/cmvideoformatdescriptiongetpresentationdimensions(_:usepixelaspectratio:usecleanaperture:).md).
- [Planar construction](https://developer.apple.com/documentation/corevideo/cvpixelbuffercreatewithplanarbytes(_:_:_:_:_:_:_:_:_:_:_:_:_:_:_:).md) and [release arguments](https://developer.apple.com/documentation/corevideo/cvpixelbufferreleaseplanarbytescallback).
- [Base address](https://developer.apple.com/documentation/corevideo/cvpixelbuffergetbaseaddress(_:).md), [row bytes](https://developer.apple.com/documentation/corevideo/cvpixelbuffergetbytesperrow(_:)) and [data size](https://developer.apple.com/documentation/corevideo/cvpixelbuffergetdatasize(_:).md).
- [CVPlanarComponentInfo](https://developer.apple.com/documentation/corevideo/cvplanarcomponentinfo): original descriptor fixture field encoding.
- [CMCopyDictionaryOfAttachments](https://developer.apple.com/documentation/coremedia/cmcopydictionaryofattachments(allocator:target:attachmentmode:).md): distinct empty-dictionary result, allocator and snapshot contract.
- [CopyAttachments](https://developer.apple.com/documentation/corevideo/cvbuffercopyattachments(_:_:).md) and [propagation](https://developer.apple.com/documentation/corevideo/cvbufferpropagateattachments(_:_:).md).
- [Apple QA1829](https://developer.apple.com/library/archive/qa/qa1829/_index.html): actual row padding must be respected.
- [Public Apple SDK header mirror](https://github.com/phracker/MacOSX-SDKs/blob/master/MacOSX10.9.sdk/System/Library/Frameworks/CoreMedia.framework/Versions/A/Headers/CMFormatDescription.h): common CM/CV aliases.

The new opaque key constants are used through their public symbols. Their exact
literal string-value compatibility is unmeasured, and no assertion pretends
otherwise. The four-byte ICC attachment is an opaque equality fixture, not a
valid color profile or color-management test.

## 6. Architectural decisions

Keep memory/layout/attachment ownership in CoreVideo. CoreMedia consumes public
CoreVideo getters and owned attachment copies instead of reading private buffer
storage. The CM dictionary bridge uses the documented borrowed CV view followed
by a requested-allocator copy, with mutation serialized by the caller. Keep video extension copying in the video constructor, so the audio
constructor is unaffected. Use CFPropertyList's documented deep-copy facility
rather than duplicating CoreFoundation ownership behavior.

The small private C helper is executed natively because its integer invariants
are independently testable and the production code actually calls it. CF object
semantics remain in a real public-API guest probe; there is no fake framework or
host CF adapter. Existing managed planes, pool behavior and attachment locking
were preserved rather than replaced wholesale. All CoreVideo objects must be
rebuilt after the private layout changes.

## 7. Commands executed

After sourcing `$CAMPAIGN/env.sh`:

```sh
gcc -std=c11 -Wall -Wextra -Werror -pedantic \
  tests/maclinx/graphics/pixelmedia_contracts_host.c \
  -o $CAMPAIGN/wave08-pixelmedia/layout-normal
$CAMPAIGN/wave08-pixelmedia/layout-normal
```

The sanitizer build adds `-g -O1 -fsanitize=address,undefined
-fno-omit-frame-pointer -fno-sanitize-recover=undefined`. Its run uses
`ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1`.

Each of the five changed production C files and the guest probe passed:

```sh
clang -target x86_64-apple-macos11.0 \
  -isysroot Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk \
  -std=c11 -fblocks -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 \
  -Wall -Wextra -Werror -Isrc/include -Isrc/frameworks/CoreServices/include \
  -c <source> -o <object>
llvm-readobj --file-header <original-object>
```

Commands used 45-second compile/run and 15-second metadata external deadlines.
Exact argument arrays, exit codes, logs and SHA256 hashes for all thirteen owned
source/doc files are in `campaign/wave08-pixelmedia/report.json`; individual
compile evidence is in `compile.json`. Root registered the native CMake target
`pixelmedia_layout` and guest probe `pixelmedia-contracts`.

## 8. Tests passed

Normal GCC 14.2.0 and ASan/UBSan runs both report:

```text
PASS pixelmedia-layout checks=80841 failures=0 scope=production-layout-helper-only
```

Independent small vectors include 10×4 packed rows, 33×17 subsampled planes,
padding between planes and non-power-of-two row alignment. The matrix covers
widths 1–33, heights 1–17, both 1×/2× subsampling axes, 1/2/4 bytes per element
and 1/3/16/64-byte row alignment. Boundary cases cover SIZE_MAX ceiling division,
row/total/alignment overflow, unchanged output on failed plane construction,
null/wrapping addresses and aggregate row rounding that would itself overflow.

All six actual Darwin translation units pass Clang 19.1.7 `-Werror`. LLVM
identifies x86_64 Mach-O relocatable objects:

| Source | Object bytes | SHA256 |
| --- | ---: | --- |
| CMCore.c | 35,696 | `1cbff562aa6dc7dacb78afdcef15a7e57f98a90edf6de8eaf24f9a7dbb41901e` |
| CoreMedia.c | 355,824 | `18357f6263659e0934afa71f5739eb9e58cf9b456aa7736bb0f94902bd287228` |
| CVPixelBuffer.c | 37,936 | `5840f09ca34405db258a86e89d4223eee90f95a91937eab16d3666f26825fccb` |
| constants.c | 9,832 | `57b30be0eed418afbbd587fe964d5f3e0452eab1d4337c5121affda87816d992` |
| CMAttachment.c | 6,496 | `97cf7904b9ca3e110cabc6cdf533d45ad87cfd36b430f4cc4e0d16ac28f72f22` |
| pixelmedia_contracts.c | 40,800 | `661a42376fc5f13cae4f25ed8179e16afcd3295e51f604865ac5e087b64a2549` |

Root reports complete CoreVideo/IOSurface/CoreMedia source compilation. The
complete CoreVideo link remains blocked by older lower-runtime APIs. The current
CPU source probe links after dead-stripping unused GPU paths. Those coordinator
stages do not establish executed guest behavior. The unchanged legacy attachment
probe also strict-compiles; its command/hash are recorded separately in
`attachment-review-compile.json`.

## 9. Tests failed

No final native, sanitizer, strict production/probe compile or diff whitespace
check failed. The first native build used an incorrect relative include depth;
it was corrected to the real helper path. Initial strict full-unit compilation
found inherited unused parameters: the unused private surface-layout argument
was removed, and the unused public/callback parameters were explicitly marked
unused. No warning was suppressed and no test was weakened. LeakSanitizer was
not enabled; ASan/UBSan reported no finding in executed helper cases.

## 10. Tests not executed

The guest probe has not executed. No actual CF retention/deallocation callback,
CoreMedia matcher, deep-copy behavior, wrapped pixel buffer, IOSurface lifecycle,
live OpenGL/Metal/GPU, compositor, codec, capture or presentation assertion ran.
No Apple macOS behavioral comparison occurred. Compilation and helper execution
do not imply framework semantics or guest compatibility. CopyAttachment(s) are
newer public APIs available in current Maclinx; the macOS 11 deployment-target
flag is not a promise of Apple macOS 11 availability for those calls.

## 11. Regressions resolved and independent review

Resolved incomplete image matching, omitted local common keys/stride, unrelated
attachment copying, shallow video extensions, the three generic stubs, planar
constructor absence, misleading planar base/row getters and checked-arithmetic
failures. CopyAttachments now follows its documented empty/invalid-mode result,
and empty propagation safely handles that result. Integration review caught the
different CM empty-result contract before the gate. The bridge now preserves CM
empty dictionaries and requested allocator behavior without masking failures.
Original guest assertions cover empty CM versus CV, mutation-after-copy
independence and a rejecting allocator for both empty and nonempty sources;
these compile but have not run. The legacy attachment test was not weakened.

The audio engineer reviewed external-plane ownership, copied arrays and checked
spans. They found finite metadata could overflow a derived clean-aperture
coordinate; the final implementation checks the derived result/CGFloat range,
and the guest probe includes the extreme case. Common-key initialization was
also changed to retry after allocation failure. They subsequently verified both
source corrections. No runtime claim is attached to that review.

This agent's reciprocal read-only review found the inherited display-link
zero-latency claim despite unknown device latency. The audio owner changed it
to the documented indefinite result. Detailed review and residual timestamp
issues are in `campaign/wave08-dsp-review.md`.

## 12. Remaining limitations

Only the existing uncompressed planar formats 420v, 420f, 422v, 422f and y420 are
accepted by the new external wrapper. The guest fixture directly exercises 420v;
the other table entries do not have runtime evidence. Actual memory extents and
caller retention of supplied pixel allocations remain caller responsibilities.
No hidden descriptor, IOSurface or hardware capability is synthesized.

CoreMedia supports the eleven documented common keys, ordinary aperture/aspect
values and the two current image classes described above. Rational aperture
extensions, additional modern image classes/HDR matching, literal key-string
compatibility and dynamic concurrent attachment mutation are unqualified.
Individual attachment values are safely retained while copied/compared, but
multiple keys are not an atomic all-keys snapshot against concurrent writers.
Invalid metadata fallback is defensive policy, not a claimed undocumented quirk.

The preserved attachment machinery still needs broader OOM, borrowed-dictionary
aliasing and setter-invalid-input coverage. The rejecting-allocator regression
is compiled guest coverage only. CM borrowed-view copying requires serialized
mutation. The store-backed CM NULL-versus-empty quirk was explicitly preserved
and remains separate from the corrected CV-buffer bridge. Existing CVImageBufferGetCleanRect's
own malformed-metadata cases are not qualified by the new CM derived-bound check.
The common-key cache's allocation retry is source-reviewed, not fault-injected.
No 32-bit guest/ABI execution was performed. No realtime allocation or latency
guarantee follows from the private arithmetic tests.

## 13. Dependencies blocking further progress

No targeted source-SDK compile blocker remains. Running the public contracts
needs a working matching Maclinx guest and complete rebuilt CoreVideo/CoreMedia
libraries. Root's current-library/older-lower-dependency link lane remains useful
but cannot remove the launcher/runtime blocker. GPU/display tests additionally
need the corresponding usable graphics session and hardware/native backends.
Literal string comparisons and undocumented malformed-input details require
appropriate public evidence or authorized black-box observations.

## 14. Next-wave assignments

Keep CMTime and clock conversion for Wave 09. Preserve source-backed/native-helper
and actual guest lanes independently. Future image work should execute this
public probe first, then qualify the remaining format table, allocation failure,
concurrent mutation and IOSurface paths before expanding GPU or color claims.
The display-link review identifies version/range handling for a later explicit
clock-focused correction. Studio can use the corrected public geometry/matching
surface once the complete frameworks are integrated.

## 15. How to continue

Production sources and the guest probe are frozen after the final empty-copy
and CM bridge corrections. Root owns commits and the complete framework/probe link. Recompile
every CoreVideo translation unit because its private buffer layout changed; do
not mix stale object files. Keep the final source hashes in
`campaign/wave08-pixelmedia/report.json` aligned with the coordinator's link.

When the matching guest becomes available, run `pixelmedia-contracts` through
the bounded guest runner, require its real success marker and exit code, and
retain failures. The native `pixelmedia_layout` target remains independently
useful but is not a substitute for that execution. `PIXELMEDIA.md` contains the
public contract/provenance details and fixture scope; the separate review note
records cross-owner findings without changing their files.
