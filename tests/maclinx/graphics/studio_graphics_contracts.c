/* Original independent interval-intersection and signal-equation oracles. */
#include "StudioGraphics.h"
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
static void check(int condition, const char *name)
{
    ++checks;
    if (!condition) { fprintf(stderr,"FAIL studio-graphics.%s\n",name); exit(1); }
}

static void geometry(void)
{
    for (size_t count = 0; count <= 64; count += 4)
        for (int start = -15; start <= 360; start += 5)
            for (int length = 0; length <= 25; length += 5) {
                MXStudioIndexRange range = {999,999};
                check(MXStudioVisibleIndices(count,3,5,4,start,length,&range), "geometry.accept");
                check(range.first <= range.limit && range.limit <= count,"geometry.bounds");
                for (size_t i = 0; i < count; ++i) {
                    double left = 3 + i*5, right = left + 4;
                    int intersects = length > 0 && right > start && left < start+length;
                    check(intersects == (i >= range.first && i < range.limit), "geometry.brute_intersection");
                }
            }
    MXStudioIndexRange range = {42,43};
    check(MXStudioVisibleIndices(2,0,80,72,72,8,&range) && range.first == range.limit,"geometry.gap");
    check(MXStudioVisibleIndices(2,0,80,72,80,1,&range) && range.first == 1 && range.limit == 2,"geometry.edge");
    check(MXStudioVisibleIndices(512,132,80,72,132+511*80,72,&range) && range.first == 511 && range.limit == 512,
          "geometry.last_clip");
    check(MXStudioVisibleIndices(32,0,0.1,0.1*0.9,0.19,0.1/3,&range) && range.first==2 && range.limit==3,
          "geometry.fractional_boundary");
    // At 2^53 the spacing is 2: ties can leave an interior extent zero
    // even when the first and last extents round to positive widths.
    const double largeOrigin = 0x1.0000000000001p53;
    range.first=42; range.limit=43;
    check(!MXStudioVisibleIndices(3,largeOrigin,2,1,largeOrigin+2,2,&range),
          "geometry.interior_extent_collapses");
    check(range.first==42 && range.limit==43,"geometry.interior_failure_unchanged");
    check(!MXStudioVisibleIndices(3,-largeOrigin-4,2,1,-largeOrigin-2,2,&range),
          "geometry.negative_interior_extent_collapses");
    check(range.first==42 && range.limit==43,"geometry.negative_interior_failure_unchanged");
    check(!MXStudioVisibleIndices(3,largeOrigin,2,1,0,0,&range),
          "geometry.empty_visibility_still_validates_items");
    check(range.first==42 && range.limit==43,"geometry.empty_visibility_failure_unchanged");
    check(MXStudioVisibleIndices(3,largeOrigin,4,1,largeOrigin,10,&range) &&
          range.first==0 && range.limit==3,"geometry.representable_tie_extents");
    check(MXStudioVisibleIndices(65536,largeOrigin,4,1,largeOrigin,262144,&range) &&
          range.first==0 && range.limit==65536,"geometry.bounded_slow_path");
    check(MXStudioVisibleIndices(65536,0,5,4,0,327680,&range) &&
          range.first==0 && range.limit==65536,"geometry.maximum_count");
    range.first=42; range.limit=43;
    check(!MXStudioVisibleIndices(65537,0,1,1,0,10,&range),"geometry.count_limit");
    check(!MXStudioVisibleIndices(SIZE_MAX,0,1,1,0,10,&range),"geometry.count_overflow");
    check(!MXStudioVisibleIndices(2,0,1,2,0,10,&range),"geometry.overlapping_pitch_rejected");
    check(!MXStudioVisibleIndices(2,0,0,0,0,10,&range),"geometry.zero_stride");
    check(!MXStudioVisibleIndices(2,0,1,1,NAN,10,&range),"geometry.nan");
    check(!MXStudioVisibleIndices(2,0,1,1,DBL_MAX,DBL_MAX,&range),"geometry.extent_overflow");
    check(!MXStudioVisibleIndices(2,0,1,1,0,-1,&range),"geometry.negative_visibility");
    check(!MXStudioVisibleIndices(2,DBL_MAX,1,1,0,10,&range),"geometry.unrepresentable_item_extent");
    check(range.first==42 && range.limit==43,"geometry.invalid_unchanged");
}

