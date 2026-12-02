/* SPDX-License-Identifier: GPL-3.0-or-later
 * Original, application-local geometry and preview calculations. */
#ifndef MACLINX_STUDIO_GRAPHICS_H
#define MACLINX_STUDIO_GRAPHICS_H
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    MXStudioClipsPerTrack = 512,
    MXStudioTimelineLeft = 132,
    MXStudioTimelineTop = 34,
    MXStudioClipPitch = 80,
    MXStudioClipWidth = 72,
    MXStudioLanePitch = 68,
    MXStudioScopeFrames = 128,
    MXStudioSpectrumBins = MXStudioScopeFrames / 2 + 1
};
typedef struct MXStudioIndexRange { size_t first, limit; } MXStudioIndexRange;

/* Half-open item intervals [origin+i*pitch, origin+i*pitch+extent) intersect a
 * half-open visible interval. At most 65536 regularly spaced items are allowed.
 * pitch >= extent > 0; all endpoints must remain finite, and positive item
 * extents/visibility must remain representable at their coordinate magnitudes.
 * Empty visibility/count yields an empty range. Invalid input returns 0 and
 * preserves *result; success returns 1. This is not a framework geometry API. */
int MXStudioVisibleIndices(size_t count, double origin, double pitch, double extent,
    double visibleOrigin, double visibleExtent, MXStudioIndexRange *result);

/* Fixed-size synthetic signal preview, not an FFT/framework implementation or
 * audio measurement. Computes RMS, peak and 65 one-sided DFT amplitudes for 128
 * finite samples in [-2,2]. DC/Nyquist use 1/N; interior bins use 2/N.
 * Caller buffers must be valid, disjoint and have the declared extents.
 * Invalid pointers/ranges/samples return 0 without changing any output. */
int MXStudioPreviewAnalysis(const float samples[MXStudioScopeFrames],
    float amplitudes[MXStudioSpectrumBins], double *rms, double *peak);

#ifdef __cplusplus
}
#endif
#endif
