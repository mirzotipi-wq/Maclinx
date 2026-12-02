/* Original public CoreVideo/CoreMedia contracts. This executable must run in
 * a real guest; compiling or linking it does not execute these assertions. */
#include <CoreVideo/CoreVideo.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreFoundation/CoreFoundation.h>
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks, failures;
static int check(int condition, const char* expression, int line)
{
	++checks;
	if (!condition) {
		++failures;
		fprintf(stderr, "line %d: %s\n", line, expression);
	}
	return condition;
}
#define CHECK(expression) check(!!(expression), #expression, __LINE__)
#define REQUIRE(expression) do { if (!CHECK(expression)) return; } while (0)

static CFMutableDictionaryRef dictionary(void)
{
	return CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
}

static void number(CFMutableDictionaryRef target, CFStringRef key, double value)
{
	CFNumberRef item = CFNumberCreate(NULL, kCFNumberDoubleType, &value);
	REQUIRE(item != NULL);
	CFDictionarySetValue(target, key, item);
	CFRelease(item);
}

static CVPixelBufferRef owned(size_t width, size_t height, OSType format)
{
	CVPixelBufferRef result = NULL;
	CHECK(CVPixelBufferCreate(NULL, width, height, format, NULL, &result) == kCVReturnSuccess);
	return result;
}

struct BytesOwner {
	const void* expected;
	unsigned calls;
	CVBufferRef reenter;
};

static void release_bytes(void* context, const void* address)
{
	struct BytesOwner* owner = context;
	CHECK(address == owner->expected);
	CHECK(++owner->calls == 1);
	if (owner->reenter)
		CVBufferSetAttachment(owner->reenter, CFSTR("original.release.callback"),
			kCFBooleanTrue, kCVAttachmentMode_ShouldPropagate);
	if (owner->calls == 1)
		free((void*)address);
}

static void* reject_allocation(CFIndex size, CFOptionFlags hint, void* context)
{
	(void)size;
	(void)hint;
	++*(unsigned*)context;
	return NULL;
}

static void attachment_bridge_contracts(void)
{
	CVPixelBufferRef image = owned(1, 1, kCVPixelFormatType_32BGRA);
	REQUIRE(image != NULL);
	CHECK(CVBufferCopyAttachments(image, kCVAttachmentMode_ShouldPropagate) == NULL);
	CFDictionaryRef empty = CMCopyDictionaryOfAttachments(NULL, image, kCMAttachmentMode_ShouldPropagate);
	REQUIRE(empty != NULL);
	CHECK(CFDictionaryGetCount(empty) == 0);
	CFRelease(empty);

	unsigned attempts = 0;
	CFAllocatorContext context = {0};
	context.info = &attempts;
	context.allocate = reject_allocation;
	CFAllocatorRef rejecting = CFAllocatorCreate(NULL, &context);
	REQUIRE(rejecting != NULL);
	// Creating an empty CM result must still honor the caller's allocator.
	CFDictionaryRef failed = CMCopyDictionaryOfAttachments(rejecting, image, kCMAttachmentMode_ShouldPropagate);
	CHECK(failed == NULL && attempts > 0);
	if (failed)
		CFRelease(failed);

	CFStringRef key = CFSTR("original.bridge.snapshot");
	CVBufferSetAttachment(image, key, CFSTR("before"), kCVAttachmentMode_ShouldPropagate);
	CFDictionaryRef snapshot = CMCopyDictionaryOfAttachments(NULL, image, kCMAttachmentMode_ShouldPropagate);
	REQUIRE(snapshot != NULL);
	CFTypeRef value = CFDictionaryGetValue(snapshot, key);
	CHECK(value && CFEqual(value, CFSTR("before")));
	attempts = 0;
	failed = CMCopyDictionaryOfAttachments(rejecting, image, kCMAttachmentMode_ShouldPropagate);
	CHECK(failed == NULL && attempts > 0);
	if (failed)
		CFRelease(failed);
	CVBufferSetAttachment(image, key, CFSTR("after"), kCVAttachmentMode_ShouldPropagate);
	value = CFDictionaryGetValue(snapshot, key);
	CHECK(value && CFEqual(value, CFSTR("before")));
	CVBufferRemoveAllAttachments(image);
	CHECK(CVBufferCopyAttachments(image, kCVAttachmentMode_ShouldPropagate) == NULL);
	empty = CMCopyDictionaryOfAttachments(NULL, image, kCMAttachmentMode_ShouldPropagate);
	REQUIRE(empty != NULL);
	CHECK(CFDictionaryGetCount(empty) == 0);
	value = CFDictionaryGetValue(snapshot, key);
	CHECK(value && CFEqual(value, CFSTR("before")));
	CHECK(CMCopyDictionaryOfAttachments(NULL, image, (CMAttachmentMode)99) == NULL);
	CFRelease(empty);
	CFRelease(snapshot);
	CFRelease(rejecting);
	CVPixelBufferRelease(image);
}

