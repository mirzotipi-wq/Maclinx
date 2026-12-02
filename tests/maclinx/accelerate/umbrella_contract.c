/* Original public umbrella and typed C/C++ linkage contract; no framework shim. */
#include <Accelerate/Accelerate.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>

#if defined(__cplusplus)
static_assert(sizeof(vDSP_Length) == sizeof(unsigned long), "vDSP_Length ABI");
static_assert(sizeof(vDSP_Stride) == sizeof(long), "vDSP_Stride ABI");
static_assert(offsetof(DSPSplitComplex, imagp) == sizeof(float *), "split-complex ABI");
#else
_Static_assert(sizeof(vDSP_Length) == sizeof(unsigned long), "vDSP_Length ABI");
_Static_assert(sizeof(vDSP_Stride) == sizeof(long), "vDSP_Stride ABI");
_Static_assert(offsetof(DSPSplitComplex, imagp) == sizeof(float *), "split-complex ABI");
#endif

int main(void)
{
    const float input[4] = {1, -2, 3, -4}, scale = 0.5f;
    float output[4] = {0}, total = 0;
    /* Assigning the function pointers checks the argument and result types. */
    void (*multiply)(const float *, vDSP_Stride, const float *, float *, vDSP_Stride, vDSP_Length) = vDSP_vsmul;
    void (*sum)(const float *, vDSP_Stride, float *, vDSP_Length) = vDSP_sve;
    multiply(input, 1, &scale, output, 1, 4);
    sum(output, 1, &total, 4);
    for (size_t i = 0; i < 4; ++i)
        if (output[i] != input[i] * scale) return 1;
    if (total != -1) return 1;
    float window[8];
    vDSP_hann_window(window, 8, vDSP_HANN_DENORM);
    if (fabsf(window[0]) > 1e-6f || fabsf(window[4] - 1) > 1e-6f) return 1;
    puts("PASS accelerate-umbrella");
    return 0;
}
