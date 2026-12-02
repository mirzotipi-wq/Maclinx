/* Original public-API numerical contracts. The oracle is a direct long-double
 * DFT, hand-worked four-point windows and independent sine-squared identities.
 * See SPECTRAL.md for public contracts, tolerances and unsupported behavior.
 */
#include <vDSP/vDSP.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t checks, failures;
static long double maximumFloatError, maximumDoubleError;
static const float guardF = -9876.5f;
static const double guardD = -9876.5;

static void check(int condition, const char *name)
{
    ++checks;
    if (!condition) {
        if (failures < 20)
            fprintf(stderr, "FAIL %s\n", name);
        ++failures;
    }
}

static void nearValue(long double actual, long double expected,
                      long double tolerance, const char *name, int precision)
{
    const long double error = fabsl(actual - expected);
    if (isfinite(error)) {
        long double *maximum = precision ? &maximumDoubleError : &maximumFloatError;
        if (error > *maximum)
            *maximum = error;
    }
    const int good = isfinite(actual) && isfinite(expected) && error <= tolerance;
    if (!good && failures < 20)
        fprintf(stderr, "  got %.18Lg expected %.18Lg tolerance %.3Lg\n",
                actual, expected, tolerance);
    check(good, name);
}

typedef void (*WindowF)(float *, vDSP_Length, int);
typedef void (*WindowD)(double *, vDSP_Length, int);

static void windows(void)
{
    const WindowF floatFunctions[] = {
        vDSP_hann_window, vDSP_hann_window, vDSP_hamm_window, vDSP_blkman_window
    };
    const WindowD doubleFunctions[] = {
        vDSP_hann_windowD, vDSP_hann_windowD, vDSP_hamm_windowD, vDSP_blkman_windowD
    };
    const int flags[] = {vDSP_HANN_DENORM, vDSP_HANN_NORM, 0, 0};
    const long double quarters[4][4] = {
        {0, 0.5L, 1, 0.5L}, {0, 0.8165L, 1.633L, 0.8165L},
        {0.08L, 0.54L, 1, 0.54L}, {0, 0.34L, 1, 0.34L}
    };
    const size_t lengths[] = {0, 1, 2, 3, 4, 5, 7, 8, 15, 16, 31, 64, 127, 256, 1024};
    const long double pi = acosl(-1.0L);
    check(vDSP_HALF_WINDOW == 1 && vDSP_HANN_DENORM == 0 && vDSP_HANN_NORM == 2,
          "public window flag values");
    for (size_t kind = 0; kind < 4; ++kind) {
        float quarterF[4];
        double quarterD[4];
        floatFunctions[kind](quarterF, 4, flags[kind]);
        doubleFunctions[kind](quarterD, 4, flags[kind]);
        for (size_t i = 0; i < 4; ++i) {
            nearValue(quarterF[i], quarters[kind][i], 2e-7L, "hand window float", 0);
            nearValue(quarterD[i], quarters[kind][i], 3e-15L, "hand window double", 1);
        }
        for (size_t c = 0; c < sizeof(lengths) / sizeof(lengths[0]); ++c) {
            const size_t n = lengths[c];
            float *f = malloc((n + 2) * sizeof(*f));
            double *d = malloc((n + 2) * sizeof(*d));
            check(f && d, "window fixture allocation");
            if (!f || !d) {
                free(f); free(d);
                return;
            }
            for (int half = 0; half <= 1; ++half) {
                const size_t written = half ? n / 2 + n % 2 : n;
                for (size_t i = 0; i < n + 2; ++i) {
                    f[i] = guardF; d[i] = guardD;
                }
                const int option = flags[kind] | (half ? vDSP_HALF_WINDOW : 0);
                floatFunctions[kind](f + 1, n, option);
                doubleFunctions[kind](d + 1, n, option);
                check(f[0] == guardF && d[0] == guardD, "window leading guards");
                for (size_t i = 0; i < written; ++i) {
                    const long double s = sinl(pi * (long double)i / n);
                    const long double square = s * s;
                    long double expected;
                    switch (kind) {
                    case 0: expected = square; break;
                    case 1: expected = 1.633L * square; break;
                    case 2: expected = 0.08L + 0.92L * square; break;
                    default: expected = 0.36L * square + 0.64L * square * square; break;
                    }
                    nearValue(f[i + 1], expected, 2e-7L, "independent window float", 0);
                    nearValue(d[i + 1], expected, 3e-15L, "independent window double", 1);
                }
                for (size_t i = written + 1; i < n + 2; ++i)
                    check(f[i] == guardF && d[i] == guardD, "half-window tail untouched");
            }
            free(f); free(d);
        }

        float f[3] = {guardF, guardF, guardF};
        double d[3] = {guardD, guardD, guardD};
        floatFunctions[kind](NULL, 8, flags[kind]);
        doubleFunctions[kind](NULL, 8, flags[kind]);
        floatFunctions[kind]((float *)(uintptr_t)(UINTPTR_MAX - sizeof(float) + 1),
                             2, flags[kind]);
        doubleFunctions[kind]((double *)(uintptr_t)(UINTPTR_MAX - sizeof(double) + 1),
                              2, flags[kind]);
        floatFunctions[kind](f, 0, flags[kind]);
        doubleFunctions[kind](d, 0, flags[kind]);
        floatFunctions[kind](f, ULONG_MAX, flags[kind] | vDSP_HALF_WINDOW);
        doubleFunctions[kind](d, ULONG_MAX, flags[kind] | vDSP_HALF_WINDOW);
        floatFunctions[kind](f, 3, 4);
        doubleFunctions[kind](d, 3, 4);
        for (size_t i = 0; i < 3; ++i)
            check(f[i] == guardF && d[i] == guardD, "window defensive invalid input");
    }
}