static void packed_and_attachment_contracts(void)
{
	CVPixelBufferRef image = owned(10, 7, kCVPixelFormatType_32BGRA);
	CVPixelBufferRef target = owned(10, 7, kCVPixelFormatType_32BGRA);
	REQUIRE(image && target);
	CHECK(CVBufferCopyAttachments(image, kCVAttachmentMode_ShouldPropagate) == NULL);
	CHECK(CVBufferCopyAttachments(image, kCVAttachmentMode_ShouldNotPropagate) == NULL);
	CHECK(CVBufferCopyAttachments(image, (CVAttachmentMode)99) == NULL);
	CVBufferPropagateAttachments(image, target);
	CHECK(CFGetTypeID(image) == CVPixelBufferGetTypeID());
	CHECK(CVPixelBufferGetWidth(image) == 10 && CVPixelBufferGetHeight(image) == 7);
	CHECK(!CVPixelBufferIsPlanar(image) && CVPixelBufferGetPlaneCount(image) == 0);
	size_t stride = CVPixelBufferGetBytesPerRow(image), size = CVPixelBufferGetDataSize(image);
	REQUIRE(stride >= 40 && size >= stride * 7);
	REQUIRE(CVPixelBufferLockBaseAddress(image, 0) == kCVReturnSuccess);
	uint8_t* pixels = CVPixelBufferGetBaseAddress(image);
	REQUIRE(pixels != NULL);
	memset(pixels, 0xcd, size);
	for (size_t y = 0; y < 7; ++y)
		for (size_t x = 0; x < 40; ++x)
			pixels[y * stride + x] = (uint8_t)(x + 11 * y);
	for (size_t y = 0; y < 7; ++y) {
		for (size_t x = 0; x < 40; ++x)
			CHECK(pixels[y * stride + x] == (uint8_t)(x + 11 * y));
		for (size_t x = 40; x < stride; ++x)
			CHECK(pixels[y * stride + x] == 0xcd);
	}
	CHECK(CVPixelBufferUnlockBaseAddress(image, 0) == kCVReturnSuccess);

	CFMutableStringRef value = CFStringCreateMutableCopy(NULL, 0, CFSTR("original attachment"));
	REQUIRE(value != NULL);
	CVBufferSetAttachment(image, CFSTR("original.propagated"), value, kCVAttachmentMode_ShouldPropagate);
	CFRelease(value);
	CVAttachmentMode mode = kCVAttachmentMode_ShouldNotPropagate;
	CFTypeRef borrowed = CVBufferGetAttachment(image, CFSTR("original.propagated"), &mode);
	REQUIRE(borrowed && CFEqual(borrowed, CFSTR("original attachment")));
	CHECK(mode == kCVAttachmentMode_ShouldPropagate);
	// Moving a borrowed value between modes must retain it before removing it.
	CVBufferSetAttachment(image, CFSTR("original.propagated"), borrowed, kCVAttachmentMode_ShouldNotPropagate);
	CFTypeRef copy = CVBufferCopyAttachment(image, CFSTR("original.propagated"), &mode);
	REQUIRE(copy != NULL);
	CHECK(mode == kCVAttachmentMode_ShouldNotPropagate);
	CVBufferRemoveAttachment(image, CFSTR("original.propagated"));
	CHECK(CFEqual(copy, CFSTR("original attachment")));
	CVBufferSetAttachment(image, CFSTR("original.propagated"), copy, kCVAttachmentMode_ShouldPropagate);
	CFRelease(copy);
	CVBufferSetAttachment(image, CFSTR("original.local"), CFSTR("local"), kCVAttachmentMode_ShouldNotPropagate);
	CVBufferSetAttachment(target, CFSTR("original.existing"), kCFBooleanTrue, kCVAttachmentMode_ShouldPropagate);
	CFDictionaryRef snapshot = CVBufferCopyAttachments(image, kCVAttachmentMode_ShouldPropagate);
	REQUIRE(snapshot != NULL);
	CVBufferPropagateAttachments(image, target);
	CHECK(CVBufferGetAttachment(target, CFSTR("original.local"), NULL) == NULL);
	CHECK(CVBufferGetAttachment(target, CFSTR("original.existing"), NULL) == kCFBooleanTrue);
	CHECK(CFEqual(CVBufferGetAttachment(target, CFSTR("original.propagated"), NULL), CFSTR("original attachment")));
	CVBufferRemoveAllAttachments(image);
	CHECK(CVBufferCopyAttachments(image, kCVAttachmentMode_ShouldPropagate) == NULL);
	CHECK(CVBufferCopyAttachments(image, kCVAttachmentMode_ShouldNotPropagate) == NULL);
	CVBufferPropagateAttachments(image, target);
	CHECK(CVBufferGetAttachment(target, CFSTR("original.existing"), NULL) == kCFBooleanTrue);
	CHECK(CFDictionaryContainsKey(snapshot, CFSTR("original.propagated")));
	CFRelease(snapshot);

	struct BytesOwner owner = {malloc(4), 0, target};
	REQUIRE(owner.expected != NULL);
	CVPixelBufferRef attachment = NULL;
	REQUIRE(CVPixelBufferCreateWithBytes(NULL, 1, 1, kCVPixelFormatType_32BGRA,
		(void*)owner.expected, 4, release_bytes, &owner, NULL, &attachment) == kCVReturnSuccess);
	CVBufferSetAttachment(image, CFSTR("original.owned-buffer"), attachment, kCVAttachmentMode_ShouldPropagate);
	CVPixelBufferRelease(attachment);
	CHECK(owner.calls == 0);
	// Final attachment release reenters a CVBuffer API on another live buffer.
	CVBufferRemoveAttachment(image, CFSTR("original.owned-buffer"));
	CHECK(owner.calls == 1);
	CHECK(CVBufferGetAttachment(target, CFSTR("original.release.callback"), NULL) == kCFBooleanTrue);
	CVPixelBufferRelease(target);
	CVPixelBufferRelease(image);
}

