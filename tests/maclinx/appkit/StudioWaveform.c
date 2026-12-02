/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "StudioWaveform.h"

#include <math.h>

/* a and b are nonnegative and below modulus. Subtraction before addition avoids
 * overflowing when a finite sample rate is close to the maximum double value.
 */
static double add_modulo(double a, double b, double modulus)
{
    double remaining = modulus - b;
    return a >= remaining ? a - remaining : a + b;
}

double MXStudioSampleAt(double frequency, double sampleRate, uint64_t sampleIndex)
{
    if (!isfinite(sampleRate) || sampleRate <= 0 || !isfinite(frequency) ||
        frequency < 0 || frequency > sampleRate / 2)
        return NAN;
    if (frequency == 0 || sampleIndex == 0)
        return 0;

    /* Reduce index * frequency modulo sampleRate before calling sin. Binary
     * doubling preserves index bits that a uint64_t-to-double conversion could
     * discard, and never forms an overflowing index/frequency product.
     */
    double phase = 0;
    double step = frequency;
    while (sampleIndex != 0) {
        if (sampleIndex & UINT64_C(1))
            phase = add_modulo(phase, step, sampleRate);
        sampleIndex >>= 1;
        if (sampleIndex != 0)
            step = add_modulo(step, step, sampleRate);
    }
    const double full_turn = 6.283185307179586476925286766559;
    return sin(full_turn * (phase / sampleRate));
}

static int byte_range(const void *pointer, size_t bytes, uintptr_t *begin, uintptr_t *end)
{
    *begin = (uintptr_t)pointer;
    if (bytes > UINTPTR_MAX - *begin)
        return 0;
    *end = *begin + bytes;
    return 1;
}

static int overlaps(uintptr_t beginA, uintptr_t endA, uintptr_t beginB, uintptr_t endB)
{
    return beginA < endB && beginB < endA;
}

int MXStudioWaveformBins(const float *samples, size_t frames, size_t channels,
                        size_t channel, size_t bins, float *mins, float *maxs)
{
    if (samples == NULL || mins == NULL || maxs == NULL || frames == 0 || channels == 0 ||
        channel >= channels || bins == 0 || bins > frames || frames > SIZE_MAX / channels)
        return 0;
    size_t values = frames * channels;
    if (values > SIZE_MAX / sizeof(float) || bins > SIZE_MAX / sizeof(float))
        return 0;
    uintptr_t inputBegin, inputEnd, minBegin, minEnd, maxBegin, maxEnd;
    if (!byte_range(samples, values * sizeof(float), &inputBegin, &inputEnd) ||
        !byte_range(mins, bins * sizeof(float), &minBegin, &minEnd) ||
        !byte_range(maxs, bins * sizeof(float), &maxBegin, &maxEnd) ||
        overlaps(inputBegin, inputEnd, minBegin, minEnd) ||
        overlaps(inputBegin, inputEnd, maxBegin, maxEnd) ||
        overlaps(minBegin, minEnd, maxBegin, maxEnd))
        return 0;

    /* Validate the entire selected channel before changing either output. */
    for (size_t frame = 0; frame < frames; ++frame)
        if (!isfinite(samples[frame * channels + channel]))
            return 0;

    size_t base = frames / bins;
    size_t remainder = frames % bins;
    size_t carry = 0;
    size_t first = 0;
    for (size_t bin = 0; bin < bins; ++bin) {
        size_t count = base;
        /* Same boundaries as floor(bin * frames / bins), without that product.
         * The carry stays below bins, so its addition cannot overflow either.
         */
        if (carry >= bins - remainder) {
            ++count;
            carry -= bins - remainder;
        } else {
            carry += remainder;
        }
        size_t end = first + count;
        float low = samples[first * channels + channel];
        float high = low;
        for (size_t frame = first + 1; frame < end; ++frame) {
            float value = samples[frame * channels + channel];
            if (value < low)
                low = value;
            if (value > high)
                high = value;
        }
        mins[bin] = low;
        maxs[bin] = high;
        first = end;
    }
    return 1;
}
