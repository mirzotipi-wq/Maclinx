/* Original arithmetic contracts for the actual private CoreVideo layout helper.
 * No CF objects, fake framework or guest API execution is involved. */
#include "../../../src/frameworks/CoreVideo/src/CVPixelBufferLayout.h"
#include <stdio.h>
#include <string.h>

static unsigned checks, failures;
#define CHECK(condition) do { ++checks; if (!(condition)) { ++failures; \
	fprintf(stderr, "line %d: %s\n", __LINE__, #condition); } } while (0)

static void arithmetic_boundaries(void)
{
	size_t value = 123;
	CHECK(cvSizeAdd(SIZE_MAX - 1, 1, &value) && value == SIZE_MAX);
	value = 123;
	CHECK(!cvSizeAdd(SIZE_MAX, 1, &value) && value == 123);
	CHECK(cvSizeMultiply(SIZE_MAX, 0, &value) && value == 0);
	CHECK(cvSizeMultiply(SIZE_MAX, 1, &value) && value == SIZE_MAX);
	value = 123;
	CHECK(!cvSizeMultiply(SIZE_MAX / 2 + 1, 2, &value) && value == 123);
	CHECK(cvSizeCeilDivide(SIZE_MAX, 2, &value) && value == SIZE_MAX / 2 + 1);
	CHECK(cvSizeCeilDivide(SIZE_MAX, SIZE_MAX, &value) && value == 1);
	CHECK(cvSizeCeilDivide(0, 9, &value) && value == 0);
	value = 123;
	CHECK(!cvSizeCeilDivide(5, 0, &value) && value == 123);
	CHECK(cvSizeAlign(65, 3, &value) && value == 66);
	CHECK(cvSizeAlign(SIZE_MAX, 1, &value) && value == SIZE_MAX);
	CHECK(cvSizeAlign(1, SIZE_MAX, &value) && value == SIZE_MAX);
	value = 123;
	CHECK(!cvSizeAlign(SIZE_MAX, 2, &value) && value == 123);
	CHECK(!cvSizeAlign(9, 0, &value) && value == 123);
}

static void plane_vectors(void)
{
	struct __CVPlane planes[3];
	size_t end = 0, row = 0;
	CHECK(cvPlaneLayout(10, 4, 1, 1, 4, 16, 0, &planes[0], &end));
	CHECK(planes[0].width == 10 && planes[0].height == 4 && planes[0].bytesPerRow == 48);
	CHECK(planes[0].offset == 0 && end == 192);
	CHECK(cvPlaneLayout(33, 17, 1, 1, 1, 64, 0, &planes[0], &end));
	CHECK(end == 1088 && planes[0].bytesPerRow == 64);
	CHECK(cvPlaneLayout(33, 17, 2, 2, 2, 64, end, &planes[1], &end));
	CHECK(planes[1].width == 17 && planes[1].height == 9 && planes[1].offset == 1088);
	CHECK(planes[1].bytesPerRow == 64 && end == 1664);
	CHECK(cvPlanarRowBytes(17, end, planes, 2, &row) && row == 98);
	CHECK(row * 17 >= end && (row - 1) * 17 < end);

	struct __CVPlane untouched = {11, 12, 13, 14}, result = untouched;
	end = 19;
	CHECK(!cvPlaneLayout(SIZE_MAX, 1, 2, 1, 2, 1, 0, &result, &end));
	CHECK(memcmp(&result, &untouched, sizeof(result)) == 0 && end == 19);
	CHECK(!cvPlaneLayout(1, SIZE_MAX, 1, 1, 2, 1, 0, &result, &end));
	CHECK(!cvPlaneLayout(1, 1, 1, 1, 1, 1, SIZE_MAX, &result, &end));
	CHECK(!cvPlaneLayout(1, 1, 0, 1, 1, 1, 0, &result, &end));
	CHECK(!cvPlaneLayout(1, 1, 1, 0, 1, 1, 0, &result, &end));
	CHECK(!cvPlaneLayout(0, 1, 1, 1, 1, 1, 0, &result, &end));
	CHECK(!cvPlaneLayout(1, 0, 1, 1, 1, 1, 0, &result, &end));
	CHECK(!cvPlaneLayout(1, 1, 1, 1, 0, 1, 0, &result, &end));
	CHECK(!cvPlaneLayout(1, 1, 1, 1, 1, 0, 0, &result, &end));
	CHECK(cvPlaneLayout(SIZE_MAX, 1, 2, 1, 1, 1, 0, &result, &end));
	CHECK(result.width == SIZE_MAX / 2 + 1 && end == result.width);
	CHECK(cvPlaneLayout(1, SIZE_MAX, 1, 2, 1, 1, 0, &result, &end));
	CHECK(result.height == SIZE_MAX / 2 + 1 && end == result.height);
	CHECK(cvPlaneLayout(1, 1, 1, 1, 1, SIZE_MAX, 0, &result, &end));
	CHECK(result.bytesPerRow == SIZE_MAX && end == SIZE_MAX);
}

static void independent_small_matrix(void)
{
	const size_t alignments[] = {1, 3, 16, 64};
	for (size_t width = 1; width <= 33; ++width)
	for (size_t height = 1; height <= 17; ++height)
	for (size_t sx = 1; sx <= 2; ++sx)
	for (size_t sy = 1; sy <= 2; ++sy)
	for (size_t bytes = 1; bytes <= 4; bytes *= 2)
	for (size_t a = 0; a < sizeof(alignments) / sizeof(alignments[0]); ++a) {
		// These small independently calculated values cannot overflow size_t.
		size_t w = (width + sx - 1) / sx, h = (height + sy - 1) / sy;
		size_t stride = ((w * bytes + alignments[a] - 1) / alignments[a]) * alignments[a];
		struct __CVPlane actual;
		size_t end;
		CHECK(cvPlaneLayout(width, height, sx, sy, bytes, alignments[a], 65, &actual, &end));
		CHECK(actual.width == w && actual.height == h);
		CHECK(actual.offset == 128 && actual.bytesPerRow == stride && end == 128 + stride * h);
	}
}

static void external_and_aggregate(void)
{
	struct __CVPlane planes[3] = {{8, 6, 8, 0}, {4, 3, 8, 0}, {0, 0, 0, 0}};
	size_t span = 0, row = 0;
	CHECK(cvExternalPlaneValid(8, 6, 1, 1, 1, &planes[0], 64, &span) && span == 48);
	CHECK(cvExternalPlaneValid(8, 6, 2, 2, 2, &planes[1], 64, &span) && span == 24);
	CHECK(cvPlanarRowBytes(6, 0, planes, 2, &row) && row == 12);
	CHECK(cvPlanarRowBytes(6, 88, planes, 2, &row) && row == 15);
	CHECK(!cvExternalPlaneValid(8, 6, 2, 2, 2, &planes[1], 0, &span));
	CHECK(!cvExternalPlaneValid(8, 6, 2, 2, 2, &planes[1], UINTPTR_MAX - 20, &span));
	CHECK(!cvExternalPlaneValid(7, 6, 1, 1, 1, &planes[0], 64, &span));
	CHECK(!cvExternalPlaneValid(8, 7, 1, 1, 1, &planes[0], 64, &span));
	planes[1].bytesPerRow = 7;
	CHECK(!cvExternalPlaneValid(8, 6, 2, 2, 2, &planes[1], 64, &span));
	planes[1].bytesPerRow = SIZE_MAX;
	CHECK(!cvExternalPlaneValid(8, 6, 2, 2, 2, &planes[1], 64, &span));
	CHECK(!cvPlanarRowBytes(6, 0, planes, 2, &row));
	CHECK(!cvPlanarRowBytes(0, 0, planes, 2, &row));
	CHECK(!cvPlanarRowBytes(6, 0, planes, 0, &row));
	CHECK(!cvPlanarRowBytes(6, 0, planes, 4, &row));
	planes[0] = (struct __CVPlane){1, 1, SIZE_MAX, 0};
	planes[1] = (struct __CVPlane){1, 1, 1, 0};
	CHECK(!cvPlanarRowBytes(1, 0, planes, 2, &row));
	CHECK(!cvPlanarRowBytes(2, 0, planes, 1, &row));
	CHECK(cvPlanarRowBytes(1, 0, planes, 1, &row) && row == SIZE_MAX);
}

int main(void)
{
	arithmetic_boundaries();
	plane_vectors();
	independent_small_matrix();
	external_and_aggregate();
	printf("%s pixelmedia-layout checks=%u failures=%u scope=production-layout-helper-only\n",
		failures ? "FAIL" : "PASS", checks, failures);
	return failures ? 1 : 0;
}
