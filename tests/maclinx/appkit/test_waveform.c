/* SPDX-License-Identifier: GPL-3.0-or-later
 * Original math/data fixtures for application helpers, not framework APIs.
 */
#include "StudioWaveform.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;

#define CHECK(expression) do { \
    ++checks; \
    if (!(expression)) { \
        fprintf(stderr, "FAIL waveform line=%d check=%s\n", __LINE__, #expression); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static int near(double actual, double expected, double tolerance)
{
    return isfinite(actual) && fabs(actual - expected) <= tolerance;
}

static void sine_values(void)
{
    const double quarters[] = {0, 1, 0, -1, 0, 1, 0, -1};
    for (uint64_t index = 0; index < 8; ++index)
        CHECK(near(MXStudioSampleAt(1, 4, index), quarters[index], 1e-12));
    const double eighths[] = {0, 0.70710678118654752440, 1, 0.70710678118654752440,
                             0, -0.70710678118654752440, -1, -0.70710678118654752440};
    for (uint64_t index = 0; index < 8; ++index)
        CHECK(near(MXStudioSampleAt(1, 8, index), eighths[index], 1e-12));
    CHECK(MXStudioSampleAt(0, 48000, UINT64_MAX) == 0);
    CHECK(MXStudioSampleAt(440, 48000, 0) == 0);
    CHECK(near(MXStudioSampleAt(1, 4, UINT64_MAX), -1, 1e-12));
    CHECK(near(MXStudioSampleAt(1, 4, UINT64_C(9007199254740995)), -1, 1e-12));
    /* UINT64_MAX mod 48 = 15; sin(2*pi*15/48) = sqrt(2+sqrt(2))/2. */
    CHECK(near(MXStudioSampleAt(1000, 48000, UINT64_MAX), 0.92387953251128675613, 1e-12));
    CHECK(near(MXStudioSampleAt(DBL_MAX / 4, DBL_MAX, 3), -1, 1e-12));
    CHECK(near(MXStudioSampleAt(DBL_MIN / 4, DBL_MIN, 3), -1, 1e-12));
    CHECK(near(MXStudioSampleAt(24000, 48000, UINT64_MAX), 0, 1e-12));
    CHECK(isnan(MXStudioSampleAt(-1, 48000, 1)));
    CHECK(isnan(MXStudioSampleAt(24001, 48000, 1)));
    CHECK(isnan(MXStudioSampleAt(INFINITY, 48000, 1)));
    CHECK(isnan(MXStudioSampleAt(NAN, 48000, 1)));
    CHECK(isnan(MXStudioSampleAt(0, 0, 1)));
    CHECK(isnan(MXStudioSampleAt(1, -48000, 1)));
    CHECK(isnan(MXStudioSampleAt(1, INFINITY, 1)));
    CHECK(isnan(MXStudioSampleAt(1, NAN, 1)));
}

static void hand_calculated_bins(void)
{
    const float samples[] = {-7, 5, 3, -2, 9, -8, 6, 4, 2, -1};
    float mins[6] = {101, 101, 101, 101, 101, 101};
    float maxs[6] = {202, 202, 202, 202, 202, 202};
    const float expectedMin[] = {-7, -2, -8, -1};
    const float expectedMax[] = {5, 9, 6, 4};
    CHECK(MXStudioWaveformBins(samples, 10, 1, 0, 4, mins + 1, maxs + 1));
    for (size_t bin = 0; bin < 4; ++bin) {
        CHECK(mins[bin + 1] == expectedMin[bin]);
        CHECK(maxs[bin + 1] == expectedMax[bin]);
    }
    CHECK(mins[0] == 101 && mins[5] == 101 && maxs[0] == 202 && maxs[5] == 202);
    CHECK(MXStudioWaveformBins(samples, 10, 1, 0, 1, mins, maxs));
    CHECK(mins[0] == -8 && maxs[0] == 9);
    const float singleton[] = {-3};
    CHECK(MXStudioWaveformBins(singleton, 1, 1, 0, 1, mins, maxs));
    CHECK(mins[0] == -3 && maxs[0] == -3);

    const float interleaved[] = {1, 10, -1, 2, 9, -2, 3, 8, -3, 4, 7, -4, 5, 6, -5};
    CHECK(MXStudioWaveformBins(interleaved, 5, 3, 1, 2, mins, maxs));
    CHECK(mins[0] == 9 && maxs[0] == 10 && mins[1] == 6 && maxs[1] == 8);
    CHECK(MXStudioWaveformBins(interleaved, 5, 3, 2, 2, mins, maxs));
    CHECK(mins[0] == -2 && maxs[0] == -1 && mins[1] == -5 && maxs[1] == -3);
    CHECK(MXStudioWaveformBins(interleaved, 5, 3, 0, 5, mins, maxs));
    for (size_t frame = 0; frame < 5; ++frame)
        CHECK(mins[frame] == (float)(frame + 1) && maxs[frame] == mins[frame]);

    /* Adjacent output ranges in one allocation are valid, not overlapping. */
    float adjacent[4];
    CHECK(MXStudioWaveformBins(interleaved, 5, 3, 1, 2, adjacent, adjacent + 2));
    CHECK(adjacent[0] == 9 && adjacent[1] == 6 && adjacent[2] == 10 && adjacent[3] == 8);
}

static void all_small_partitions(void)
{
    float ramp[64 * 3], mins[64], maxs[64];
    for (size_t frame = 0; frame < 64; ++frame) {
        ramp[frame * 3] = 1000;
        ramp[frame * 3 + 1] = -1000;
        ramp[frame * 3 + 2] = (float)frame - 32;
    }
    for (size_t frames = 1; frames <= 64; ++frames)
        for (size_t bins = 1; bins <= frames; ++bins) {
            CHECK(MXStudioWaveformBins(ramp, frames, 3, 2, bins, mins, maxs));
            for (size_t bin = 0; bin < bins; ++bin) {
                /* These bounded test products are independent of the helper's
                 * quotient/carry method and cannot overflow (maximum 4096).
                 */
                size_t first = bin * frames / bins;
                size_t end = (bin + 1) * frames / bins;
                CHECK(mins[bin] == (float)first - 32);
                CHECK(maxs[bin] == (float)(end - 1) - 32);
            }
        }
}

static void invalid_inputs_preserve_outputs(void)
{
    float samples[] = {1, 10, 2, 20, 3, 30, 4, 40};
    float mins[] = {101, 102, 103, 104};
    float maxs[] = {201, 202, 203, 204};
    const float savedMin[] = {101, 102, 103, 104};
    const float savedMax[] = {201, 202, 203, 204};
    CHECK(!MXStudioWaveformBins(NULL, 4, 2, 0, 2, mins, maxs));
    CHECK(!MXStudioWaveformBins(samples, 4, 2, 0, 2, NULL, maxs));
    CHECK(!MXStudioWaveformBins(samples, 4, 2, 0, 2, mins, NULL));
    CHECK(!MXStudioWaveformBins(samples, 0, 2, 0, 2, mins, maxs));
    CHECK(!MXStudioWaveformBins(samples, 4, 0, 0, 2, mins, maxs));
    CHECK(!MXStudioWaveformBins(samples, 4, 2, 2, 2, mins, maxs));
    CHECK(!MXStudioWaveformBins(samples, 4, 2, 0, 0, mins, maxs));
    CHECK(!MXStudioWaveformBins(samples, 4, 2, 0, 5, mins, maxs));
    CHECK(!MXStudioWaveformBins(samples, SIZE_MAX, 2, 0, 2, mins, maxs));
    CHECK(!MXStudioWaveformBins(samples, SIZE_MAX / sizeof(float) + 1, 1, 0, 2, mins, maxs));
    CHECK(!MXStudioWaveformBins(samples, 2, SIZE_MAX, 0, 2, mins, maxs));
    CHECK(!MXStudioWaveformBins(samples, 4, 2, 0, 2, mins, mins));
    CHECK(!MXStudioWaveformBins(samples, 4, 2, 0, 2, mins, mins + 1));
    CHECK(!MXStudioWaveformBins(samples, 4, 2, 0, 2, samples + 1, maxs));
    CHECK(!MXStudioWaveformBins(samples, 4, 2, 0, 2, mins, samples + 1));
    const float nonfinite[] = {NAN, INFINITY, -INFINITY};
    for (size_t index = 0; index < 3; ++index) {
        samples[6] = nonfinite[index];
        CHECK(!MXStudioWaveformBins(samples, 4, 2, 0, 2, mins, maxs));
    }
    CHECK(memcmp(mins, savedMin, sizeof(mins)) == 0);
    CHECK(memcmp(maxs, savedMax, sizeof(maxs)) == 0);
    samples[6] = 4;
    samples[7] = NAN;
    CHECK(MXStudioWaveformBins(samples, 4, 2, 0, 2, mins, maxs));
    CHECK(mins[0] == 1 && maxs[0] == 2 && mins[1] == 3 && maxs[1] == 4);
}

static void original_preview(void)
{
    /* Two cycles in 32 frames, suitable for a compact original GUI preview. */
    float samples[32], mins[8], maxs[8];
    for (uint64_t frame = 0; frame < 32; ++frame)
        samples[frame] = (float)MXStudioSampleAt(2, 32, frame);
    CHECK(MXStudioWaveformBins(samples, 32, 1, 0, 8, mins, maxs));
    const double expectedMin[] = {0, 0.38268343236508977173, -0.92387953251128675613, -1};
    const double expectedMax[] = {0.92387953251128675613, 1, 0, -0.38268343236508977173};
    for (size_t bin = 0; bin < 8; ++bin) {
        CHECK(near(mins[bin], expectedMin[bin % 4], 2e-7));
        CHECK(near(maxs[bin], expectedMax[bin % 4], 2e-7));
    }
}

int main(void)
{
    sine_values();
    hand_calculated_bins();
    all_small_partitions();
    invalid_inputs_preserve_outputs();
    original_preview();
    printf("PASS studio-waveform checks=%u scope=original-application-helper\n", checks);
    return EXIT_SUCCESS;
}
