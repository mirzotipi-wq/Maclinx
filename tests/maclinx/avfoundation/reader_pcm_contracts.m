/* SPDX-License-Identifier: GPL-3.0-or-later
 * Original public API contracts. Compile/link evidence is not guest execution. */
#import <Foundation/Foundation.h>
#import <AVFoundation/AVAssetReader.h>
#import <AVFoundation/AVAssetReaderTrackOutput.h>
#import <AVFoundation/AVAssetTrack.h>
#import <AVFoundation/AVURLAsset.h>
#import <AVFoundation/AVAudioSettings.h>
#import <AudioToolbox/AudioConverter.h>
#import <CoreMedia/CoreMedia.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "reader_flac_fixture.h"

static unsigned assertions, failures;
static BOOL expect(BOOL condition, const char *expression, int line)
{
    ++assertions;
    if (!condition) {
        ++failures;
        fprintf(stderr, "FAIL reader-pcm line=%d expression=%s\n", line, expression);
    }
    return condition;
}
#define EXPECT(value) expect(!!(value), #value, __LINE__)
#define REQUIRE(value) do { if (!EXPECT(value)) return; } while (0)

static int16_t arithmeticSample(size_t frame, unsigned channel)
{
    return (int16_t)(channel == 0 ? ((int)(frame % 257) - 128) * 128 :
        ((int)((frame * 3) % 251) - 125) * 192);
}
static void put16(unsigned char *p, uint16_t value)
{ p[0] = (unsigned char)value; p[1] = (unsigned char)(value >> 8); }
static void put32(unsigned char *p, uint32_t value)
{ for (unsigned i = 0; i < 4; ++i) p[i] = (unsigned char)(value >> (8 * i)); }
static BOOL writeWave(NSURL *url, unsigned frames)
{
    NSMutableData *data = [NSMutableData dataWithLength:44 + frames * 4];
    unsigned char *p = [data mutableBytes];
    if (!p) return NO;
    memcpy(p, "RIFF", 4); put32(p + 4, 36 + frames * 4); memcpy(p + 8, "WAVEfmt ", 8);
    put32(p + 16, 16); put16(p + 20, 1); put16(p + 22, 2); put32(p + 24, 48000);
    put32(p + 28, 192000); put16(p + 32, 4); put16(p + 34, 16);
    memcpy(p + 36, "data", 4); put32(p + 40, frames * 4);
    for (unsigned i = 0; i < frames; ++i)
        for (unsigned c = 0; c < 2; ++c)
            put16(p + 44 + (i * 2 + c) * 2, (uint16_t)arithmeticSample(i, c));
    return [data writeToURL:url atomically:YES];
}

static NSDictionary *pcmSettings(unsigned bits, BOOL floating, BOOL bigEndian)
{
    return @{ AVFormatIDKey: @(kAudioFormatLinearPCM), AVLinearPCMBitDepthKey: @(bits),
        AVLinearPCMIsFloatKey: @(floating), AVLinearPCMIsBigEndianKey: @(bigEndian),
        AVSampleRateKey: @48000, AVNumberOfChannelsKey: @2 };
}
// Caller owns the reader; the output pointer is borrowed from it.
static AVAssetReader *makeReader(NSURL *url, NSDictionary *settings, AVAssetReaderTrackOutput **output)
{
    *output = nil;
    AVURLAsset *asset = [AVURLAsset URLAssetWithURL:url options:nil];
    NSArray *tracks = [asset tracksWithMediaType:AVMediaTypeAudio];
    if (!EXPECT([tracks count] == 1)) return nil;
    NSError *error = nil;
    AVAssetReader *reader = [[AVAssetReader alloc] initWithAsset:asset error:&error];
    if (!EXPECT(reader != nil && error == nil)) { [reader release]; return nil; }
    AVAssetReaderTrackOutput *candidate = [[AVAssetReaderTrackOutput alloc]
        initWithTrack:[tracks objectAtIndex:0] outputSettings:settings];
    if (!EXPECT(candidate != nil && [reader canAddOutput:candidate])) {
        [candidate release]; [reader release]; return nil;
    }
    [reader addOutput:candidate];
    *output = candidate;
    [candidate release];
    return reader;
}