/* Separate O(N^2) summation, no FFT weights, permutations or butterfly code. */
static void directDFT(const double *real, const double *imag, size_t n,
                      FFTDirection direction, long double *outReal,
                      long double *outImag)
{
    const long double angleStep = -direction * 2.0L * acosl(-1.0L) / n;
    for (size_t k = 0; k < n; ++k) {
        long double re = 0, im = 0;
        for (size_t j = 0; j < n; ++j) {
            const long double phase = angleStep * k * j;
            const long double c = cosl(phase), s = sinl(phase);
            re += real[j] * c - imag[j] * s;
            im += real[j] * s + imag[j] * c;
        }
        outReal[k] = re;
        outImag[k] = im;
    }
}

static size_t magnitude(vDSP_Stride stride)
{
    return (size_t)(stride < 0 ? -stride : stride); /* fixture strides are small */
}

static size_t offsetAt(size_t n, vDSP_Stride stride, size_t index)
{
    return 1 + (stride > 0 ? index : n - 1 - index) * magnitude(stride);
}

static int isElement(size_t offset, size_t n, vDSP_Stride stride)
{
    return offset >= 1 && (offset - 1) % magnitude(stride) == 0 &&
           (offset - 1) / magnitude(stride) < n;
}

enum transformMode { inPlace, outOfPlace, exactAlias };

