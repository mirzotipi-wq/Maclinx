#include "PCMConverter.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

static void require(bool value, const char* name) {
    if (!value) { std::fprintf(stderr, "FAIL %s\n", name); std::exit(1); }
}
static AudioStreamBasicDescription format(double rate) {
    AudioStreamBasicDescription f{};
    f.mSampleRate=rate; f.mFormatID=kAudioFormatLinearPCM;
    f.mFormatFlags=kAudioFormatFlagIsFloat|kAudioFormatFlagIsPacked;
    f.mBytesPerFrame=f.mBytesPerPacket=sizeof(float);
    f.mFramesPerPacket=f.mChannelsPerFrame=1; f.mBitsPerChannel=32;
    return f;
}
struct Feed { const std::vector<float>& samples; UInt32 chunk; size_t offset=0; };
static OSStatus feed(AudioConverterRef, UInt32* count, AudioBufferList* list,
    AudioStreamPacketDescription**, void* opaque) {
    auto& f=*static_cast<Feed*>(opaque);
    *count=std::min<UInt32>(*count,std::min<size_t>(f.chunk,f.samples.size()-f.offset));
    list->mNumberBuffers=1;
    list->mBuffers[0]={1,*count*UInt32(sizeof(float)),const_cast<float*>(f.samples.data()+f.offset)};
    f.offset+=*count; return 0;
}
static std::vector<float> convert(PCMConverter& converter, const std::vector<float>& input,
    UInt32 inputChunk, UInt32 outputChunk) {
    Feed f{input,inputChunk}; std::vector<float> result, output(outputChunk);
    for (unsigned calls=0; calls<100000; ++calls) {
        AudioBufferList list{}; list.mNumberBuffers=1;
        list.mBuffers[0]={1,outputChunk*UInt32(sizeof(float)),output.data()};
        UInt32 n=outputChunk;
        require(converter.fillComplex(nullptr,feed,&f,&n,&list,nullptr)==0,"fill status");
        require(n<=outputChunk && list.mBuffers[0].mDataByteSize==n*sizeof(float),"output accounting");
        result.insert(result.end(),output.begin(),output.begin()+n);
        if (n<outputChunk) return result;
    }
    require(false,"bounded termination"); return {};
}
static void set(PCMConverter& c, UInt32 algorithm) {
    require(c.setProperty(kAudioConverterSampleRateConverterComplexity,sizeof(algorithm),&algorithm)==0,"select algorithm");
}
int main() {
    auto a=format(48000), b=format(96000); PCMConverter c(&a,&b);
    set(c,kAudioConverterSampleRateConverterComplexity_Linear);
    std::vector<float> impulse(64); impulse[32]=1;
    auto values=convert(c,impulse,64,256);
    require(values.size()==128,"impulse length");
    std::printf("linear impulse: %.9f %.9f %.9f\n",values[61],values[63],values[65]);
    require(values[61]==0 && values[63]==0.5f && values[64]==1 && values[65]==0.5f,"linear impulse without sinc lobes");
    c.reset(); require(convert(c,impulse,1,1)==values,"one-frame partitions and reset");
    c.reset(); require(convert(c,impulse,7,13)==values,"uneven partitions");
    for (double rate : {32000.,44100.,96000.}) {
        b=format(rate); PCMConverter rampConverter(&a,&b); set(rampConverter,kAudioConverterSampleRateConverterComplexity_Linear);
        std::vector<float> ramp(91); for(size_t i=0;i<ramp.size();++i) ramp[i]=float(i)/128;
        auto whole=convert(rampConverter,ramp,100,512); rampConverter.reset();
        require(convert(rampConverter,ramp,3,7)==whole,"rational-rate partitions");
        require(whole.size()==size_t(std::llround(ramp.size()*rate/48000)),"rate-derived count");
        for(size_t i=0;i<whole.size();++i) {
            require(std::isfinite(whole[i]),"finite endpoints");
            double position=i*48000./rate;
            if(position<ramp.size()-1) require(std::fabs(whole[i]-position/128)<1e-6,"ramp interpolation");
        }
    }
    for (double rate : {8000.,32000.,44100.,96000.}) {
        b=format(rate); PCMConverter shortConverter(&a,&b);
        set(shortConverter,kAudioConverterSampleRateConverterComplexity_Linear);
        for (size_t count=0; count<18; ++count) {
            std::vector<float> shortInput(count,0.25f);
            shortConverter.reset(); auto whole=convert(shortConverter,shortInput,32,64);
            require(whole.size()==size_t(std::llround(count*rate/48000)),"short downsample count");
            shortConverter.reset(); require(convert(shortConverter,shortInput,1,1)==whole,"short stream partitions");
            for (float sample : whole) require(std::isfinite(sample),"short finite endpoints");
        }
    }
    c.reset(); set(c,kAudioConverterSampleRateConverterComplexity_Normal);
    auto normal=convert(c,impulse,5,11); require(normal.size()==128 && std::fabs(normal[61])>0.1,"normal still uses sinc");
    c.reset(); set(c,kAudioConverterSampleRateConverterComplexity_Linear);
    require(convert(c,impulse,5,11)==values,"algorithm switch rebuilds backend");
    for (UInt32 unsupported : {UInt32(0),UInt32(kAudioConverterSampleRateConverterComplexity_Mastering),UInt32(kAudioConverterSampleRateConverterComplexity_MinimumPhase)}) {
        require(c.setProperty(kAudioConverterSampleRateConverterComplexity,4,&unsupported)!=0,"reject unsupported algorithm");
        UInt32 current=0,size=4; require(c.getProperty(kAudioConverterSampleRateConverterComplexity,&size,&current)==0 && current==kAudioConverterSampleRateConverterComplexity_Linear,"failed selection is atomic");
    }
    c.reset(); require(convert(c,{},1,4).empty(),"empty stream");
    c.reset(); auto single=convert(c,{1.f},1,1); require(single.size()==2 && single[0]==1 && std::isfinite(single[1]),"single-frame stream");
    std::puts("PASS production PCM linear resampling contracts");
}
