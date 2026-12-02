/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "StudioGraphics.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

int MXStudioVisibleIndices(size_t count, double origin, double pitch, double extent,
    double visibleOrigin, double visibleExtent, MXStudioIndexRange *result)
{
    if (!result || count > 65536 || !isfinite(origin) || !isfinite(pitch) ||
        !isfinite(extent) || !isfinite(visibleOrigin) || !isfinite(visibleExtent) ||
        extent <= 0 || pitch < extent || visibleExtent < 0) return 0;
    double lastStart = origin + (count ? count - 1 : 0) * pitch;
    double finish = lastStart + extent;
    double visibleFinish = visibleOrigin + visibleExtent;
    if (!isfinite(finish) || !isfinite(visibleFinish) ||
        (count && (origin+extent<=origin || finish<=lastStart)) ||
        (visibleExtent>0 && visibleFinish<=visibleOrigin)) return 0;
    if (count > 2) {
        // Starts are monotone, so this bounds the spacing at every start.
        // An extent at least that spacing always advances its endpoint.
        double magnitude = fmax(fabs(origin), fabs(lastStart));
        double spacing = nextafter(magnitude, INFINITY) - magnitude;
        if (extent < spacing) {
            // Smaller extents can round differently at interior starts (ties
            // alternate with significand parity). Check those actual sums;
            // the count limit above bounds this uncommon path to 65534 items.
            for (size_t i = 1; i < count - 1; ++i) {
                double start = origin + i * pitch;
                if (start + extent <= start) return 0;
            }
        }
    }
    MXStudioIndexRange range = {0, 0};
    if (count && visibleExtent > 0 && visibleFinish > origin && visibleOrigin < finish) {
        // Compare the actual endpoints: dividing by pitch can round a boundary
        // to the neighboring index for fractional AppKit coordinates.
        size_t low=0, high=count;
        while (low<high) {
            size_t middle=low+(high-low)/2;
            if (origin+middle*pitch+extent<=visibleOrigin) low=middle+1;
            else high=middle;
        }
        range.first=low; high=count;
        while (low<high) {
            size_t middle=low+(high-low)/2;
            if (origin+middle*pitch<visibleFinish) low=middle+1;
            else high=middle;
        }
        range.limit=low;
    }
    *result = range;
    return 1;
}

static int disjoint_ranges(const void *const addresses[4], const size_t sizes[4])
{
    for (size_t i = 0; i < 4; ++i) {
        uintptr_t start = (uintptr_t)addresses[i];
        if (!start || sizes[i] > UINTPTR_MAX - start) return 0;
        for (size_t j = 0; j < i; ++j) {
            uintptr_t other = (uintptr_t)addresses[j];
            if (start < other + sizes[j] && other < start + sizes[i]) return 0;
        }
    }
    return 1;
}

int MXStudioPreviewAnalysis(const float samples[MXStudioScopeFrames],
    float amplitudes[MXStudioSpectrumBins], double *rms, double *peak)
{
    const void *addresses[] = {samples, amplitudes, rms, peak};
    const size_t sizes[] = {sizeof(float) * MXStudioScopeFrames,
        sizeof(float) * MXStudioSpectrumBins, sizeof(*rms), sizeof(*peak)};
    if (!disjoint_ranges(addresses, sizes)) return 0;
    double squares = 0, maximum = 0;
    for (size_t n = 0; n < MXStudioScopeFrames; ++n) {
        double sample = samples[n];
        if (!isfinite(sample) || fabs(sample) > 2) return 0;
        squares += sample * sample;
        maximum = fmax(maximum, fabs(sample));
    }
    float local[MXStudioSpectrumBins];
    const double circle = 6.283185307179586476925286766559;
    for (size_t bin = 0; bin < MXStudioSpectrumBins; ++bin) {
        double real = 0, imaginary = 0;
        for (size_t n = 0; n < MXStudioScopeFrames; ++n) {
            double angle = circle * (double)bin * (double)n / MXStudioScopeFrames;
            real += samples[n] * cos(angle);
            imaginary -= samples[n] * sin(angle);
        }
        double amplitude = hypot(real, imaginary) / MXStudioScopeFrames;
        if (bin != 0 && bin != MXStudioScopeFrames / 2) amplitude *= 2;
        local[bin] = (float)amplitude;
    }
    memcpy(amplitudes, local, sizeof(local));
    *rms = sqrt(squares / MXStudioScopeFrames);
    *peak = maximum;
    return 1;
}