struct PlanarOwner {
	void* descriptor;
	size_t size;
	void* addresses[2];
	unsigned calls;
};

static void release_planes(void* context, const void* descriptor, size_t size,
	size_t count, const void* addresses[])
{
	struct PlanarOwner* owner = context;
	CHECK(++owner->calls == 1);
	CHECK(descriptor == owner->descriptor && size == owner->size && count == 2);
	if (count == 2)
		CHECK(addresses[0] == owner->addresses[0] && addresses[1] == owner->addresses[1]);
	if (owner->calls == 1) {
		if (owner->descriptor)
			free(owner->descriptor);
		else {
			free(owner->addresses[0]);
			free(owner->addresses[1]);
		}
	}
}

static void big_endian32(uint8_t* bytes, uint32_t value)
{
	bytes[0] = (uint8_t)(value >> 24); bytes[1] = (uint8_t)(value >> 16);
	bytes[2] = (uint8_t)(value >> 8); bytes[3] = (uint8_t)value;
}

static void planar_contracts(void)
{
	CVPixelBufferRef managed = owned(33, 17, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange);
	REQUIRE(managed != NULL);
	CHECK(CVPixelBufferIsPlanar(managed) && CVPixelBufferGetPlaneCount(managed) == 2);
	CHECK(CVPixelBufferGetWidthOfPlane(managed, 0) == 33 && CVPixelBufferGetHeightOfPlane(managed, 0) == 17);
	CHECK(CVPixelBufferGetWidthOfPlane(managed, 1) == 17 && CVPixelBufferGetHeightOfPlane(managed, 1) == 9);
	CHECK(CVPixelBufferGetBytesPerRowOfPlane(managed, 0) >= 33);
	CHECK(CVPixelBufferGetBytesPerRowOfPlane(managed, 1) >= 34);
	size_t logical = CVPixelBufferGetBytesPerRowOfPlane(managed, 0) * 17
		+ CVPixelBufferGetBytesPerRowOfPlane(managed, 1) * 9;
	CHECK(CVPixelBufferGetBytesPerRow(managed) * 17 >= logical);
	CHECK(CVPixelBufferGetBytesPerRow(managed) * 17 >= CVPixelBufferGetDataSize(managed));
	REQUIRE(CVPixelBufferLockBaseAddress(managed, 0) == kCVReturnSuccess);
	// This implementation chooses the documented no-descriptor representation.
	CHECK(CVPixelBufferGetBaseAddress(managed) == NULL);
	CHECK(CVPixelBufferGetBaseAddressOfPlane(managed, 0) != NULL);
	CHECK(CVPixelBufferGetBaseAddressOfPlane(managed, 1) != NULL);
	CHECK(CVPixelBufferGetBaseAddressOfPlane(managed, 2) == NULL);
	CHECK(CVPixelBufferUnlockBaseAddress(managed, 0) == kCVReturnSuccess);
	CVPixelBufferRelease(managed);

	for (int contiguous = 0; contiguous <= 1; ++contiguous) {
		struct PlanarOwner owner = {0};
		if (contiguous) {
			owner.descriptor = calloc(1, 88); owner.size = 88;
			REQUIRE(owner.descriptor != NULL);
			uint8_t* data = owner.descriptor;
			// Two original CVPlanarComponentInfo records: signed offset and
			// unsigned rowBytes, each in the documented big-endian byte order.
			big_endian32(data, 16); big_endian32(data + 4, 8);
			big_endian32(data + 8, 64); big_endian32(data + 12, 8);
			owner.addresses[0] = data + 16; owner.addresses[1] = data + 64;
		} else {
			owner.addresses[0] = malloc(48); owner.addresses[1] = malloc(24);
			REQUIRE(owner.addresses[0] && owner.addresses[1]);
		}
		void* addresses[2] = {owner.addresses[0], owner.addresses[1]};
		size_t widths[2] = {8, 4}, heights[2] = {6, 3}, rows[2] = {8, 8};
		CVPixelBufferRef image = NULL;
		REQUIRE(CVPixelBufferCreateWithPlanarBytes(NULL, 8, 6, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange,
			owner.descriptor, owner.size, 2, addresses, widths, heights, rows,
			release_planes, &owner, NULL, &image) == kCVReturnSuccess);
		REQUIRE(image != NULL);
		addresses[0] = addresses[1] = NULL; widths[0] = heights[0] = rows[0] = 0;
		CHECK(CVPixelBufferGetDataSize(image) == owner.size);
		CHECK(CVPixelBufferGetBytesPerRow(image) * 6 >= 72);
		CHECK(CVPixelBufferGetBytesPerRow(image) * 6 >= owner.size);
		REQUIRE(CVPixelBufferLockBaseAddress(image, 0) == kCVReturnSuccess);
		CHECK(CVPixelBufferGetBaseAddress(image) == owner.descriptor);
		CHECK(CVPixelBufferGetBaseAddressOfPlane(image, 0) == owner.addresses[0]);
		CHECK(CVPixelBufferGetBaseAddressOfPlane(image, 1) == owner.addresses[1]);
		CHECK(CVPixelBufferGetWidthOfPlane(image, 0) == 8 && CVPixelBufferGetBytesPerRowOfPlane(image, 0) == 8);
		memset(CVPixelBufferGetBaseAddressOfPlane(image, 0), 0x31, 48);
		memset(CVPixelBufferGetBaseAddressOfPlane(image, 1), 0x72, 24);
		CHECK(CVPixelBufferUnlockBaseAddress(image, 0) == kCVReturnSuccess);
		CHECK(CVBufferRetain(image) == image && CVPixelBufferRetain(image) == image);
		CVPixelBufferRelease(image); CVBufferRelease(image);
		CHECK(owner.calls == 0);
		CFRelease(image);
		CHECK(owner.calls == 1);
	}

	uint8_t y[48], uv[24]; void* addresses[2] = {y, uv};
	size_t widths[2] = {8, 4}, heights[2] = {6, 3}, rows[2] = {8, 8};
	CVPixelBufferRef rejected = NULL;
	CHECK(CVPixelBufferCreateWithPlanarBytes(NULL, 8, 6, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange,
		NULL, 0, 1, addresses, widths, heights, rows, NULL, NULL, NULL, &rejected) == kCVReturnInvalidArgument);
	CHECK(rejected == NULL);
	rows[1] = 7;
	CHECK(CVPixelBufferCreateWithPlanarBytes(NULL, 8, 6, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange,
		NULL, 0, 2, addresses, widths, heights, rows, NULL, NULL, NULL, &rejected) == kCVReturnInvalidArgument);
	rows[1] = 8; widths[1] = 3;
	CHECK(CVPixelBufferCreateWithPlanarBytes(NULL, 8, 6, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange,
		NULL, 0, 2, addresses, widths, heights, rows, NULL, NULL, NULL, &rejected) == kCVReturnInvalidArgument);
	widths[1] = 4;
	CHECK(CVPixelBufferCreateWithPlanarBytes(NULL, 8, 6, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange,
		NULL, 71, 2, addresses, widths, heights, rows, NULL, NULL, NULL, &rejected) == kCVReturnInvalidArgument);
	CHECK(CVPixelBufferCreateWithPlanarBytes(NULL, 8, 6, kCVPixelFormatType_32BGRA,
		NULL, 0, 2, addresses, widths, heights, rows, NULL, NULL, NULL, &rejected) == kCVReturnInvalidPixelFormat);
	addresses[1] = NULL;
	CHECK(CVPixelBufferCreateWithPlanarBytes(NULL, 8, 6, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange,
		NULL, 0, 2, addresses, widths, heights, rows, NULL, NULL, NULL, &rejected) == kCVReturnInvalidArgument);
	CHECK(rejected == NULL);
}

