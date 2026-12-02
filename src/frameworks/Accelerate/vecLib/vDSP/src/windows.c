/* Original periodic window implementation from the public mathematical
 * contracts, not an Apple implementation. See tests/SPECTRAL.md for sources.
 */
#include <vDSP/vDSP.h>
#include <math.h>
#include "checked_span.h"

enum windowKind { windowHann, windowHamming, windowBlackman };

static double windowValue(enum windowKind kind, vDSP_Length position,
                          vDSP_Length length, int flags)
{
    const double phase = 6.283185307179586476925286766559 *
                         ((double)position / (double)length);
    const double cosine = cos(phase);
    switch (kind) {
    case windowHann:
        /* The public vDSP contract specifies 0.8165 for the normalized form;
         * do not silently substitute sqrt(2/3) and change those coefficients.
         */
        return ((flags & vDSP_HANN_NORM) ? 0.8165 : 0.5) * (1.0 - cosine);
    case windowHamming:
        return 0.54 - 0.46 * cosine;
    case windowBlackman:
        return 0.42 - 0.5 * cosine + 0.08 * cos(2.0 * phase);
    }
    return 0.0;
}

static size_t windowCount(vDSP_Length length, int flags, enum windowKind kind)
{
    const int supported = vDSP_HALF_WINDOW |
                          (kind == windowHann ? vDSP_HANN_NORM : 0);
    if (flags & ~supported)
        return 0;
    /* ceil(N/2), without the overflow of (N+1)/2. */
    return (flags & vDSP_HALF_WINDOW) ? length / 2 + length % 2 : length;
}

static void fillWindow(float *output, vDSP_Length length, int flags,
                       enum windowKind kind)
{
    const size_t count = windowCount(length, flags, kind);
    struct vdspSpan span;
    if (!vdspVectorSpan(output, 1, count, sizeof(*output), &span))
        return;
    for (size_t i = 0; i < count; ++i)
        output[i] = (float)windowValue(kind, i, length, flags);
}

static void fillWindowD(double *output, vDSP_Length length, int flags,
                        enum windowKind kind)
{
    const size_t count = windowCount(length, flags, kind);
    struct vdspSpan span;
    if (!vdspVectorSpan(output, 1, count, sizeof(*output), &span))
        return;
    for (size_t i = 0; i < count; ++i)
        output[i] = windowValue(kind, i, length, flags);
}

void vDSP_hann_window(float *output, vDSP_Length length, int flags)
{
    fillWindow(output, length, flags, windowHann);
}

void vDSP_hann_windowD(double *output, vDSP_Length length, int flags)
{
    fillWindowD(output, length, flags, windowHann);
}

void vDSP_hamm_window(float *output, vDSP_Length length, int flags)
{
    fillWindow(output, length, flags, windowHamming);
}

void vDSP_hamm_windowD(double *output, vDSP_Length length, int flags)
{
    fillWindowD(output, length, flags, windowHamming);
}

void vDSP_blkman_window(float *output, vDSP_Length length, int flags)
{
    fillWindow(output, length, flags, windowBlackman);
}

void vDSP_blkman_windowD(double *output, vDSP_Length length, int flags)
{
    fillWindowD(output, length, flags, windowBlackman);
}
