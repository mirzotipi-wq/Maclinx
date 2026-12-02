/* Original scalar radix-2 double complex transforms. The setup contains only
 * immutable weights; execution allocates no storage and acquires no locks.
 * Public signs, packing and unscaled inverse: see tests/SPECTRAL.md.
 */
#include <vDSP/vDSP.h>
#include <math.h>
#include <stdlib.h>
#include "checked_span.h"

struct OpaqueFFTSetupD {
    vDSP_Length maximumLog2;
    double *realWeights;
    double *imagWeights;
};

FFTSetupD vDSP_create_fftsetupD(vDSP_Length maximumLog2, FFTRadix radix)
{
    /* Match the existing float setup's bounded radix-2 size range. */
    if (radix != kFFTRadix2 || maximumLog2 >= 31 ||
        maximumLog2 >= sizeof(size_t) * CHAR_BIT)
        return NULL;
    const size_t length = (size_t)1 << maximumLog2;
    const size_t weightCount = length / 2 + 1;
    if (weightCount > SIZE_MAX / sizeof(double))
        return NULL;
    FFTSetupD setup = malloc(sizeof(*setup));
    if (!setup)
        return NULL;
    setup->maximumLog2 = maximumLog2;
    setup->realWeights = malloc(weightCount * sizeof(double));
    setup->imagWeights = malloc(weightCount * sizeof(double));
    if (!setup->realWeights || !setup->imagWeights) {
        vDSP_destroy_fftsetupD(setup);
        return NULL;
    }
    for (size_t i = 0; i < weightCount; ++i) {
        const double angle = -6.283185307179586476925286766559 *
                             ((double)i / (double)length);
        setup->realWeights[i] = cos(angle);
        setup->imagWeights[i] = sin(angle);
    }
    return setup;
}

void vDSP_destroy_fftsetupD(FFTSetupD setup)
{
    if (setup) {
        free(setup->realWeights);
        free(setup->imagWeights);
        free(setup);
    }
}

static void transformD(FFTSetupD setup, const DSPDoubleSplitComplex *data,
                       vDSP_Stride stride, vDSP_Length log2Length,
                       FFTDirection direction)
{
    const size_t length = (size_t)1 << log2Length;
    size_t reversed = 0;
    for (size_t index = 1; index < length; ++index) {
        size_t digit = length >> 1;
        while (reversed & digit) {
            reversed ^= digit;
            digit >>= 1;
        }
        reversed ^= digit;
        if (index < reversed) {
            const long a = (long)index * stride;
            const long b = (long)reversed * stride;
            const double real = data->realp[a], imag = data->imagp[a];
            data->realp[a] = data->realp[b];
            data->imagp[a] = data->imagp[b];
            data->realp[b] = real;
            data->imagp[b] = imag;
        }
    }

    for (vDSP_Length level = 1; level <= log2Length; ++level) {
        const size_t group = (size_t)1 << level;
        const size_t half = group >> 1;
        const size_t weightStep = (size_t)1 << (setup->maximumLog2 - level);
        for (size_t offset = 0; offset < half; ++offset) {
            const double wr = setup->realWeights[offset * weightStep];
            const double wi = direction * setup->imagWeights[offset * weightStep];
            for (size_t first = offset; first < length; first += group) {
                const long a = (long)first * stride;
                const long b = (long)(first + half) * stride;
                const double ar = data->realp[a], ai = data->imagp[a];
                const double br = data->realp[b], bi = data->imagp[b];
                const double rotatedReal = wr * br - wi * bi;
                const double rotatedImag = wr * bi + wi * br;
                data->realp[a] = ar + rotatedReal;
                data->imagp[a] = ai + rotatedImag;
                data->realp[b] = ar - rotatedReal;
                data->imagp[b] = ai - rotatedImag;
            }
        }
    }
}

void vDSP_fft_zipD(FFTSetupD setup, const DSPDoubleSplitComplex *data,
                   vDSP_Stride stride, vDSP_Length log2Length,
                   FFTDirection direction)
{
    struct vdspSpan spans[2];
    if (!setup || !data || log2Length > setup->maximumLog2 ||
        !vdspFFTDirectionValid(direction) ||
        !vdspSplitSpans(data->realp, data->imagp, stride,
                        (size_t)1 << log2Length, sizeof(double), spans))
        return;
    transformD(setup, data, stride, log2Length, direction);
}

void vDSP_fft_zopD(FFTSetupD setup, const DSPDoubleSplitComplex *input,
                   vDSP_Stride inputStride, const DSPDoubleSplitComplex *output,
                   vDSP_Stride outputStride, vDSP_Length log2Length,
                   FFTDirection direction)
{
    struct vdspSpan inSpans[2], outSpans[2];
    if (!setup || !input || !output || log2Length > setup->maximumLog2 ||
        !vdspFFTDirectionValid(direction))
        return;
    const size_t length = (size_t)1 << log2Length;
    if (!vdspSplitSpans(input->realp, input->imagp, inputStride, length,
                        sizeof(double), inSpans) ||
        !vdspSplitSpans(output->realp, output->imagp, outputStride, length,
                        sizeof(double), outSpans))
        return;
    if (input->realp == output->realp && input->imagp == output->imagp &&
        inputStride == outputStride) {
        transformD(setup, output, outputStride, log2Length, direction);
        return;
    }
    /* Partial/shared-backing aliases are outside this out-of-place subset.
     * Refuse them before writing rather than allocating a hidden scratch copy.
     */
    if (!vdspSplitRangesDisjoint(inSpans, outSpans))
        return;
    for (size_t i = 0; i < length; ++i) {
        output->realp[(long)i * outputStride] = input->realp[(long)i * inputStride];
        output->imagp[(long)i * outputStride] = input->imagp[(long)i * inputStride];
    }
    transformD(setup, output, outputStride, log2Length, direction);
}
