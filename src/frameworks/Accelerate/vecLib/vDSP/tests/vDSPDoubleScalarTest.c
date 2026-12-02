/*
 * Original finite-input contract fixtures for vDSP_svesqD and vDSP_vclipD.
 * Public sources:
 * https://developer.apple.com/documentation/accelerate/vdsp_svesqd
 * https://developer.apple.com/documentation/accelerate/vdsp_vclipd
 * https://developer.apple.com/documentation/accelerate/controlling-vdsp-operations-with-stride
 * https://developer.apple.com/documentation/accelerate/vdsp-library
 * Reversed clipping limits have undefined results and are deliberately omitted.
 * These fixtures make no assertion about nonfinite operands or reduction order.
 */
#include <vDSP/vDSP.h>
#include <stdio.h>
#include <string.h>

static unsigned checks, failures;
static void equal(const char* name, const double* actual, const double* expected,
                  size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        ++checks;
        if (actual[i] != expected[i]) {
            fprintf(stderr, "%s[%zu]: %.17g != %.17g\n", name, i,
                    actual[i], expected[i]);
            ++failures;
        }
    }
}

static void squares(void)
{
    const double input[] = {-2.5, 0.75, -4, 1.25};
    const double wide[] = {-2.5, 997, 0.75, 998, -4, 999, 1.25};
    const double expected = 24.375;
    double guarded[] = {81, 82, 83};
    const double expected_guarded[] = {81, 24.375, 83};
    vDSP_svesqD(input, 1, guarded + 1, 4);
    equal("sum of signed inputs squared", guarded, expected_guarded, 3);
    vDSP_svesqD(wide, 2, guarded + 1, 4);
    equal("sum positive stride", guarded + 1, &expected, 1);
    vDSP_svesqD(wide + 6, -2, guarded + 1, 4);
    equal("sum negative stride", guarded + 1, &expected, 1);
    const double singleton = 6.25;
    vDSP_svesqD(input, 1, guarded + 1, 1);
    equal("sum singleton", guarded + 1, &singleton, 1);
    const double empty = 0;
    vDSP_svesqD(input, 1, guarded + 1, 0);
    equal("empty sum", guarded + 1, &empty, 1);
    const double precise[] = {1, 0x1p-20};
    const double precise_sum = 0x1.0000000001p0;
    vDSP_svesqD(precise, 1, guarded + 1, 2);
    equal("double accumulator", guarded + 1, &precise_sum, 1);
    const double precise_input = 0x1.0000000001p0;
    const double precise_square = 0x1.0000000002p0;
    vDSP_svesqD(&precise_input, 1, guarded + 1, 1);
    equal("double multiplication", guarded + 1, &precise_square, 1);
}

static void clipping(void)
{
    const double low = -1.25, high = 2.5;
    const double input[] = {-8, -1.25, -0.5, 0, 2.5, 7};
    const double expected[] = {-1.25, -1.25, -0.5, 0, 2.5, 2.5};
    double output[6];
    vDSP_vclipD(input, 1, &low, &high, output, 1, 6);
    equal("clip boundary and interior", output, expected, 6);
    const double wide[] = {7, 987, 2.5, 988, 0, 989, -0.5, 990, -1.25, 991, -8};
    double guarded[] = {99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99};
    const double expected_guarded[] = {99, 2.5, 99, 2.5, 99, 0, 99, -0.5, 99, -1.25, 99, -1.25, 99};
    vDSP_vclipD(wide + 10, -2, &low, &high, guarded + 11, -2, 6);
    equal("clip signed strides and guards", guarded, expected_guarded, 13);
    memcpy(output, input, sizeof(output));
    vDSP_vclipD(output, 1, &low, &high, output, 1, 6);
    equal("clip exact alias", output, expected, 6);
    double inplace[] = {-8, 990, -0.5, 991, 7};
    const double expected_inplace[] = {-1.25, 990, -0.5, 991, 2.5};
    vDSP_vclipD(inplace + 4, -2, &low, &high, inplace + 4, -2, 3);
    equal("clip exact reverse alias", inplace, expected_inplace, 5);
    const double collapsed = 0.75;
    const double expected_collapsed[] = {0.75, 0.75, 0.75, 0.75, 0.75, 0.75};
    vDSP_vclipD(input, 1, &collapsed, &collapsed, output, 1, 6);
    equal("clip equal limits", output, expected_collapsed, 6);
    double empty[] = {71, 72};
    const double expected_empty[] = {71, 72};
    vDSP_vclipD(input, 1, &low, &high, empty, 1, 0);
    equal("clip empty", empty, expected_empty, 2);
    vDSP_vclipD(input, 1, &low, &high, empty, 1, 1);
    equal("clip singleton", empty, &low, 1);
    equal("clip singleton guard", empty + 1, expected_empty + 1, 1);
    const double precise_low = 0x1.0000000001p0;
    const double precise_high = 0x1.0000000003p0;
    const double precise_input[] = {1, 0x1.0000000002p0, 2};
    const double precise_expected[] = {0x1.0000000001p0, 0x1.0000000002p0, 0x1.0000000003p0};
    vDSP_vclipD(precise_input, 1, &precise_low, &precise_high, output, 1, 3);
    equal("clip double thresholds and input", output, precise_expected, 3);
}

int main(void)
{
    squares();
    clipping();
    if (failures)
        return 1;
    printf("vDSP double scalar: %u checks passed\n", checks);
    return 0;
}