static void metadata_and_geometry_contracts(void)
{
	CVPixelBufferRef image = owned(8, 6, kCVPixelFormatType_32BGRA);
	REQUIRE(image != NULL);
	CFMutableDictionaryRef aperture = dictionary(), aspect = dictionary();
	REQUIRE(aperture && aspect);
	number(aperture, kCVImageBufferCleanApertureWidthKey, 4);
	number(aperture, kCVImageBufferCleanApertureHeightKey, 2);
	number(aperture, kCVImageBufferCleanApertureHorizontalOffsetKey, 1);
	number(aperture, kCVImageBufferCleanApertureVerticalOffsetKey, 1);
	number(aspect, kCVImageBufferPixelAspectRatioHorizontalSpacingKey, 3);
	number(aspect, kCVImageBufferPixelAspectRatioVerticalSpacingKey, 2);
	int one = 1; double gammaValue = 2.2;
	CFNumberRef field = CFNumberCreate(NULL, kCFNumberIntType, &one);
	CFNumberRef gamma = CFNumberCreate(NULL, kCFNumberDoubleType, &gammaValue);
	CFMutableDataRef profile = CFDataCreateMutable(NULL, 0);
	REQUIRE(field && gamma && profile);
	const uint8_t originalBytes[] = {4, 9, 16, 25};
	CFDataAppendBytes(profile, originalBytes, sizeof(originalBytes));
	// These bytes are an original opaque equality fixture, not a parsed ICC profile.
	const void* keys[] = {kCVImageBufferCleanApertureKey, kCVImageBufferFieldCountKey,
		kCVImageBufferFieldDetailKey, kCVImageBufferPixelAspectRatioKey, kCVImageBufferColorPrimariesKey,
		kCVImageBufferTransferFunctionKey, kCVImageBufferGammaLevelKey, kCVImageBufferYCbCrMatrixKey,
		kCVImageBufferICCProfileKey, kCVImageBufferChromaLocationTopFieldKey, kCVImageBufferChromaLocationBottomFieldKey};
	const void* values[] = {aperture, field, CFSTR("TemporalTopFirst"), aspect,
		kCVImageBufferColorPrimaries_ITU_R_709_2, kCVImageBufferTransferFunction_ITU_R_709_2,
		gamma, kCVImageBufferYCbCrMatrix_ITU_R_709_2, profile,
		kCVImageBufferChromaLocation_Left, kCVImageBufferChromaLocation_Center};
	CFArrayRef common = CMVideoFormatDescriptionGetExtensionKeysCommonWithImageBuffers();
	REQUIRE(common && CFGetTypeID(common) == CFArrayGetTypeID());
	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
		CHECK(CFArrayContainsValue(common, CFRangeMake(0, CFArrayGetCount(common)), keys[i]));
		CVBufferSetAttachment(image, keys[i], values[i], i % 2
			? kCVAttachmentMode_ShouldPropagate : kCVAttachmentMode_ShouldNotPropagate);
	}
	const void* member = CFSTR("not a property-list object");
	CFSetRef nonPropertyList = CFSetCreate(NULL, &member, 1, &kCFTypeSetCallBacks);
	REQUIRE(nonPropertyList != NULL);
	CVBufferSetAttachment(image, CFSTR("original.unrelated"), nonPropertyList, kCVAttachmentMode_ShouldPropagate);
	CMVideoFormatDescriptionRef description = NULL;
	REQUIRE(CMVideoFormatDescriptionCreateForImageBuffer(NULL, image, &description) == noErr && description);
	CHECK(CMVideoFormatDescriptionMatchesImageBuffer(description, image));
	CHECK(CMFormatDescriptionGetExtension(description, CFSTR("original.unrelated")) == NULL);
	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
		CFTypeRef extension = CMFormatDescriptionGetExtension(description, keys[i]);
		CHECK(extension && CFEqual(extension, values[i]));
		CVBufferRemoveAttachment(image, keys[i]);
		CHECK(!CMVideoFormatDescriptionMatchesImageBuffer(description, image));
		CMVideoFormatDescriptionRef missing = NULL;
		REQUIRE(CMVideoFormatDescriptionCreateForImageBuffer(NULL, image, &missing) == noErr && missing);
		CVBufferSetAttachment(image, keys[i], values[i], kCVAttachmentMode_ShouldNotPropagate);
		CHECK(!CMVideoFormatDescriptionMatchesImageBuffer(missing, image));
		CHECK(CMVideoFormatDescriptionMatchesImageBuffer(description, image));
		CFRelease(missing);
	}
	CVBufferSetAttachment(image, kCVImageBufferColorPrimariesKey,
		kCVImageBufferColorPrimaries_SMPTE_C, kCVAttachmentMode_ShouldPropagate);
	CHECK(!CMVideoFormatDescriptionMatchesImageBuffer(description, image));
	CVBufferSetAttachment(image, kCVImageBufferColorPrimariesKey,
		kCVImageBufferColorPrimaries_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);

	CGRect top = CMVideoFormatDescriptionGetCleanAperture(description, true);
	CGRect bottom = CMVideoFormatDescriptionGetCleanAperture(description, false);
	CHECK(top.origin.x == 3 && top.origin.y == 1 && top.size.width == 4 && top.size.height == 2);
	CHECK(bottom.origin.x == 3 && bottom.origin.y == 3 && bottom.size.width == 4 && bottom.size.height == 2);
	CGRect cv = CVImageBufferGetCleanRect(image);
	CHECK(cv.origin.x == top.origin.x && cv.origin.y == top.origin.y && cv.size.width == top.size.width && cv.size.height == top.size.height);
	CGSize size = CMVideoFormatDescriptionGetPresentationDimensions(description, false, false);
	CHECK(size.width == 8 && size.height == 6);
	size = CMVideoFormatDescriptionGetPresentationDimensions(description, true, false);
	CHECK(size.width == 12 && size.height == 6);
	size = CMVideoFormatDescriptionGetPresentationDimensions(description, false, true);
	CHECK(size.width == 4 && size.height == 2);
	size = CMVideoFormatDescriptionGetPresentationDimensions(description, true, true);
	CHECK(size.width == 6 && size.height == 2);
	CMVideoDimensions encoded = CMVideoFormatDescriptionGetDimensions(description);
	CHECK(encoded.width == 8 && encoded.height == 6);

	number(aperture, kCVImageBufferCleanApertureWidthKey, 6);
	CHECK(CMVideoFormatDescriptionGetCleanAperture(description, true).size.width == 4);
	CHECK(!CMVideoFormatDescriptionMatchesImageBuffer(description, image));
	number(aperture, kCVImageBufferCleanApertureWidthKey, 4);
	CFDataGetMutableBytePtr(profile)[0] = 99;
	CFDataRef frozen = CMFormatDescriptionGetExtension(description, kCMFormatDescriptionExtension_ICCProfile);
	CHECK(frozen && CFDataGetBytePtr(frozen)[0] == 4);
	CHECK(!CMVideoFormatDescriptionMatchesImageBuffer(description, image));
	CFDataGetMutableBytePtr(profile)[0] = 4;
	CHECK(CMVideoFormatDescriptionMatchesImageBuffer(description, image));

	CFMutableDictionaryRef extensions = dictionary();
	REQUIRE(extensions != NULL);
	CFDictionarySetValue(extensions, CFSTR("original.invalid-value"), nonPropertyList);
	CMVideoFormatDescriptionRef invalid = NULL;
	CHECK(CMVideoFormatDescriptionCreate(NULL, kCVPixelFormatType_32BGRA, 8, 6, extensions, &invalid)
		== kCMFormatDescriptionError_InvalidParameter);
	CHECK(invalid == NULL);
	CFDictionaryRemoveAllValues(extensions);
	number(aperture, kCVImageBufferCleanApertureWidthKey, DBL_MAX);
	number(aperture, kCVImageBufferCleanApertureHorizontalOffsetKey, -DBL_MAX);
	CFDictionarySetValue(extensions, kCMFormatDescriptionExtension_CleanAperture, aperture);
	REQUIRE(CMVideoFormatDescriptionCreate(NULL, kCVPixelFormatType_32BGRA, 8, 6, extensions, &invalid) == noErr && invalid);
	CGRect finite = CMVideoFormatDescriptionGetCleanAperture(invalid, true);
	CHECK(isfinite(finite.origin.x) && isfinite(finite.origin.y) && isfinite(finite.size.width) && isfinite(finite.size.height));
	CHECK(finite.origin.x == 0 && finite.origin.y == 0 && finite.size.width == 8 && finite.size.height == 6);
	CFRelease(invalid); CFRelease(extensions); CFRelease(nonPropertyList);
	CFRelease(profile); CFRelease(gamma); CFRelease(field); CFRelease(aspect); CFRelease(aperture);
	CVPixelBufferRelease(image);
	CHECK(CMVideoFormatDescriptionGetCleanAperture(description, true).size.width == 4);
	CFRelease(description);
}