static uint64_t readBits(const unsigned char *p, unsigned bytes, BOOL bigEndian)
{
    uint64_t value = 0;
    for (unsigned i = 0; i < bytes; ++i)
        value |= (uint64_t)p[i] << (8 * (bigEndian ? bytes - i - 1 : i));
    return value;
}
static void sampleCase(NSURL *url, unsigned totalFrames, unsigned bits, BOOL floating, BOOL bigEndian,
                       unsigned first, unsigned wanted)
{
    AVAssetReaderTrackOutput *output = nil;
    AVAssetReader *reader = makeReader(url, pcmSettings(bits, floating, bigEndian), &output);
    REQUIRE(reader != nil);
    if (first || wanted != totalFrames)
        [reader setTimeRange:CMTimeRangeMake(CMTimeMake(first, 48000), CMTimeMake(wanted, 48000))];
    EXPECT([output copyNextSampleBuffer] == NULL);
    EXPECT([reader status] == AVAssetReaderStatusUnknown);
    if (!EXPECT([reader startReading])) { [reader release]; return; }
    size_t seen = 0;
    CMSampleBufferRef retained = NULL;
    NSData *retainedBytes = nil;
    for (unsigned iteration = 0; iteration < 64; ++iteration) {
        CMSampleBufferRef sample = [output copyNextSampleBuffer];
        if (!sample) break;
        CMFormatDescriptionRef description = CMSampleBufferGetFormatDescription(sample);
        const AudioStreamBasicDescription *format = CMAudioFormatDescriptionGetStreamBasicDescription(description);
        CMItemCount count = CMSampleBufferGetNumSamples(sample);
        CMBlockBufferRef block = CMSampleBufferGetDataBuffer(sample);
        size_t size = CMBlockBufferGetDataLength(block), contiguous = 0, full = 0;
        char *bytes = NULL;
        BOOL valid = EXPECT(format && format->mFormatID == kAudioFormatLinearPCM &&
            format->mSampleRate == 48000 && format->mChannelsPerFrame == 2 &&
            format->mBitsPerChannel == bits && format->mFramesPerPacket == 1 &&
            format->mBytesPerFrame == bits / 8 * 2 && format->mBytesPerPacket == bits / 8 * 2 &&
            !!(format->mFormatFlags & kAudioFormatFlagIsFloat) == !!floating &&
            !!(format->mFormatFlags & kAudioFormatFlagIsBigEndian) == !!bigEndian &&
            !(format->mFormatFlags & kAudioFormatFlagIsNonInterleaved));
        valid &= EXPECT(count > 0 && count <= wanted && seen + (size_t)count <= wanted);
        valid &= EXPECT(size == (size_t)count * (bits / 8) * 2);
        valid &= EXPECT(CMBlockBufferGetDataPointer(block, 0, &contiguous, &full, &bytes) == noErr &&
                        bytes && contiguous == size && full == size);
        EXPECT(CMSampleBufferDataIsReady(sample));
        EXPECT(CMTimeCompare(CMSampleBufferGetPresentationTimeStamp(sample), CMTimeMake(first + seen, 48000)) == 0);
        EXPECT(CMTimeCompare(CMSampleBufferGetDuration(sample), CMTimeMake(count, 48000)) == 0);
        if (valid) {
            for (size_t i = 0; i < (size_t)count; ++i) {
                for (unsigned c = 0; c < 2; ++c) {
                    uint64_t value = readBits((const unsigned char *)bytes + (i * 2 + c) * (bits / 8), bits / 8, bigEndian);
                    int16_t original = arithmeticSample(first + seen + i, c);
                    if (floating) {
                        float actual; uint32_t raw = (uint32_t)value;
                        memcpy(&actual, &raw, sizeof(actual));
                        EXPECT(isfinite(actual) && actual == (float)original / 32768.0f);
                    } else {
                        int64_t expected = (int64_t)original * (INT64_C(1) << (bits - 16));
                        uint64_t mask = (UINT64_C(1) << bits) - 1;
                        EXPECT(value == ((uint64_t)expected & mask));
                    }
                }
            }
            if (!retained) {
                retained = (CMSampleBufferRef)CFRetain(sample);
                retainedBytes = [[NSData alloc] initWithBytes:bytes length:size];
            }
        }
        seen += (size_t)count;
        CFRelease(sample);
    }
    EXPECT(seen == wanted);
    EXPECT([reader status] == AVAssetReaderStatusCompleted && [reader error] == nil);
    EXPECT([output copyNextSampleBuffer] == NULL && [reader status] == AVAssetReaderStatusCompleted);
    [reader release];
    // Retained samples own their bytes after later conversion and output teardown.
    if (retained) {
        size_t length = [retainedBytes length];
        void *copy = malloc(length);
        if (EXPECT(copy != NULL)) {
            EXPECT(CMBlockBufferCopyDataBytes(CMSampleBufferGetDataBuffer(retained), 0, length, copy) == noErr);
            EXPECT(memcmp(copy, [retainedBytes bytes], length) == 0);
            free(copy);
        }
        CFRelease(retained);
    }
    [retainedBytes release];
}

