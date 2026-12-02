# Pixel buffers and video format descriptions

These are original CoreVideo/CoreMedia contract fixtures. The native executable
runs only the actual private layout arithmetic. The Darwin executable calls the
real public frameworks. Compiling or linking that executable does not execute
its assertions and does not establish graphics, GPU or codec operation.

## The two test lanes

`pixelmedia_contracts_host.c` includes the production
`src/frameworks/CoreVideo/src/CVPixelBufferLayout.h` directly. It checks integer
addition, multiplication, ceiling division, alignment, managed-plane layout,
external-plane validation and aggregate planar row coverage. Independent small
integer calculations and explicit SIZE_MAX/UINTPTR_MAX boundary vectors provide
the expectations. No substitute CoreFoundation or CoreVideo implementation is
used. Normal and ASan/UBSan runs pass 80,841 checks.

```sh
gcc -std=c11 -Wall -Wextra -Werror -pedantic \
  tests/maclinx/graphics/pixelmedia_contracts_host.c -o /tmp/pixelmedia-layout
/tmp/pixelmedia-layout
```

The instrumented build adds `-g -O1 -fsanitize=address,undefined
-fno-omit-frame-pointer -fno-sanitize-recover=undefined`. The recorded run uses
`ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1`.

`pixelmedia_contracts.c` requires a functioning guest and current CoreVideo,
CoreMedia and CoreFoundation libraries. It covers:

- Packed allocation geometry, padded rows, lock/use/unlock and CF identity.
- Managed bi-planar geometry and whole-image row coverage.
- Caller-owned contiguous and separate plane allocations, copied input arrays,
  plane getters, retained ownership and exact final-release callback arguments.
- Invalid plane counts, subsampling geometry, short rows, null addresses and
  insufficient declared contiguous size.
- Attachment retention, movement between modes, copied dictionaries, propagation
  filtering, empty/invalid-mode copies and finalizers that reenter CVBuffer APIs.
- Different empty CM/CV copy results, snapshot independence after source mutation,
  and CM allocation failure using a caller-supplied rejecting allocator.
- All eleven documented common image keys in both propagation modes, missing
  values on either side, changed values and exclusion of unrelated attachments.
- Deep copying of nested mutable dictionaries and mutable CFData, plus rejection
  of a CFSet extension value that is outside the documented property-list types.
- Row-stride mismatch, incorrect dimensions/pixel subtype, invalid stride values
  and matching enforcement through CMSampleBufferCreateReadyWithImageBuffer.
- Independent clean-aperture origin/aspect-ratio vectors and a finite-extreme
  metadata regression that otherwise produces an infinite derived coordinate.
- A sample buffer retaining its image and format until its final release.

The four-byte value attached under the ICC key is an original opaque comparison
fixture. No valid ICC profile, color conversion or profile parser is claimed.
The tiny planar descriptor consists of independently encoded public offset and
row-byte fields; it contains no copied image or external fixture.

The guest program prints `PASS pixelmedia-contracts ... scope=guest-public-api`
only after its assertions actually execute. No guest run has occurred in this
wave. Both native and guest tests use explicit checks, independent of NDEBUG.

## Production behavior covered by this change

CoreMedia obtains image dimensions and attachments through public CoreVideo
entry points. Its common-key getter exposes the eleven keys listed by Apple's
public documentation. Corresponding CM names alias CV constants, as in the
public SDK declarations. The newly declared CV field-count, field-detail and ICC
keys and the CM row-byte key are opaque CFString constants; literal string-value
compatibility has not been measured and is not asserted by these tests.

CreateForImageBuffer includes common keys from either propagation mode and the
pixel-buffer row stride. It excludes unrelated attachments. Video format
creation validates property-list contents and uses an immutable deep copy.
Invalid property-list values return InvalidParameter; copy/allocation failures
return AllocationFailed. The audio-format creation path is unchanged.

Matching compares dimensions, subtype and the common keys, including absence on
either side. When a pixel format description contains BytesPerRow, its numeric
value must match the public CoreVideo getter. A manually created description
without that optional extension imposes no row constraint. Sample-buffer
creation inherits the corrected validation through the existing public matcher.
The current image classes supported here are CVPixelBuffer and the existing
CVOpenGLTexture class; no new texture/hardware implementation is introduced.

The clean-aperture getter uses the centered aperture and signed offsets, with
the requested origin convention. Presentation dimensions apply aperture when
requested and pixel aspect ratio to width only. Invalid/nonfinite geometry is
defensively ignored in favor of the encoded rectangle; that fallback is not
claimed as a measured undocumented Apple quirk. Rational aperture extensions
are outside this subset. Common-key array allocation can retry after failure.

CoreVideo's existing managed allocator keeps its format table and alignment
policy, but checked arithmetic prevents ceiling/alignment/size wraparound. The
aggregate row-byte value covers every plane and the declared contiguous span.
Plane-specific row strides remain unchanged. Managed planar storage has no
CVPlanarComponentInfo descriptor, so its generic base address is NULL; the plane
base-address functions provide the pixels while locked. IOSurface-backed sizes
come from the actual IOSurface allocation rather than the prior requested size.

CreateWithPlanarBytes now supports the existing uncompressed planar format
table: 420v, 420f, 422v, 422f and y420. Geometry and declared spans are checked
before object allocation. Address/geometry arrays are copied; pixel bytes stay
owned by the caller. A supplied descriptor pointer and data size are preserved,
and the release callback receives those arguments plus the copied plane
addresses exactly once at final release. A NULL descriptor and zero contiguous
size are supported for separate plane allocations. These input pointers are not
dereferenced during construction; actual allocation lengths remain the caller's
responsibility. No IOSurface is invented for external bytes.