static void stride_and_sample_ownership(void)
{
	uint8_t pixelsA[192], pixelsB[288];
	CVPixelBufferRef a = NULL, b = NULL;
	REQUIRE(CVPixelBufferCreateWithBytes(NULL, 8, 6, kCVPixelFormatType_32BGRA,
		pixelsA, 32, NULL, NULL, NULL, &a) == kCVReturnSuccess);
	REQUIRE(CVPixelBufferCreateWithBytes(NULL, 8, 6, kCVPixelFormatType_32BGRA,
		pixelsB, 48, NULL, NULL, NULL, &b) == kCVReturnSuccess);
	CMVideoFormatDescriptionRef format = NULL;
	REQUIRE(CMVideoFormatDescriptionCreateForImageBuffer(NULL, a, &format) == noErr && format);
	CFNumberRef row = CMFormatDescriptionGetExtension(format, kCMFormatDescriptionExtension_BytesPerRow);
	int64_t value = 0;
	CHECK(row && CFNumberGetValue(row, kCFNumberSInt64Type, &value) && value == 32);
	CHECK(CMVideoFormatDescriptionMatchesImageBuffer(format, a));
	CHECK(!CMVideoFormatDescriptionMatchesImageBuffer(format, b));
	const CMSampleTimingInfo timing = {{1, 30, kCMTimeFlags_Valid, 0}, {0, 30, kCMTimeFlags_Valid, 0}, {0, 0, 0, 0}};
	CMSampleBufferRef sample = NULL;
	CHECK(CMSampleBufferCreateReadyWithImageBuffer(NULL, b, format, &timing, &sample) == kCMSampleBufferError_InvalidMediaFormat);
	CHECK(sample == NULL);
	CFRelease(format);
	REQUIRE(CMVideoFormatDescriptionCreate(NULL, kCVPixelFormatType_32BGRA, 8, 6, NULL, &format) == noErr && format);
	// A manually created description without a stride extension imposes no stride constraint.
	CHECK(CMVideoFormatDescriptionMatchesImageBuffer(format, a) && CMVideoFormatDescriptionMatchesImageBuffer(format, b));
	CFRelease(format);
	REQUIRE(CMVideoFormatDescriptionCreate(NULL, kCVPixelFormatType_32BGRA, 9, 6, NULL, &format) == noErr && format);
	CHECK(!CMVideoFormatDescriptionMatchesImageBuffer(format, a)); CFRelease(format);
	REQUIRE(CMVideoFormatDescriptionCreate(NULL, kCVPixelFormatType_32RGBA, 8, 6, NULL, &format) == noErr && format);
	CHECK(!CMVideoFormatDescriptionMatchesImageBuffer(format, a)); CFRelease(format);
	CFMutableDictionaryRef extensions = dictionary();
	REQUIRE(extensions != NULL);
	CFDictionarySetValue(extensions, kCMFormatDescriptionExtension_BytesPerRow, CFSTR("32"));
	REQUIRE(CMVideoFormatDescriptionCreate(NULL, kCVPixelFormatType_32BGRA, 8, 6, extensions, &format) == noErr && format);
	CHECK(!CMVideoFormatDescriptionMatchesImageBuffer(format, a)); CFRelease(format);
	number(extensions, kCMFormatDescriptionExtension_BytesPerRow, 32.5);
	REQUIRE(CMVideoFormatDescriptionCreate(NULL, kCVPixelFormatType_32BGRA, 8, 6, extensions, &format) == noErr && format);
	CHECK(!CMVideoFormatDescriptionMatchesImageBuffer(format, a)); CFRelease(format);
	CFRelease(extensions); CVPixelBufferRelease(a); CVPixelBufferRelease(b);
	format = NULL;
	CHECK(CMVideoFormatDescriptionCreateForImageBuffer(NULL, NULL, &format) == kCMFormatDescriptionError_InvalidParameter);
	CHECK(format == NULL);
	CHECK(CMVideoFormatDescriptionCreateForImageBuffer(NULL, (CVImageBufferRef)CFSTR("wrong type"), &format)
		== kCMFormatDescriptionError_InvalidParameter);

	struct BytesOwner owner = {malloc(192), 0, NULL};
	REQUIRE(owner.expected != NULL);
	REQUIRE(CVPixelBufferCreateWithBytes(NULL, 8, 6, kCVPixelFormatType_32BGRA,
		(void*)owner.expected, 32, release_bytes, &owner, NULL, &a) == kCVReturnSuccess);
	REQUIRE(CMVideoFormatDescriptionCreateForImageBuffer(NULL, a, &format) == noErr && format);
	REQUIRE(CMSampleBufferCreateReadyWithImageBuffer(NULL, a, format, &timing, &sample) == noErr && sample);
	CHECK(CMSampleBufferGetImageBuffer(sample) == a && CMSampleBufferGetFormatDescription(sample) == format);
	CVPixelBufferRelease(a); CFRelease(format);
	CHECK(owner.calls == 0 && CMSampleBufferDataIsReady(sample));
	CFRelease(sample);
	CHECK(owner.calls == 1);
}

int main(void)
{
	attachment_bridge_contracts();
	packed_and_attachment_contracts();
	planar_contracts();
	metadata_and_geometry_contracts();
	stride_and_sample_ownership();
	printf("%s pixelmedia-contracts checks=%u failures=%u scope=guest-public-api\n",
		failures ? "FAIL" : "PASS", checks, failures);
	return failures ? 1 : 0;
}
