/* SPDX-License-Identifier: GPL-3.0-or-later
 * Original signal helpers for the Maclinx Studio reference workload.
 */
#ifndef MACLINX_STUDIO_WAVEFORM_H
#define MACLINX_STUDIO_WAVEFORM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Unit-amplitude sine at sampleIndex. The rate must be finite and positive;
 * frequency must be finite and in [0, sampleRate / 2]. Invalid input returns
 * NAN. The index may span the full uint64_t range. No phase state is retained.
 */
double MXStudioSampleAt(double frequency, double sampleRate, uint64_t sampleIndex);

/* Min/max envelope of one channel in an interleaved float array. Bin b contains
 * frames [floor(b * frames / bins), floor((b + 1) * frames / bins)).
 *
 * Requires frames > 0, channels > 0, channel < channels, 1 <= bins <= frames,
 * and finite selected-channel samples. Unselected channels are not examined.
 * The caller supplies valid samples[frames * channels], mins[bins], maxs[bins].
 * Input/output ranges and the two output ranges must not overlap.
 *
 * Returns 1 on success. Returns 0 for invalid dimensions, null pointers,
 * unrepresentable byte ranges, overlap or nonfinite selected samples, leaving
 * both output arrays unchanged. Performs no allocation.
 */
int MXStudioWaveformBins(const float *samples, size_t frames, size_t channels,
                        size_t channel, size_t bins, float *mins, float *maxs);

#ifdef __cplusplus
}
#endif

#endif
