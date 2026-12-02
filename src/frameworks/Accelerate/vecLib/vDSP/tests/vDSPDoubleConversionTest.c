/*
 * Original fixtures for the public double complex conversion contracts:
 * https://developer.apple.com/documentation/accelerate/vdsp_ctozd
 * https://developer.apple.com/documentation/accelerate/vdsp_ztocd
 * https://developer.apple.com/documentation/accelerate/controlling-vdsp-operations-with-stride
 * https://developer.apple.com/documentation/accelerate/vdsp-library
 * The in-place cases cover packed real-then-imaginary planes and identical
 * component views. They do not establish arbitrary partial-overlap support.
 */

#include <vDSP/vDSP.h>
#include <stdio.h>
#include <string.h>

static unsigned checks, failures;

static void equal(const char* name, double actual, double expected)
{
    ++checks;
    if (memcmp(&actual, &expected, sizeof(actual)) != 0) {
        fprintf(stderr, "%s: got %.17g, expected %.17g\n", name, actual, expected);
        ++failures;
    }
}

static void stride_contracts(void)
{
    const vDSP_Stride complex_strides[] = {2, 4, -2, -4};
    const vDSP_Stride split_strides[] = {1, 3, -1, -3};
    const vDSP_Length lengths[] = {0, 1, 2, 5};
    const double real[] = {0x1.0000000001p0, -7.25, 0.0, -0.0, 0x1p-1022};
    const double imag[] = {0x1.fffffffffffffp0, 4.5, -0.0, 0x1p-1074, -8.75};
    for (size_t a = 0; a < 4; ++a) {
        for (size_t b = 0; b < 4; ++b) {
            for (size_t k = 0; k < 4; ++k) {
                const vDSP_Stride ic = complex_strides[a];
                const vDSP_Stride iz = split_strides[b];
                const vDSP_Stride cbase = ic < 0 ? 28 : 4;
                const vDSP_Stride zbase = iz < 0 ? 28 : 4;
                const vDSP_Length n = lengths[k];
                DSPDoubleComplex input[41], output[41], expected[41];
                double r[41], i[41], er[41], ei[41];
                for (size_t j = 0; j < 41; ++j) {
                    input[j] = output[j] = expected[j] = (DSPDoubleComplex){91.25, -82.5};
                    r[j] = er[j] = 731.25;
                    i[j] = ei[j] = -652.5;
                }
                for (vDSP_Length j = 0; j < n; ++j) {
                    const vDSP_Stride cindex = cbase + (vDSP_Stride)j * (ic / 2);
                    const vDSP_Stride zindex = zbase + (vDSP_Stride)j * iz;
                    input[cindex] = expected[cindex] = (DSPDoubleComplex){real[j], imag[j]};
                    er[zindex] = real[j];
                    ei[zindex] = imag[j];
                }
                DSPDoubleSplitComplex split = {r + zbase, i + zbase};
                vDSP_ctozD(input + cbase, ic, &split, iz, n);
                for (size_t j = 0; j < 41; ++j) {
                    equal("ctozD real/guard", r[j], er[j]);
                    equal("ctozD imag/guard", i[j], ei[j]);
                    equal("ctozD input real", input[j].real, expected[j].real);
                    equal("ctozD input imag", input[j].imag, expected[j].imag);
                }
                /* Use independently prepared split data for the inverse. */
                memcpy(r, er, sizeof(r));
                memcpy(i, ei, sizeof(i));
                vDSP_ztocD(&split, iz, output + cbase, ic, n);
                for (size_t j = 0; j < 41; ++j) {
                    equal("ztocD real/guard", output[j].real, expected[j].real);
                    equal("ztocD imag/guard", output[j].imag, expected[j].imag);
                    equal("ztocD input real", r[j], er[j]);
                    equal("ztocD input imag", i[j], ei[j]);
                }
            }
        }
    }
}

static void packed_in_place_contracts(void)
{
    union {
        DSPDoubleComplex complex[65];
        double scalars[130];
    } buffer;
    /* Several odd lengths exercise permutations that are not power-of-two. */
    for (vDSP_Length n = 0; n <= 64; ++n) {
        for (vDSP_Length j = 0; j <= 64; ++j)
            buffer.complex[j] = (DSPDoubleComplex){(double)j + 0.25, -(double)j - 0.75};
        DSPDoubleSplitComplex split = {buffer.scalars, buffer.scalars + n};
        vDSP_ctozD(buffer.complex, 2, &split, 1, n);
        for (vDSP_Length j = 0; j < n; ++j) {
            equal("ctozD packed real", buffer.scalars[j], (double)j + 0.25);
            equal("ctozD packed imag", buffer.scalars[n + j], -(double)j - 0.75);
        }
        equal("ctozD packed guard real", buffer.complex[n].real, (double)n + 0.25);
        equal("ctozD packed guard imag", buffer.complex[n].imag, -(double)n - 0.75);
        /* Refill the input independently so two wrong permutations cannot cancel. */
        for (vDSP_Length j = 0; j < n; ++j) {
            buffer.scalars[j] = (double)j + 0.25;
            buffer.scalars[n + j] = -(double)j - 0.75;
        }
        vDSP_ztocD(&split, 1, buffer.complex, 2, n);
        for (vDSP_Length j = 0; j <= n; ++j) {
            equal("ztocD packed real/guard", buffer.complex[j].real, (double)j + 0.25);
            equal("ztocD packed imag/guard", buffer.complex[j].imag, -(double)j - 0.75);
        }
    }
}

static void identical_view_contracts(void)
{
    union {
        DSPDoubleComplex complex[5];
        double scalars[10];
    } buffer;
    const DSPDoubleComplex expected[] = {
        {2.25, -5.75}, {-0.0, 0.0}, {0x1.0000000001p0, 4.25},
        {-3.5, 0x1p-1074}, {8.25, -9.75}
    };
    memcpy(buffer.complex, expected, sizeof(expected));
    DSPDoubleSplitComplex split = {buffer.scalars + 8, buffer.scalars + 9};
    vDSP_ctozD(buffer.complex + 4, -2, &split, -2, 5);
    for (size_t j = 0; j < 5; ++j) {
        equal("ctozD identical real", buffer.complex[j].real, expected[j].real);
        equal("ctozD identical imag", buffer.complex[j].imag, expected[j].imag);
    }
    vDSP_ztocD(&split, -2, buffer.complex + 4, -2, 5);
    for (size_t j = 0; j < 5; ++j) {
        equal("ztocD identical real", buffer.complex[j].real, expected[j].real);
        equal("ztocD identical imag", buffer.complex[j].imag, expected[j].imag);
    }
}

int main(void)
{
    stride_contracts();
    packed_in_place_contracts();
    identical_view_contracts();
    if (failures)
        return 1;
    printf("vDSP double conversion: %u checks passed\n", checks);
    return 0;
}
