/*
 * Original contract tests for the double-precision vector arithmetic APIs.
 * Sources: Apple's public API pages (vdsp_vaddd, vdsp_vsubd, vdsp_vmuld,
 * vdsp_vsmuld, vdsp_vsaddd, vdsp_vsmad) under
 * https://developer.apple.com/documentation/accelerate/
 * Strides: controlling-vdsp-operations-with-stride
 * In-place operation: vdsp-library
 * Fixtures are independently chosen and use exactly representable values.
 */

#include <vDSP/vDSP.h>
#include <stdio.h>
#include <string.h>

typedef void (*BinaryOp)(const double*, vDSP_Stride, const double*,
                         vDSP_Stride, double*, vDSP_Stride, vDSP_Length);
typedef void (*ScalarOp)(const double*, vDSP_Stride, const double*, double*,
                         vDSP_Stride, vDSP_Length);

static int failures;
static unsigned checks;

static void equal(const char* name, const double* actual,
                  const double* expected, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        ++checks;
        if (actual[i] != expected[i]) {
            fprintf(stderr, "%s[%zu]: got %.17g, expected %.17g\n",
                    name, i, actual[i], expected[i]);
            ++failures;
        }
    }
}

static void binary_contracts(void)
{
    const struct {
        const char* name;
        BinaryOp call;
        double expected[4];
    } cases[] = {
        {"vaddD", vDSP_vaddD, {9.25, -3.5, 7.75, 3.75}},
        /* The first argument is subtracted from the second. */
        {"vsubD", vDSP_vsubD, {4.75, 7.5, -9.25, -12.75}},
        {"vmulD", vDSP_vmulD, {15.75, -11, -6.375, -37.125}},
    };
    const double a[] = {2.25, -5.5, 8.5, 8.25};
    const double b[] = {7, 2, -0.75, -4.5};
    const double wide_a[] = {2.25, 901, -5.5, 902, 8.5, 903, 8.25};
    const double reverse_b[] = {-4.5, 904, -0.75, 905, 2, 906, 7};
    for (size_t k = 0; k < sizeof(cases) / sizeof(cases[0]); ++k) {
        double out[] = {0, 0, 0, 0};
        cases[k].call(a, 1, b, 1, out, 1, 4);
        equal(cases[k].name, out, cases[k].expected, 4);

        double wide_out[] = {911, 912, 913, 914, 915, 916, 917, 918, 919};
        const double expected_wide[] = {911, cases[k].expected[3], 913,
            cases[k].expected[2], 915, cases[k].expected[1], 917,
            cases[k].expected[0], 919};
        cases[k].call(wide_a, 2, reverse_b + 6, -2, wide_out + 7, -2, 4);
        equal(cases[k].name, wide_out, expected_wide, 9);

        double inplace[4];
        memcpy(inplace, a, sizeof(inplace));
        cases[k].call(inplace, 1, b, 1, inplace, 1, 4);
        equal(cases[k].name, inplace, cases[k].expected, 4);
        memcpy(inplace, b, sizeof(inplace));
        cases[k].call(a, 1, inplace, 1, inplace, 1, 4);
        equal(cases[k].name, inplace, cases[k].expected, 4);

        const double guard[] = {77, 78};
        double empty[] = {77, 78};
        cases[k].call(a, 1, b, 1, empty, 1, 0);
        equal(cases[k].name, empty, guard, 2);
        cases[k].call(a, 1, b, 1, empty, 1, 1);
        equal(cases[k].name, empty, cases[k].expected, 1);
        equal(cases[k].name, empty + 1, guard + 1, 1);
    }
}

