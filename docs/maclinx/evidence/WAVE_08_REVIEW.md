# Wave 08 independent reviews

## Display-link review by the DSP engineer

The DSP engineer reviewed the current lifecycle/state-publication diff and the
original guest probe read-only. No new lifetime defect was found in the edited
Start/Stop paths. The existing generation checks, inCallback exclusion and
worker-owned LinkState retain preserve self-stop and final release.

Review identified the inherited definite-zero device-latency result as
unsupported by this software backend. Apple explicitly allows an indefinite
result for CVDisplayLinkGetOutputVideoLatency. The audio engineer corrected the
function to preserve kCVTimeIsIndefinite and added a current-Maclinx-backend
assertion. This is not a claim that every platform must return indefinite.

Reference: https://developer.apple.com/documentation/corevideo/cvdisplaylinkgetoutputvideolatency(_:).md

The reviewer also identified two existing timing limitations: GetCurrentTime
does not validate a caller's unsupported timestamp version, and TranslateTime
can wrap its seconds-to-nanoseconds arithmetic for extreme timestamps. These are
documented residuals, outside the bounded lifecycle correction.

## CoreVideo/CoreMedia review by the audio engineer

Reviewed the new external-planar constructor, finalizer and getters in
CVPixelBuffer.c; the shared layout arithmetic and CVInternal storage; and the
video-format-description changes in CMCore.c. No edits were made to DSP-owned
files and CMTime was not reviewed.

The copied plane-address array does not retain the caller's array storage.
Successful external buffers preserve the original descriptor/data size and
release context, and invoke the supplied release callback once at final release.
Failed validation occurs before callback ownership is installed. Plane span,
stride, alignment and aggregate arithmetic use checked operations. The changed
descriptor-or-NULL planar base address and whole-image row-byte semantics match
the public documentation. No blocking new ownership defect was found.

One concrete derived-geometry defect was sent to the owner: finite clean-aperture
width DBL_MAX and horizontal offset -DBL_MAX pass individual finiteness checks,
but their combined CGRect origin overflows to negative infinity. The owner
reports a final-coordinate/CGFloat representability check with encoded-rectangle
fallback and an original extreme-input guest vector. A separate transient
allocation-recovery issue in the dispatch_once common-key cache was reported;
the owner replaced it with retryable initialization.

References:

- https://developer.apple.com/documentation/corevideo/cvpixelbuffercreatewithplanarbytes(_:_:_:_:_:_:_:_:_:_:_:_:_:_:_:).md
- https://developer.apple.com/documentation/corevideo/cvpixelbuffergetbaseaddress(_:).md
- https://developer.apple.com/documentation/corevideo/cvpixelbuffergetbytesperrow(_:).md
- https://developer.apple.com/documentation/coremedia/cmvideoformatdescriptioncreate(allocator:codectype:width:height:extensions:formatdescriptionout:).md
- https://developer.apple.com/documentation/coremedia/cmvideoformatdescriptiongetcleanaperture(_:originisattopleft:).md

These are source/contract review findings. No guest or display execution is
inferred from strict compilation or framework linkage.


# Wave 08 independent display-link review

## Scope and method

Read the complete current CVDisplayLink.mm lifetime/thread path, its diff, public
header changes and `tests/maclinx/graphics/displaylink_contracts.cpp`. This was a
read-only review; the audio engineer owns those files. Public Apple API pages
supplied the comparison contract. No guest, display or device behavior was
executed during this review.

## Findings and resolution

1. **Unknown latency reported as valid zero.** The inherited
   CVDisplayLinkGetOutputVideoLatency implementation cleared the indefinite flag
   despite having no device latency observation. Apple's public contract
   explicitly permits an indefinite value. Reported this to the audio engineer
   and root. The audio owner changed the software backend to preserve
   kCVTimeIsIndefinite and added a guest regression. Their final strict compilation
   passes; execution is still pending. Source:
   https://developer.apple.com/documentation/corevideo/cvdisplaylinkgetoutputvideolatency(_:)

2. **Timestamp version validation remains incomplete.** GetCurrentTime fills
   version zero without checking the caller's requested version. Apple's public
   page requires the caller to initialize the version field. This was reported as
   a residual rather than broadened into an unqualified clock implementation.
   Source: https://developer.apple.com/documentation/corevideo/cvdisplaylinkgetcurrenttime(_:_:)

3. **Large time translation can overflow.** The inherited TranslateTime path
   multiplies whole seconds by 1e9 without a representability check. A large
   positive int64 videoTime at scale 1 can wrap unsigned arithmetic and produce a
   misleading successful translation. Tick conversions have related range
   limitations. The audio owner retained this explicit limitation for a later
   clock-focused change; the present lifecycle gate is not time-conversion
   qualification.

## Lifetime assessment

No new lifetime or race defect was identified in the edited start/stop/state
publication paths. A detached pump holds a separate LinkState reference; the
generation guard prevents a retired pump from resuming delivery, and inCallback
serializes overlapping generations. External stop waits for an active callback;
self-stop does not join its own thread. The public link's finalizer can detach
the link while the retained state lets the pump finish. Handler snapshots keep
an active block alive through replacement, and the explicit old-handler release
runs outside the state mutex. Display ID and corresponding software period are
published together under the existing mutex after external display queries.

These conclusions are source review, not a proof of all schedules. Concurrent
new Start during another Stop and caller disposal without ownership still need
their own documented synchronization policy; the probe does not establish a
universal no-callback-after-stop guarantee in the presence of a concurrent
restart. The test's self-stop, retained-handler/reentrant-destructor and
last-release scenarios are meaningful, but remain unexecuted in a real guest.
The bounded waits and 35-second process watchdog bound failure reporting
without claiming hardware refresh or presentation accuracy.