static void analysis(void)
{
    float samples[MXStudioScopeFrames], amplitudes[MXStudioSpectrumBins];
    double rms=0,peak=0;
    memset(samples,0,sizeof(samples));
    check(MXStudioPreviewAnalysis(samples,amplitudes,&rms,&peak),"analysis.zero");
    check(rms==0 && peak==0,"analysis.zero_levels");
    for (size_t i=0;i<MXStudioSpectrumBins;++i) check(amplitudes[i]==0,"analysis.zero_bins");
    for (size_t i=0;i<MXStudioScopeFrames;++i) samples[i]=0.125f;
    check(MXStudioPreviewAnalysis(samples,amplitudes,&rms,&peak),"analysis.dc");
    check(fabs(rms-0.125)<1e-7 && peak==0.125 && fabs(amplitudes[0]-0.125)<1e-7,"analysis.dc_normalization");
    for (size_t i=1;i<MXStudioSpectrumBins;++i) check(fabs(amplitudes[i])<1e-6,"analysis.dc_other_bins");
    const double circle=6.283185307179586476925286766559;
    for (size_t i=0;i<MXStudioScopeFrames;++i)
        samples[i]=(float)(0.1+0.5*sin(circle*5*i/MXStudioScopeFrames)+0.25*cos(circle*15*i/MXStudioScopeFrames));
    check(MXStudioPreviewAnalysis(samples,amplitudes,&rms,&peak),"analysis.two_tone");
    check(fabs(rms-sqrt(0.01+(0.25+0.0625)/2))<1e-6,"analysis.orthogonal_rms");
    check(fabs(amplitudes[0]-0.1)<1e-6 && fabs(amplitudes[5]-0.5)<1e-6 && fabs(amplitudes[15]-0.25)<1e-6,
          "analysis.orthogonal_amplitudes");
    double spectralPower=amplitudes[0]*amplitudes[0]+amplitudes[64]*amplitudes[64];
    for (size_t i=1;i<64;++i) spectralPower+=amplitudes[i]*amplitudes[i]/2;
    check(fabs(spectralPower-rms*rms)<1e-6,"analysis.parseval");
    check(peak>0.5 && peak<=0.85,"analysis.peak_bound");
    for (size_t i=0;i<MXStudioScopeFrames;++i) samples[i]=(i%2)?-0.75f:0.75f;
    check(MXStudioPreviewAnalysis(samples,amplitudes,&rms,&peak),"analysis.nyquist");
    check(fabs(amplitudes[64]-0.75)<1e-6 && fabs(rms-0.75)<1e-6,"analysis.nyquist_normalization");
    float before[MXStudioSpectrumBins]; memcpy(before,amplitudes,sizeof(before));
    double beforeRMS=rms,beforePeak=peak;
    samples[127]=NAN;
    check(!MXStudioPreviewAnalysis(samples,amplitudes,&rms,&peak),"analysis.nonfinite");
    check(!memcmp(before,amplitudes,sizeof(before)) && rms==beforeRMS && peak==beforePeak,"analysis.invalid_unchanged");
    samples[127]=2.01f;
    check(!MXStudioPreviewAnalysis(samples,amplitudes,&rms,&peak),"analysis.bounded_signal");
    samples[127]=0;
    check(!MXStudioPreviewAnalysis(NULL,amplitudes,&rms,&peak),"analysis.null");
    check(!MXStudioPreviewAnalysis(samples,samples,&rms,&peak),"analysis.aliased_input");
    check(!MXStudioPreviewAnalysis(samples,amplitudes,&rms,&rms),"analysis.aliased_output");
}

int main(void)
{
    geometry(); analysis();
    printf("PASS studio-graphics-helper checks=%u\n",checks);
    return 0;
}