static void complexCase(vDSP_Length log2n, vDSP_Length setupLog2,
                        vDSP_Stride inputStride, vDSP_Stride outputStride,
                        FFTDirection direction, enum transformMode mode)
{
    const size_t n = (size_t)1 << log2n;
    const size_t inputCount = 3 + (n - 1) * magnitude(inputStride);
    const size_t outputCount = 3 + (n - 1) * magnitude(outputStride);
    FFTSetup setup = vDSP_create_fftsetup(setupLog2, kFFTRadix2);
    FFTSetupD setupD = vDSP_create_fftsetupD(setupLog2, kFFTRadix2);
    float *inFR = malloc(inputCount * sizeof(float));
    float *inFI = malloc(inputCount * sizeof(float));
    float *outFR = malloc(outputCount * sizeof(float));
    float *outFI = malloc(outputCount * sizeof(float));
    double *inDR = malloc(inputCount * sizeof(double));
    double *inDI = malloc(inputCount * sizeof(double));
    double *outDR = malloc(outputCount * sizeof(double));
    double *outDI = malloc(outputCount * sizeof(double));
    double *sourceR = malloc(n * sizeof(double)), *sourceI = malloc(n * sizeof(double));
    long double *expectedR = malloc(n * sizeof(long double));
    long double *expectedI = malloc(n * sizeof(long double));
    const int allocated = setup && setupD && inFR && inFI && outFR && outFI &&
                          inDR && inDI && outDR && outDI && sourceR && sourceI &&
                          expectedR && expectedI;
    check(allocated, "FFT fixture/setup allocation");
    if (!allocated)
        goto done;
    for (size_t i = 0; i < inputCount; ++i) {
        inFR[i] = inFI[i] = guardF;
        inDR[i] = inDI[i] = guardD;
    }
    for (size_t i = 0; i < outputCount; ++i) {
        outFR[i] = outFI[i] = guardF;
        outDR[i] = outDI[i] = guardD;
    }
    for (size_t i = 0; i < n; ++i) {
        /* Binary fractions, exactly representable in both production types. */
        sourceR[i] = ((int)((17 * i + 3) % 29) - 14) / 16.0;
        sourceI[i] = ((int)((7 * i + 5) % 23) - 11) / 8.0;
        const size_t at = offsetAt(n, inputStride, i);
        inFR[at] = (float)sourceR[i]; inFI[at] = (float)sourceI[i];
        inDR[at] = sourceR[i]; inDI[at] = sourceI[i];
    }
    directDFT(sourceR, sourceI, n, direction, expectedR, expectedI);
    DSPSplitComplex a = {inFR + offsetAt(n, inputStride, 0),
                         inFI + offsetAt(n, inputStride, 0)};
    DSPDoubleSplitComplex ad = {inDR + offsetAt(n, inputStride, 0),
                               inDI + offsetAt(n, inputStride, 0)};
    DSPSplitComplex c = mode == outOfPlace
        ? (DSPSplitComplex){outFR + offsetAt(n, outputStride, 0),
                            outFI + offsetAt(n, outputStride, 0)} : a;
    DSPDoubleSplitComplex cd = mode == outOfPlace
        ? (DSPDoubleSplitComplex){outDR + offsetAt(n, outputStride, 0),
                                  outDI + offsetAt(n, outputStride, 0)} : ad;
    const vDSP_Stride resultStride = mode == outOfPlace ? outputStride : inputStride;
    if (mode == inPlace) {
        vDSP_fft_zip(setup, &c, resultStride, log2n, direction);
        vDSP_fft_zipD(setupD, &cd, resultStride, log2n, direction);
    } else {
        vDSP_fft_zop(setup, &a, inputStride, &c, resultStride, log2n, direction);
        vDSP_fft_zopD(setupD, &ad, inputStride, &cd, resultStride, log2n, direction);
    }
    for (size_t i = 0; i < n; ++i) {
        const long at = (long)i * resultStride;
        nearValue(c.realp[at], expectedR[i], 8e-7L * n, "DFT real float", 0);
        nearValue(c.imagp[at], expectedI[i], 8e-7L * n, "DFT imag float", 0);
        nearValue(cd.realp[at], expectedR[i], 2e-14L * n, "DFT real double", 1);
        nearValue(cd.imagp[at], expectedI[i], 2e-14L * n, "DFT imag double", 1);
    }
    vDSP_fft_zip(setup, &c, resultStride, log2n, -direction);
    vDSP_fft_zipD(setupD, &cd, resultStride, log2n, -direction);
    for (size_t i = 0; i < n; ++i) {
        const long at = (long)i * resultStride;
        nearValue(c.realp[at] / (long double)n, sourceR[i], 2e-6L * (1 + log2n),
                  "complex N roundtrip real float", 0);
        nearValue(c.imagp[at] / (long double)n, sourceI[i], 2e-6L * (1 + log2n),
                  "complex N roundtrip imag float", 0);
        nearValue(cd.realp[at] / (long double)n, sourceR[i], 2e-14L * (1 + log2n),
                  "complex N roundtrip real double", 1);
        nearValue(cd.imagp[at] / (long double)n, sourceI[i], 2e-14L * (1 + log2n),
                  "complex N roundtrip imag double", 1);
        if (mode == outOfPlace) {
            const size_t source = offsetAt(n, inputStride, i);
            check(inFR[source] == sourceR[i] && inFI[source] == sourceI[i] &&
                  inDR[source] == sourceR[i] && inDI[source] == sourceI[i],
                  "out-of-place input immutable");
        }
    }
    for (size_t i = 0; i < inputCount; ++i)
        if (!isElement(i, n, inputStride))
            check(inFR[i] == guardF && inFI[i] == guardF &&
                  inDR[i] == guardD && inDI[i] == guardD, "FFT input guards and stride gaps");
    for (size_t i = 0; i < outputCount; ++i)
        if (mode != outOfPlace || !isElement(i, n, outputStride))
            check(outFR[i] == guardF && outFI[i] == guardF &&
                  outDR[i] == guardD && outDI[i] == guardD, "FFT output guards and stride gaps");
done:
    free(inFR); free(inFI); free(outFR); free(outFI);
    free(inDR); free(inDI); free(outDR); free(outDI);
    free(sourceR); free(sourceI); free(expectedR); free(expectedI);
    vDSP_destroy_fftsetup(setup); vDSP_destroy_fftsetupD(setupD);
}