## Reciprocal review

The audio engineer reviewed this agent's image-buffer work and identified
derived clean-aperture coordinate overflow from finite extreme inputs. The
implementation now checks the derived values and CGFloat bounds; the guest probe
contains an independent extreme case. Common-key creation also became retryable
after allocation failure. The audio engineer subsequently verified both source
corrections in `campaign/wave08-audio-review.md`.


# Wave 08 integration review: different empty attachment-copy contracts

## Conclusion

The inherited **CVPixelBuffer expectations in tests/src/coremedia_attachments.c
are correct for CMCopyDictionaryOfAttachments** and must remain intact. The newer
CVBufferCopyAttachments function has a different documented empty result. The
Wave 08 correction to CoreVideo exposed a regression in the existing direct
CoreMedia-to-CoreVideo delegation; changing the test to accept NULL would hide
that regression.

## Primary contract evidence

Apple's current CMCopyDictionaryOfAttachments page specifies an empty dictionary
when the requested attachments are absent, and NULL for an invalid mode. Its
discussion compares the result to CVBufferGetAttachments while requiring a
snapshot that does not reflect later changes.

https://developer.apple.com/documentation/coremedia/cmcopydictionaryofattachments(allocator:target:attachmentmode:).md

Apple's newer CVBufferCopyAttachments page instead specifies NULL for absent
attachments as well as invalid modes. A non-NULL result is owned by the caller.

https://developer.apple.com/documentation/corevideo/cvbuffercopyattachments(_:_:).md

These are separate public contracts. The older CM API must preserve its result
shape while consuming CoreVideo attachment state through its public interface.
The public pages were fetched during this review; no proprietary implementation
or binary was used.

## Existing assertion inventory

`tests/src/coremedia_attachments.c::test_bearer` verifies the CM result for a
CVPixelBuffer in three relevant states:

1. A newly created bearer has an empty dictionary.
2. Moving the only propagating key to local mode leaves an empty propagating
   dictionary.
3. Removing all attachments again yields an empty dictionary.

The test also preserves nonempty snapshots, propagation filtering, mode changes,
retention/removal and cross-API visibility. None of those assertions was changed
or weakened during this review. Its unguarded CFRelease(propagating) is valid
under the expected non-NULL empty-dictionary contract; fixing the assertion to
NULL without guarding that release would additionally introduce a test crash.

The adjacent source comment describes a historical store-backed quirk (NULL for
a never-created/removed store, empty after per-key removal) and then says a
CVPixelBuffer always supplies a dictionary. The latter statement is valid for
the **CM API**, but inaccurate as a claim about the newer CV copy API. That
distinction should be made explicit at the CM bridge. The store-backed NULL
quirk conflicts with the current CM public wording and is a separate preexisting
contract issue; this review does not silently erase its tests or evidence.

## Ownership and implementation guidance

Root supplied the typed enum bridge fixes, then delegated the final CM behavior
adjustment to this agent. The inherited test remains unchanged. Preserve the
different CM/CV results and respect the CM allocator parameter when producing
the dictionary snapshot. A NULL from CVBufferCopyAttachments can also represent
allocation failure, so blindly converting every NULL to an empty success must
not hide failure when nonempty state exists. The documented CVBufferGetAttachments
plus CF dictionary snapshot path is available; any chosen concurrent-mutation
or allocation-failure policy needs explicit scope.

The unchanged inherited test was strict-compiled against the actual source SDK.
Exact command, source/object hashes and result are recorded in
`campaign/wave08-pixelmedia/attachment-review-compile.json`. It has not executed
in a guest. The final bridge correction and its validation are recorded below and in the
Wave 08 integration evidence.


## Final correction and regression coverage

CMAttachment.c now obtains the public CVBufferGetAttachments view. When present,
CFDictionaryCreateCopy uses the requested CM allocator; when absent,
CFDictionaryCreate produces an empty dictionary with that allocator. A failure
from either CF operation remains NULL. This does not convert an ambiguous NULL
from CVBufferCopyAttachments into empty success and uses no private cross-
framework helper. Attachment mutation must be serialized by the caller while
the borrowed view is copied; no atomic snapshot against concurrent CV writers
is claimed. Root's typed enum bridge fixes and the existing store-backed quirk
are preserved.

The original pixelmedia guest probe now compares empty CM and CV results,
checks snapshot independence after setting/removing the source attachment, and
uses a real rejecting CFAllocator context for empty and nonempty CM copies.
Both must return NULL after the allocator is invoked. Those assertions have
strict-compiled but have not executed in a guest. Existing legacy assertions
remain byte-identical: SHA256
`bdb7f0f59fd2e55fbc687bbe20418a83f47305bd3b72cedc5452b4c8d8136d5e`.

Final Clang 19.1.7 source-SDK C11/blocks x86_64-apple-macos11.0 compilation with
-Wall -Wextra -Werror passed. LLVM identifies Mach-O relocatable objects:

| Source | Object bytes | SHA256 |
| --- | ---: | --- |
| CMAttachment.c | 6,496 | `97cf7904b9ca3e110cabc6cdf533d45ad87cfd36b430f4cc4e0d16ac28f72f22` |
| pixelmedia_contracts.c | 40,800 | `661a42376fc5f13cae4f25ed8179e16afcd3295e51f604865ac5e087b64a2549` |
| unchanged coremedia_attachments.c | 9,864 | `be633ce3f2983ce40aebe29db3d6a64177e4362b6fb7594737ff25dd785d397c` |

Exact command arrays, logs, source hashes and final object hashes are in
`campaign/wave08-pixelmedia/compile.json` and
`attachment-review-compile.json`. No guest/runtime result is inferred from
compilation. The full report is `campaign/wave08-dsp.md`.