static void defaultsAndStored(NSURL *wave, NSURL *flac)
{
    AVAssetReaderTrackOutput *output = nil;
    AVAssetReader *reader = makeReader(wave, @{AVFormatIDKey: @(kAudioFormatLinearPCM)}, &output);
    REQUIRE(reader != nil);
    if (!EXPECT([reader startReading])) { [reader release]; return; }
    CMSampleBufferRef sample = [output copyNextSampleBuffer];
    if (!EXPECT(sample != NULL)) { [reader release]; return; }
    const AudioStreamBasicDescription *format = CMAudioFormatDescriptionGetStreamBasicDescription(CMSampleBufferGetFormatDescription(sample));
    EXPECT(format && format->mFormatID == kAudioFormatLinearPCM && format->mSampleRate == 48000 && format->mChannelsPerFrame == 2);
    EXPECT(format && CMBlockBufferGetDataLength(CMSampleBufferGetDataBuffer(sample)) ==
        (size_t)CMSampleBufferGetNumSamples(sample) * format->mBytesPerFrame);
    CFRelease(sample);
    [reader cancelReading];
    EXPECT([reader status] == AVAssetReaderStatusCancelled && [output copyNextSampleBuffer] == NULL);
    [reader release];

    reader = makeReader(flac, nil, &output);
    REQUIRE(reader != nil);
    if (!EXPECT([reader startReading])) { [reader release]; return; }
    sample = [output copyNextSampleBuffer];
    if (!EXPECT(sample != NULL)) { [reader release]; return; }
    format = CMAudioFormatDescriptionGetStreamBasicDescription(CMSampleBufferGetFormatDescription(sample));
    EXPECT([output outputSettings] == nil);
    EXPECT(format && format->mFormatID == kAudioFormatFLAC);
    EXPECT(CMBlockBufferGetDataLength(CMSampleBufferGetDataBuffer(sample)) > 0);
    CFRelease(sample);
    [reader cancelReading];
    [reader release];
}

static void invalidSettings(NSURL *url)
{
    NSArray *invalid = @[
        @{AVFormatIDKey: @(kAudioFormatMPEG4AAC)},
        @{AVFormatIDKey: @(kAudioFormatLinearPCM), AVSampleRateKey: @0},
        @{AVFormatIDKey: @(kAudioFormatLinearPCM), AVSampleRateKey: @(NAN)},
        @{AVFormatIDKey: @(kAudioFormatLinearPCM), AVSampleRateKey: @(INFINITY)},
        @{AVFormatIDKey: @(kAudioFormatLinearPCM), AVSampleRateKey: @"48000"},
        @{AVFormatIDKey: @(kAudioFormatLinearPCM), AVNumberOfChannelsKey: @(-1)},
        @{AVFormatIDKey: @(kAudioFormatLinearPCM), AVNumberOfChannelsKey: @1.5},
        @{AVFormatIDKey: @(kAudioFormatLinearPCM), AVLinearPCMBitDepthKey: @20},
        @{AVFormatIDKey: @(kAudioFormatLinearPCM), AVLinearPCMIsFloatKey: @YES, AVLinearPCMBitDepthKey: @16},
        @{AVFormatIDKey: @(kAudioFormatLinearPCM), AVLinearPCMBitDepthKey: [NSNull null]},
        // These next requests are explicitly outside Maclinx's supported subset.
        @{AVFormatIDKey: @(kAudioFormatLinearPCM), AVLinearPCMIsNonInterleaved: @YES},
        @{AVFormatIDKey: @(kAudioFormatLinearPCM), AVChannelLayoutKey: [NSData data]}
    ];
    for (NSDictionary *settings in invalid) {
        AVAssetReaderTrackOutput *output = nil;
        AVAssetReader *reader = makeReader(url, settings, &output);
        REQUIRE(reader != nil);
        BOOL started = [reader startReading];
        if (started) EXPECT([output copyNextSampleBuffer] == NULL);
        EXPECT([reader status] == AVAssetReaderStatusFailed && [reader error] != nil);
        EXPECT([output copyNextSampleBuffer] == NULL);
        [reader release];
    }
}