static void knownSpectra(void)
{
    enum { n = 1024 };
    float real[n], imag[n];
    double realD[n], imagD[n];
    FFTSetup setup = vDSP_create_fftsetup(12, kFFTRadix2);
    FFTSetupD setupD = vDSP_create_fftsetupD(12, kFFTRadix2);
    check(setup && setupD, "known-spectrum setup");
    if (!setup || !setupD) {
        vDSP_destroy_fftsetup(setup); vDSP_destroy_fftsetupD(setupD);
        return;
    }
    const long double tau = 2 * acosl(-1.0L);
    for (int direction = -1; direction <= 1; direction += 2) {
        for (int pattern = 0; pattern < 5; ++pattern) {
            for (size_t i = 0; i < n; ++i) {
                long double r = 0, im = 0;
                if (pattern == 1) { r = 2.5; im = -0.25; }
                if (pattern == 2 && i == 0) { r = 1.25; im = -0.75; }
                if (pattern == 3 && i == 3) r = 1;
                if (pattern == 4) { r = cosl(tau * 13 * i / n); im = sinl(tau * 13 * i / n); }
                real[i] = (float)r; imag[i] = (float)im;
                realD[i] = (double)r; imagD[i] = (double)im;
            }
            DSPSplitComplex z = {real, imag};
            DSPDoubleSplitComplex zd = {realD, imagD};
            vDSP_fft_zip(setup, &z, 1, 10, direction);
            vDSP_fft_zipD(setupD, &zd, 1, 10, direction);
            for (size_t k = 0; k < n; ++k) {
                long double r = 0, im = 0;
                if (pattern == 1 && k == 0) { r = n * 2.5L; im = n * -0.25L; }
                if (pattern == 2) { r = 1.25; im = -0.75; }
                if (pattern == 3) {
                    r = cosl(-direction * tau * k * 3 / n);
                    im = sinl(-direction * tau * k * 3 / n);
                }
                if (pattern == 4 && k == (direction == 1 ? 13 : n - 13)) r = n;
                nearValue(real[k], r, 8e-7L * n, "closed spectrum real float", 0);
                nearValue(imag[k], im, 8e-7L * n, "closed spectrum imag float", 0);
                nearValue(realD[k], r, 2e-14L * n, "closed spectrum real double", 1);
                nearValue(imagD[k], im, 2e-14L * n, "closed spectrum imag double", 1);
            }
        }
    }
    vDSP_destroy_fftsetup(setup); vDSP_destroy_fftsetupD(setupD);
}