CVBufferCopyAttachments returns NULL for no matching attachments or an invalid
mode, including after removal. Propagating from an empty buffer is a safe no-op.
The existing attachment dictionaries, lock and deferred-release mechanism are
preserved. Other attachment setter aliasing/allocation-failure behavior is not
qualified by this wave.

CMCopyDictionaryOfAttachments has a different documented empty result: an empty
dictionary. Its CV-buffer bridge reads the public CVBufferGetAttachments view,
then copies with the requested allocator or creates an empty dictionary with
that allocator when the view is absent. Allocation failure remains NULL. The
caller must serialize attachment mutation around this borrowed-view copy; no
atomic snapshot against concurrent CV writers is claimed. The inherited
store-backed CM empty-state quirk is unchanged and remains a separate issue.
The existing `tests/src/coremedia_attachments.c` assertions were preserved.

## Compilation and evidence boundaries

Clang 19.1.7 compiled CMCore.c, CoreMedia.c, CMAttachment.c, CVPixelBuffer.c,
constants.c and the
guest probe with the actual source SDK, x86_64-apple-macos11.0, C11, blocks and
`-Wall -Wextra -Werror`. LLVM metadata identifies real Mach-O objects. The new
private buffer fields require rebuilding all CoreVideo translation units; root
owns the complete framework link. Do not mix old object files that assume the
previous private layout with the updated buffer implementation.

The newer CVBufferCopyAttachment(s) entry points used by these sources are
present in current Maclinx CoreVideo. Apple's public availability for the Copy
APIs starts at macOS 12; a macOS 11 Mach-O deployment target here is a toolchain
setting, not a promise that this probe runs against an Apple macOS 11 framework.

No CF ownership assertion, release callback, image format matcher, guest plane
allocation, live IOSurface/GPU, display session, physical presentation or codec
path has executed. Native helper passes do not remove that limitation. Current
framework links over identified older Darling lower dependencies, when supplied
by the coordinator, remain a separate stage from a working guest.

## Public references and provenance

Sources and vectors were written independently from the public contracts. No
external implementation, restricted Apple source, CoreCrypto, proprietary
application, image asset, disassembly or instruction inspection was used.

- [CMVideoFormatDescriptionCreate](https://developer.apple.com/documentation/coremedia/cmvideoformatdescriptioncreate(allocator:codectype:width:height:extensions:formatdescriptionout:).md): property-list value types and deep copying.
- [CreateForImageBuffer](https://developer.apple.com/documentation/coremedia/cmvideoformatdescriptioncreateforimagebuffer(allocator:imagebuffer:formatdescriptionout:)): selected image attachments and row bytes.
- [Common image keys](https://developer.apple.com/documentation/coremedia/cmvideoformatdescriptiongetextensionkeyscommonwithimagebuffers().md): key list and matching requirements.
- [MatchesImageBuffer](https://developer.apple.com/documentation/coremedia/cmvideoformatdescriptionmatchesimagebuffer(_:imagebuffer:)): absence/value and stride matching.
- [Clean aperture](https://developer.apple.com/documentation/coremedia/cmvideoformatdescriptiongetcleanaperture(_:originisattopleft:).md) and [presentation dimensions](https://developer.apple.com/documentation/coremedia/cmvideoformatdescriptiongetpresentationdimensions(_:usepixelaspectratio:usecleanaperture:).md).
- [CreateWithPlanarBytes](https://developer.apple.com/documentation/corevideo/cvpixelbuffercreatewithplanarbytes(_:_:_:_:_:_:_:_:_:_:_:_:_:_:_:).md) and [planar release callback](https://developer.apple.com/documentation/corevideo/cvpixelbufferreleaseplanarbytescallback).
- [Bytes per row](https://developer.apple.com/documentation/corevideo/cvpixelbuffergetbytesperrow(_:)), [base address](https://developer.apple.com/documentation/corevideo/cvpixelbuffergetbaseaddress(_:).md), [data size](https://developer.apple.com/documentation/corevideo/cvpixelbuffergetdatasize(_:).md) and [planar component fields](https://developer.apple.com/documentation/corevideo/cvplanarcomponentinfo).
- [Apple QA1829](https://developer.apple.com/library/archive/qa/qa1829/_index.html): callers must account for actual row padding.
- [CMCopyDictionaryOfAttachments](https://developer.apple.com/documentation/coremedia/cmcopydictionaryofattachments(allocator:target:attachmentmode:).md): empty dictionary, requested allocator and snapshot semantics.
- [CopyAttachments](https://developer.apple.com/documentation/corevideo/cvbuffercopyattachments(_:_:).md), [CopyAttachment](https://developer.apple.com/documentation/corevideo/cvbuffercopyattachment(_:_:_:)) and [PropagateAttachments](https://developer.apple.com/documentation/corevideo/cvbufferpropagateattachments(_:_:).md).
- [Public Apple SDK header, mirrored by phracker](https://github.com/phracker/MacOSX-SDKs/blob/master/MacOSX10.9.sdk/System/Library/Frameworks/CoreMedia.framework/Versions/A/Headers/CMFormatDescription.h): public alias/declaration facts only; no implementation code or documentation prose copied.
