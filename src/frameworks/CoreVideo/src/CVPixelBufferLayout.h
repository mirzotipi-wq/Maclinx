/* Private checked layout arithmetic, shared by pixel buffers and host contracts. */
#ifndef MACLINX_CV_PIXEL_BUFFER_LAYOUT_H
#define MACLINX_CV_PIXEL_BUFFER_LAYOUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define kMaxPlanes 3

struct __CVPlane {
	size_t width;
	size_t height;
	size_t bytesPerRow;
	size_t offset;
};

static inline bool cvSizeAdd(size_t left, size_t right, size_t* result)
{
	if (left > SIZE_MAX - right)
		return false;
	*result = left + right;
	return true;
}

static inline bool cvSizeMultiply(size_t left, size_t right, size_t* result)
{
	if (right != 0 && left > SIZE_MAX / right)
		return false;
	*result = left * right;
	return true;
}

static inline bool cvSizeCeilDivide(size_t value, size_t divisor, size_t* result)
{
	if (divisor == 0)
		return false;
	*result = value / divisor + (value % divisor != 0);
	return true;
}

static inline bool cvSizeAlign(size_t value, size_t alignment, size_t* result)
{
	if (alignment == 0)
		return false;
	size_t remainder = value % alignment;
	return cvSizeAdd(value, remainder ? alignment - remainder : 0, result);
}

static inline bool cvPlaneLayout(size_t width, size_t height, size_t horizontalSubsampling,
	size_t verticalSubsampling, size_t bytesPerElement, size_t rowAlignment, size_t previousEnd,
	struct __CVPlane* result, size_t* end)
{
	struct __CVPlane candidate;
	size_t rowBytes, span, candidateEnd;
	if (width == 0 || height == 0 || bytesPerElement == 0
		|| !cvSizeCeilDivide(width, horizontalSubsampling, &candidate.width)
		|| !cvSizeCeilDivide(height, verticalSubsampling, &candidate.height)
		|| !cvSizeMultiply(candidate.width, bytesPerElement, &rowBytes)
		|| !cvSizeAlign(rowBytes, rowAlignment, &candidate.bytesPerRow)
		|| !cvSizeAlign(previousEnd, 64, &candidate.offset)
		|| !cvSizeMultiply(candidate.bytesPerRow, candidate.height, &span)
		|| !cvSizeAdd(candidate.offset, span, &candidateEnd))
		return false;
	*result = candidate;
	*end = candidateEnd;
	return true;
}

static inline bool cvExternalPlaneValid(size_t imageWidth, size_t imageHeight,
	size_t horizontalSubsampling, size_t verticalSubsampling, size_t bytesPerElement,
	const struct __CVPlane* plane, uintptr_t address, size_t* span)
{
	size_t width, height, rowBytes, bytes;
	if (imageWidth == 0 || imageHeight == 0 || bytesPerElement == 0 || address == 0
		|| !cvSizeCeilDivide(imageWidth, horizontalSubsampling, &width)
		|| !cvSizeCeilDivide(imageHeight, verticalSubsampling, &height)
		|| plane->width != width || plane->height != height
		|| !cvSizeMultiply(width, bytesPerElement, &rowBytes) || plane->bytesPerRow < rowBytes
		|| !cvSizeMultiply(plane->bytesPerRow, height, &bytes)
		|| bytes > UINTPTR_MAX - address)
		return false;
	*span = bytes;
	return true;
}

/* A planar aggregate stride covers every plane, not just the luma rows. */
static inline bool cvPlanarRowBytes(size_t height, size_t dataSize,
	const struct __CVPlane* planes, size_t count, size_t* result)
{
	if (height == 0 || count == 0 || count > kMaxPlanes)
		return false;
	size_t total = 0;
	for (size_t i = 0; i < count; ++i) {
		size_t span;
		if (!cvSizeMultiply(planes[i].bytesPerRow, planes[i].height, &span)
			|| !cvSizeAdd(total, span, &total))
			return false;
	}
	if (dataSize > total)
		total = dataSize;
	size_t rowBytes, covered;
	if (!cvSizeCeilDivide(total, height, &rowBytes) || !cvSizeMultiply(rowBytes, height, &covered))
		return false;
	*result = rowBytes;
	return true;
}

#endif