static void scalar_contracts(void)
{
    const struct {
        const char* name;
        ScalarOp call;
        double expected[4];
    } cases[] = {
        {"vsmulD", vDSP_vsmulD, {-4.5, 11, -17, -16.5}},
        {"vsaddD", vDSP_vsaddD, {0.25, -7.5, 6.5, 6.25}},
    };
    const double a[] = {2.25, -5.5, 8.5, 8.25};
    const double backwards[] = {8.25, 999, 8.5, 999, -5.5, 999, 2.25};
    const double scalar = -2;
    for (size_t k = 0; k < sizeof(cases) / sizeof(cases[0]); ++k) {
        double out[4];
        cases[k].call(a, 1, &scalar, out, 1, 4);
        equal(cases[k].name, out, cases[k].expected, 4);
        double wide_out[] = {99, 99, 99, 99, 99, 99, 99, 99, 99};
        const double expected_wide[] = {99, cases[k].expected[0], 99,
            cases[k].expected[1], 99, cases[k].expected[2], 99,
            cases[k].expected[3], 99};
        cases[k].call(backwards + 6, -2, &scalar, wide_out + 1, 2, 4);
        equal(cases[k].name, wide_out, expected_wide, 9);
        double inplace[4];
        memcpy(inplace, a, sizeof(inplace));
        cases[k].call(inplace, 1, &scalar, inplace, 1, 4);
        equal(cases[k].name, inplace, cases[k].expected, 4);

        double empty[] = {77, 78};
        const double guard[] = {77, 78};
        cases[k].call(a, 1, &scalar, empty, 1, 0);
        equal(cases[k].name, empty, guard, 2);
        cases[k].call(a, 1, &scalar, empty, 1, 1);
        equal(cases[k].name, empty, cases[k].expected, 1);
        equal(cases[k].name, empty + 1, guard + 1, 1);
    }
}

static void multiply_add_contracts(void)
{
    const double a[] = {2.25, -5.5, 8.5, 8.25};
    const double c[] = {7, 2, -0.75, -4.5};
    const double scalar = -2;
    const double expected[] = {2.5, 13, -17.75, -21};
    double out[4];
    vDSP_vsmaD(a, 1, &scalar, c, 1, out, 1, 4);
    equal("vsmaD", out, expected, 4);
    const double wide_a[] = {8.25, 991, 8.5, 992, -5.5, 993, 2.25};
    const double wide_c[] = {7, 994, 2, 995, -0.75, 996, -4.5};
    double wide_out[] = {99, 99, 99, 99, 99, 99, 99, 99, 99};
    const double expected_wide[] = {99, -21, 99, -17.75, 99, 13, 99, 2.5, 99};
    vDSP_vsmaD(wide_a + 6, -2, &scalar, wide_c, 2, wide_out + 7, -2, 4);
    equal("vsmaD strides", wide_out, expected_wide, 9);
    memcpy(out, a, sizeof(out));
    vDSP_vsmaD(out, 1, &scalar, c, 1, out, 1, 4);
    equal("vsmaD inplace A", out, expected, 4);
    memcpy(out, c, sizeof(out));
    vDSP_vsmaD(a, 1, &scalar, out, 1, out, 1, 4);
    equal("vsmaD inplace C", out, expected, 4);
    double empty[] = {77, 78};
    const double guard[] = {77, 78};
    vDSP_vsmaD(a, 1, &scalar, c, 1, empty, 1, 0);
    equal("vsmaD empty", empty, guard, 2);
    vDSP_vsmaD(a, 1, &scalar, c, 1, empty, 1, 1);
    equal("vsmaD singleton", empty, expected, 1);
    equal("vsmaD singleton guard", empty + 1, guard + 1, 1);
}

static void double_precision_contracts(void)
{
    const double a = 0x1.0000000001p0;
    const double one = 1, two = 2;
    const double sum = 0x1.00000000008p1;
    const double difference = 0x1p-40;
    const double product = 0x1.0000000001p1;
    const double affine = 0x1.8000000001p1;
    double result;
    vDSP_vaddD(&a, 1, &one, 1, &result, 1, 1);
    equal("vaddD precision", &result, &sum, 1);
    vDSP_vsubD(&one, 1, &a, 1, &result, 1, 1);
    equal("vsubD precision", &result, &difference, 1);
    vDSP_vmulD(&a, 1, &two, 1, &result, 1, 1);
    equal("vmulD precision", &result, &product, 1);
    vDSP_vsmulD(&a, 1, &two, &result, 1, 1);
    equal("vsmulD precision", &result, &product, 1);
    vDSP_vsaddD(&a, 1, &one, &result, 1, 1);
    equal("vsaddD precision", &result, &sum, 1);
    vDSP_vsmaD(&a, 1, &two, &one, 1, &result, 1, 1);
    equal("vsmaD precision", &result, &affine, 1);
}

int main(void)
{
    binary_contracts();
    scalar_contracts();
    multiply_add_contracts();
    double_precision_contracts();
    if (failures)
        return 1;
    printf("vDSP double arithmetic: %u checks passed\n", checks);
    return 0;
}
