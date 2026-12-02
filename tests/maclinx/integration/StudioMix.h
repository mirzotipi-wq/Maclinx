/* SPDX-License-Identifier: GPL-3.0-or-later
 * Original application helper shared by Studio and integration probes.
 * This is not a framework compatibility implementation.
 */
#ifndef MACLINX_STUDIO_MIX_H
#define MACLINX_STUDIO_MIX_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

enum {
    MXStudioMixMaximumTracks = 64,
    MXStudioMixMaximumFrames = 4096,
    MXStudioMeasureMaximumFrames = 1048576
};
typedef enum MXStudioMixStatus {
    MXStudioMixSuccess = 0,
    MXStudioMixInvalidArgument = 1,
    MXStudioMixNonFinite = 2,
    MXStudioMixOverflow = 3,
    MXStudioMixOverlap = 4
} MXStudioMixStatus;

typedef struct MXStudioMixInput {
    const float *samples; /* frames * 2 interleaved stereo values */
    float gain;          /* finite [0, 2] */
    float pan;           /* finite [-1, 1] */
    int muted;           /* 0 or 1; a muted input may have NULL samples */
} MXStudioMixInput;

typedef struct MXStudioMeter {
    double rms[2];
    double peak[2];
} MXStudioMeter;

/* Same constant-power law as OriginalDSP: left gain*cos((pan+1)*pi/4),
 * right gain*sin((pan+1)*pi/4). Channels are scaled separately without crossfeed
 * or limiting. Track order fixes summation order. All provided samples must be
 * finite, including non-NULL muted input. NULL muted input contributes silence.
 * Output is disjoint from sample and descriptor storage. Failure leaves output
 * unchanged. Zero inputs produce silence; zero frames require no sample/output
 * storage, but counts/parameters are checked. The caller keeps descriptors and
 * samples unchanged during the call. No allocation, lock or I/O.
 */
MXStudioMixStatus MXStudioMixStereo(const MXStudioMixInput *inputs,
                                   size_t inputCount, size_t frames,
                                   float *output);

/* Measures full prepared buffers up to MXStudioMeasureMaximumFrames. Zero
 * frames yield zero RMS/peak without sample storage. Failure preserves meter.
 * Meter storage and nonempty sample storage are disjoint.
 */
MXStudioMixStatus MXStudioMeasureStereo(const float *samples, size_t frames,
                                       MXStudioMeter *meter);
#ifdef __cplusplus
}
#endif
#endif
