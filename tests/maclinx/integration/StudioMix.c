/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "StudioMix.h"
#include <float.h>
#include <math.h>
#include <stdint.h>

struct MixSpan { uintptr_t begin, end; };

static int spanFor(const void *pointer, size_t bytes, struct MixSpan *span)
{
    if (!pointer || !bytes || (uintptr_t)pointer > UINTPTR_MAX - bytes)
        return 0;
    span->begin = (uintptr_t)pointer;
    span->end = span->begin + bytes;
    return 1;
}

static int overlaps(struct MixSpan a, struct MixSpan b)
{
    return a.begin < b.end && b.begin < a.end;
}

static void mixedFrame(const MXStudioMixInput *inputs, size_t count,
                       const double *weights, size_t frame, double mixed[2])
{
    mixed[0] = mixed[1] = 0;
    for (size_t track = 0; track < count; ++track) {
        if (!inputs[track].muted) {
            mixed[0] += inputs[track].samples[frame * 2] * weights[track * 2];
            mixed[1] += inputs[track].samples[frame * 2 + 1] * weights[track * 2 + 1];
        }
    }
}

MXStudioMixStatus MXStudioMixStereo(const MXStudioMixInput *inputs,
                                   size_t inputCount, size_t frames,
                                   float *output)
{
    if (inputCount > MXStudioMixMaximumTracks || frames > MXStudioMixMaximumFrames)
        return MXStudioMixInvalidArgument;
    struct MixSpan descriptors = {0, 0}, destination = {0, 0};
    if (inputCount && !spanFor(inputs, inputCount * sizeof(*inputs), &descriptors))
        return MXStudioMixInvalidArgument;
    const size_t bytes = frames * 2 * sizeof(float); /* bounded above */
    if (frames && !spanFor(output, bytes, &destination))
        return MXStudioMixInvalidArgument;
    if (frames && inputCount && overlaps(descriptors, destination))
        return MXStudioMixOverlap;

    double weights[MXStudioMixMaximumTracks * 2];
    for (size_t track = 0; track < inputCount; ++track) {
        const MXStudioMixInput *input = &inputs[track];
        if (!isfinite(input->gain) || !isfinite(input->pan))
            return MXStudioMixNonFinite;
        if (input->gain < 0 || input->gain > 2 || input->pan < -1 || input->pan > 1 ||
            (input->muted != 0 && input->muted != 1))
            return MXStudioMixInvalidArgument;
        const double angle = ((double)input->pan + 1) *
                             3.1415926535897932384626433832795 / 4;
        weights[track * 2] = input->gain * cos(angle);
        weights[track * 2 + 1] = input->gain * sin(angle);
        if (!frames || (input->muted && !input->samples))
            continue;
        struct MixSpan source;
        if (!spanFor(input->samples, bytes, &source))
            return MXStudioMixInvalidArgument;
        if (overlaps(source, destination))
            return MXStudioMixOverlap;
        for (size_t i = 0; i < frames * 2; ++i)
            if (!isfinite(input->samples[i]))
                return MXStudioMixNonFinite;
    }

    /* Preflight before the first store. Double intermediates are bounded by
     * 64 * 2 * FLT_MAX. Repeating this short sum avoids heap allocation or a
     * large maximum-frame temporary while preserving output on failure.
     */
    for (size_t frame = 0; frame < frames; ++frame) {
        double mixed[2];
        mixedFrame(inputs, inputCount, weights, frame, mixed);
        if (!isfinite(mixed[0]) || !isfinite(mixed[1]) ||
            fabs(mixed[0]) > FLT_MAX || fabs(mixed[1]) > FLT_MAX)
            return MXStudioMixOverflow;
    }
    for (size_t frame = 0; frame < frames; ++frame) {
        double mixed[2];
        mixedFrame(inputs, inputCount, weights, frame, mixed);
        output[frame * 2] = (float)mixed[0];
        output[frame * 2 + 1] = (float)mixed[1];
    }
    return MXStudioMixSuccess;
}

MXStudioMixStatus MXStudioMeasureStereo(const float *samples, size_t frames,
                                       MXStudioMeter *meter)
{
    struct MixSpan output, input;
    if (frames > MXStudioMeasureMaximumFrames || !spanFor(meter, sizeof(*meter), &output))
        return MXStudioMixInvalidArgument;
    if (frames && !spanFor(samples, frames * 2 * sizeof(float), &input))
        return MXStudioMixInvalidArgument;
    if (frames && overlaps(input, output))
        return MXStudioMixOverlap;
    MXStudioMeter result = {{0, 0}, {0, 0}};
    double sums[2] = {0, 0};
    for (size_t frame = 0; frame < frames; ++frame) {
        for (unsigned channel = 0; channel < 2; ++channel) {
            const double value = samples[frame * 2 + channel];
            if (!isfinite(value))
                return MXStudioMixNonFinite;
            sums[channel] += value * value;
            if (fabs(value) > result.peak[channel])
                result.peak[channel] = fabs(value);
        }
    }
    if (frames) {
        result.rms[0] = sqrt(sums[0] / (double)frames);
        result.rms[1] = sqrt(sums[1] / (double)frames);
    }
    *meter = result;
    return MXStudioMixSuccess;
}