static void interleavedAndInvalid(void)
{
    FFTSetup setup = vDSP_create_fftsetup(3, kFFTRadix2);
    FFTSetupD setupD = vDSP_create_fftsetupD(3, kFFTRadix2);
    check(setup && setupD, "alias/invalid setup");
    if (!setup || !setupD) {
        vDSP_destroy_fftsetup(setup); vDSP_destroy_fftsetupD(setupD);
        return;
    }
    /* Shared span, distinct scalar slots. This is a valid strided split vector. */
    float interleaved[10] = {99, 1, 0, 2, 0, 3, 0, 4, 0, 99};
    double interleavedD[10] = {99, 1, 0, 2, 0, 3, 0, 4, 0, 99};
    const double expected[8] = {10, 0, -2, 2, -2, 0, -2, -2};
    DSPSplitComplex z = {interleaved + 1, interleaved + 2};
    DSPDoubleSplitComplex zd = {interleavedD + 1, interleavedD + 2};
    vDSP_fft_zip(setup, &z, 2, 2, kFFTDirection_Forward);
    vDSP_fft_zipD(setupD, &zd, 2, 2, kFFTDirection_Forward);
    for (size_t i = 0; i < 8; ++i) {
        nearValue(interleaved[i + 1], expected[i], 1e-6L, "interleaved hand DFT float", 0);
        nearValue(interleavedD[i + 1], expected[i], 1e-14L, "interleaved hand DFT double", 1);
    }
    check(interleaved[0] == 99 && interleaved[9] == 99 &&
          interleavedD[0] == 99 && interleavedD[9] == 99, "interleaved guards");

    float f[64], beforeF[64];
    double d[64], beforeD[64];
    for (size_t i = 0; i < 64; ++i) { f[i] = (float)i; d[i] = (double)i; }
    memcpy(beforeF, f, sizeof(f)); memcpy(beforeD, d, sizeof(d));
    z = (DSPSplitComplex){f, f + 24};
    zd = (DSPDoubleSplitComplex){d, d + 24};
    const vDSP_Stride invalidStrides[] = {0, LONG_MAX, LONG_MIN};
    for (size_t i = 0; i < 3; ++i) {
        vDSP_fft_zip(setup, &z, invalidStrides[i], 3, 1);
        vDSP_fft_zipD(setupD, &zd, invalidStrides[i], 3, 1);
    }
    vDSP_fft_zip(setup, &z, 1, ULONG_MAX, 1);
    vDSP_fft_zipD(setupD, &zd, 1, ULONG_MAX, 1);
    vDSP_fft_zip(setup, &z, 1, 4, 1);
    vDSP_fft_zipD(setupD, &zd, 1, 4, 1);
    vDSP_fft_zip(setup, &z, 1, 3, 0);
    vDSP_fft_zipD(setupD, &zd, 1, 3, 0);
    vDSP_fft_zip(NULL, &z, 1, 3, 1);
    vDSP_fft_zipD(NULL, &zd, 1, 3, 1);
    vDSP_fft_zip(setup, NULL, 1, 3, 1);
    vDSP_fft_zipD(setupD, NULL, 1, 3, 1);
    DSPSplitComplex missing = {NULL, f + 24};
    DSPDoubleSplitComplex missingD = {NULL, d + 24};
    vDSP_fft_zip(setup, &missing, 1, 3, 1);
    vDSP_fft_zipD(setupD, &missingD, 1, 3, 1);
    missing = (DSPSplitComplex){f, NULL};
    missingD = (DSPDoubleSplitComplex){d, NULL};
    vDSP_fft_zip(setup, &missing, 1, 3, 1);
    vDSP_fft_zipD(setupD, &missingD, 1, 3, 1);
    DSPSplitComplex wrapping = {(float *)(uintptr_t)(UINTPTR_MAX - sizeof(float) + 1), f + 24};
    DSPDoubleSplitComplex wrappingD = {(double *)(uintptr_t)(UINTPTR_MAX - sizeof(double) + 1), d + 24};
    vDSP_fft_zip(setup, &wrapping, 1, 3, 1);
    vDSP_fft_zipD(setupD, &wrappingD, 1, 3, 1);
    wrapping.realp = (float *)(uintptr_t)sizeof(float);
    wrappingD.realp = (double *)(uintptr_t)sizeof(double);
    vDSP_fft_zip(setup, &wrapping, -2, 3, 1);
    vDSP_fft_zipD(setupD, &wrappingD, -2, 3, 1);
    DSPSplitComplex same = {f, f};
    DSPDoubleSplitComplex sameD = {d, d};
    vDSP_fft_zip(setup, &same, 1, 3, 1);
    vDSP_fft_zipD(setupD, &sameD, 1, 3, 1);
    DSPSplitComplex overlapping = {f, f + 1};
    DSPDoubleSplitComplex overlappingD = {d, d + 1};
    vDSP_fft_zip(setup, &overlapping, 1, 3, 1);
    vDSP_fft_zipD(setupD, &overlappingD, 1, 3, 1);
    DSPSplitComplex shifted = {f + 1, f + 25};
    DSPDoubleSplitComplex shiftedD = {d + 1, d + 25};
    vDSP_fft_zop(setup, &z, 1, &shifted, 1, 3, 1);
    vDSP_fft_zopD(setupD, &zd, 1, &shiftedD, 1, 3, 1);
    vDSP_fft_zop(setup, &z, 1, &z, 2, 3, 1);
    vDSP_fft_zopD(setupD, &zd, 1, &zd, 2, 3, 1);
    vDSP_fft_zop(setup, NULL, 1, &z, 1, 3, 1);
    vDSP_fft_zopD(setupD, NULL, 1, &zd, 1, 3, 1);
    vDSP_fft_zop(setup, &z, 1, NULL, 1, 3, 1);
    vDSP_fft_zopD(setupD, &zd, 1, NULL, 1, 3, 1);
    check(memcmp(f, beforeF, sizeof(f)) == 0, "invalid float inputs preserve buffers");
    check(memcmp(d, beforeD, sizeof(d)) == 0, "invalid double inputs preserve buffers");
    check(vDSP_create_fftsetup(31, kFFTRadix2) == NULL, "float unsupported exponent");
    check(vDSP_create_fftsetupD(31, kFFTRadix2) == NULL, "double unsupported exponent");
    check(vDSP_create_fftsetupD(ULONG_MAX, kFFTRadix2) == NULL, "double shift overflow refused");
    check(vDSP_create_fftsetupD(3, kFFTRadix3) == NULL, "double radix 3 refused");
    check(vDSP_create_fftsetupD(3, kFFTRadix5) == NULL, "double radix 5 refused");
    vDSP_destroy_fftsetup(NULL); vDSP_destroy_fftsetupD(NULL);
    vDSP_destroy_fftsetup(setup); vDSP_destroy_fftsetupD(setupD);
}

int main(void)
{
    windows();
    for (vDSP_Length log2n = 0; log2n <= 8; ++log2n) {
        for (int direction = -1; direction <= 1; direction += 2) {
            complexCase(log2n, log2n, 1, 1, direction, inPlace);
            complexCase(log2n, 10, 3, 1, direction, inPlace);
            complexCase(log2n, 10, -2, 1, direction, inPlace);
            complexCase(log2n, 10, 2, 3, direction, outOfPlace);
            complexCase(log2n, 10, -2, 1, direction, outOfPlace);
            complexCase(log2n, 10, 1, -3, direction, outOfPlace);
            complexCase(log2n, 10, -3, -3, direction, exactAlias);
        }
    }
    knownSpectra();
    interleavedAndInvalid();
    printf("%s vdsp-spectral checks=%zu failures=%zu max_float_abs_error=%.9Lg "
           "max_double_abs_error=%.9Lg scope=actual-vdsp-cpu-source\n",
           failures ? "FAIL" : "PASS", checks, failures,
           maximumFloatError, maximumDoubleError);
    return failures ? 1 : 0;
}
