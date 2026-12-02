// Original C++ caller. Link against C-compiled production objects to verify the
// public declarations retain C language linkage and the spectral API types.
#include <vDSP/vDSP.h>
#include <stdio.h>

static_assert(sizeof(DSPDoubleComplex) == 2 * sizeof(double), "complex pair ABI");
static_assert(sizeof(DSPDoubleSplitComplex) == 2 * sizeof(double *), "split pair ABI");

int main()
{
    float f[2] = {}, fi[2] = {};
    double d[2] = {}, di[2] = {};
    void (*window)(double *, vDSP_Length, int) = vDSP_hann_windowD;
    window(d, 2, vDSP_HANN_DENORM);
    vDSP_hann_window(f, 2, vDSP_HANN_DENORM);
    if (f[0] != 0 || f[1] != 1 || d[0] != 0 || d[1] != 1)
        return 1;
    FFTSetup setup = vDSP_create_fftsetup(1, kFFTRadix2);
    FFTSetupD setupD = vDSP_create_fftsetupD(1, kFFTRadix2);
    if (!setup || !setupD) {
        vDSP_destroy_fftsetup(setup);
        vDSP_destroy_fftsetupD(setupD);
        return 2;
    }
    const DSPSplitComplex z = {f, fi};
    const DSPDoubleSplitComplex zd = {d, di};
    vDSP_fft_zip(setup, &z, 1, 1, kFFTDirection_Forward);
    vDSP_fft_zipD(setupD, &zd, 1, 1, kFFTDirection_Forward);
    vDSP_destroy_fftsetup(setup);
    vDSP_destroy_fftsetupD(setupD);
    if (f[0] != 1 || f[1] != -1 || d[0] != 1 || d[1] != -1 ||
        fi[0] != 0 || fi[1] != 0 || di[0] != 0 || di[1] != 0)
        return 3;
    puts("PASS vdsp-cxx-header-linkage scope=actual-vdsp-cpu-source");
    return 0;
}