struct InputContext {
    unsigned calls;
    UInt32 frameCount;
    BOOL provide, end;
    unsigned char bytes[2048];
    AudioStreamPacketDescription descriptions[2048];
};
static const OSStatus inputFailure = -24680;
static OSStatus converterInput(AudioConverterRef converter, UInt32 *packets, AudioBufferList *data,
                               AudioStreamPacketDescription **descriptions, void *context)
{
    (void)converter;
    struct InputContext *state = context;
    ++state->calls;
    data->mNumberBuffers = 1;
    data->mBuffers[0] = (AudioBuffer){1, 0, NULL};
    if (descriptions) *descriptions = NULL;
    if (state->provide) {
        *packets = state->frameCount;
        data->mBuffers[0].mData = state->bytes;
        data->mBuffers[0].mDataByteSize = state->frameCount;
        if (descriptions) *descriptions = state->descriptions;
        state->provide = NO;
        return noErr;
    }
    *packets = 0;
    return state->end ? noErr : inputFailure;
}
static void converterErrorContract(void)
{
    AudioStreamBasicDescription source = {48000, kAudioFormatULaw, 0, 1, 1, 1, 1, 8, 0};
    AudioStreamBasicDescription destination = {48000, kAudioFormatLinearPCM,
        kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked, 2, 1, 2, 1, 16, 0};
    const UInt32 sizes[] = {100, 1025, 2048};
    for (unsigned test = 0; test < sizeof(sizes) / sizeof(sizes[0]); ++test) {
        AudioConverterRef converter = NULL;
        REQUIRE(AudioConverterNew(&source, &destination, &converter) == noErr && converter);
        struct InputContext input = {0};
        input.frameCount = sizes[test];
        memset(input.bytes, 0xff, sizeof(input.bytes));
        for (size_t i = 0; i < sizeof(input.bytes); ++i)
            input.descriptions[i] = (AudioStreamPacketDescription){(SInt64)i, 1, 1};
        unsigned char bytes[8192];
        for (unsigned phase = 0; phase < 3; ++phase) {
            memset(bytes, 0xa5, sizeof(bytes));
            input.provide = phase != 0;
            input.end = phase == 2;
            AudioBufferList output = {1, {{1, sizeof(bytes), bytes}}};
            UInt32 count = 4096;
            OSStatus status = AudioConverterFillComplexBuffer(converter, converterInput, &input, &count, &output, NULL);
            EXPECT(status == (phase == 2 ? noErr : inputFailure));
            EXPECT(count == (phase ? input.frameCount : 0));
            EXPECT(output.mBuffers[0].mDataByteSize == count * 2);
            if (EXPECT(count <= sizeof(bytes) / 2)) {
                for (size_t i = count * 2; i < sizeof(bytes); ++i) EXPECT(bytes[i] == 0xa5);
                if (phase) for (size_t i = 0; i < count * 2; ++i) EXPECT(bytes[i] == 0);
            }
        }
        EXPECT(input.calls >= 5);
        EXPECT(AudioConverterDispose(converter) == noErr);
    }
}

static void expired(int signalNumber)
{
    (void)signalNumber;
    static const char message[] = "FAIL reader-pcm watchdog\n";
    (void)write(STDERR_FILENO, message, sizeof(message) - 1);
    _exit(1);
}
int main(void)
{
    if (setvbuf(stdout, NULL, _IONBF, 0) != 0) return 1;
    struct sigaction action = {0}; action.sa_handler = expired;
    if (sigemptyset(&action.sa_mask) || sigaction(SIGALRM, &action, NULL)) return 1;
    alarm(30);
    @autoreleasepool {
        char directory[] = "/tmp/maclinx-reader-XXXXXX";
        if (!EXPECT(mkdtemp(directory) != NULL)) return 1;
        NSString *base = [NSString stringWithUTF8String:directory];
        NSURL *wave = [NSURL fileURLWithPath:[base stringByAppendingPathComponent:@"arithmetic.wav"]];
        NSURL *flac = [NSURL fileURLWithPath:[base stringByAppendingPathComponent:@"arithmetic.flac"]];
        if (!EXPECT(writeWave(wave, 8193)) || !EXPECT([[NSData dataWithBytes:readerFLAC length:sizeof(readerFLAC)] writeToURL:flac atomically:YES])) return 1;
        converterErrorContract();
        sampleCase(wave, 8193, 32, YES, NO, 0, 8193);
        sampleCase(wave, 8193, 32, YES, YES, 0, 8193);
        sampleCase(wave, 8193, 24, NO, YES, 0, 8193);
        sampleCase(wave, 8193, 32, YES, NO, 17, 999);
        sampleCase(flac, ReaderFLACFrames, 32, YES, NO, 0, ReaderFLACFrames);
        defaultsAndStored(wave, flac);
        invalidSettings(wave);
        EXPECT([[NSFileManager defaultManager] removeItemAtURL:[NSURL fileURLWithPath:base] error:NULL]);
    }
    alarm(0);
    printf("%s reader-pcm-contracts checks=%u failures=%u scope=public-guest-apis\n", failures ? "FAIL" : "PASS", assertions, failures);
    return failures ? 1 : 0;
}
