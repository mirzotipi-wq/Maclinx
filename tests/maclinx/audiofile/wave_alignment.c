/* Original public-API regression; contract and provenance: README.md. */
#include <AudioToolbox/AudioFile.h>
#include <AudioToolbox/ExtendedAudioFile.h>
#include <CoreFoundation/CoreFoundation.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static unsigned checks, failures;

static int check(int condition, const char *message)
{
    ++checks;
    if (!condition) {
        ++failures;
        fprintf(stderr, "FAIL: %s\n", message);
    }
    return condition;
}

static int status_ok(OSStatus status, const char *operation)
{
    ++checks;
    if (status != noErr) {
        ++failures;
        fprintf(stderr, "FAIL: %s returned %d\n", operation, (int)status);
    }
    return status == noErr;
}

static uint32_t little32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Parse bytes without Audio File Services or assumptions about chunk order. */
static int inspect_riff(const char *path, const unsigned char *samples,
                        size_t sample_bytes)
{
    FILE *stream = fopen(path, "rb");
    unsigned char *bytes = NULL;
    long length;
    size_t size, cursor;
    unsigned data_chunks = 0, format_chunks = 0;
    int ok = 0;
    if (!check(stream != NULL, "open serialized file"))
        return 0;
    if (!check(fseek(stream, 0, SEEK_END) == 0, "seek serialized file"))
        goto done;
    length = ftell(stream);
    if (!check(length >= 12 && length <= 1024 * 1024,
               "serialized file has bounded RIFF length"))
        goto done;
    size = (size_t)length;
    bytes = malloc(size);
    if (!check(bytes != NULL, "allocate RIFF buffer") ||
        !check(fseek(stream, 0, SEEK_SET) == 0, "rewind serialized file") ||
        !check(fread(bytes, 1, size, stream) == size, "read serialized file"))
        goto done;
    if (!check(memcmp(bytes, "RIFF", 4) == 0 &&
               memcmp(bytes + 8, "WAVE", 4) == 0, "RIFF/WAVE identifiers") ||
        !check((uint64_t)little32(bytes + 4) + 8 == size,
               "RIFF size includes physical padding and excludes header"))
        goto done;
    cursor = 12;
    while (cursor < size) {
        size_t payload, padded;
        if (!check((cursor & 1) == 0 && size - cursor >= 8,
                   "complete word-aligned chunk header"))
            goto done;
        payload = little32(bytes + cursor + 4);
        /* The file bound is checked before adding the optional pad byte. */
        if (!check(payload <= size - cursor - 8, "complete chunk payload"))
            goto done;
        padded = payload + (payload & 1);
        if (!check(padded <= size - cursor - 8,
                   "odd chunk payload has a physical padding byte"))
            goto done;
        if (memcmp(bytes + cursor, "data", 4) == 0) {
            ++data_chunks;
            if (!check(payload == sample_bytes,
                       "data size excludes padding") ||
                !check(memcmp(bytes + cursor + 8, samples, sample_bytes) == 0,
                       "serialized sample bytes preserved"))
                goto done;
        }
        if (memcmp(bytes + cursor, "fmt ", 4) == 0)
            ++format_chunks;
        cursor += 8 + padded;
    }
    ok = check(cursor == size && data_chunks == 1 && format_chunks == 1,
               "RIFF ends at complete chunks with one format and data chunk");
done:
    free(bytes);
    if (fclose(stream) != 0)
        ok = check(0, "close serialized file");
    return ok;
}

static int property_u64(AudioFileID file, AudioFilePropertyID property,
                        UInt64 expected, const char *name)
{
    UInt64 value = 0;
    UInt32 size = sizeof(value);
    return status_ok(AudioFileGetProperty(file, property, &size, &value), name) &&
           check(size == sizeof(value) && value == expected, name);
}

static int run_case(const char *directory, UInt32 bits, UInt32 frames)
{
    char path[1024];
    unsigned char samples[24], actual[24];
    AudioStreamBasicDescription format = {0}, reopened = {0};
    AudioFileID file = NULL;
    ExtAudioFileRef extended = NULL;
    CFURLRef url = NULL;
    UInt32 packet_count, bytes, size;
    AudioFormatFlags meaning_flags = kAudioFormatFlagIsFloat |
        kAudioFormatFlagIsSignedInteger | kLinearPCMFormatFlagsSampleFractionMask;
    SInt64 frame_count = -1;
    UInt32 sample_bytes = frames * (bits / 8);
    int ok = 0;
    int count = snprintf(path, sizeof(path), "%s/pcm%u-%u.wav", directory,
                         (unsigned)bits, (unsigned)frames);
    if (!check(count > 0 && (size_t)count < sizeof(path), "temporary pathname"))
        return 0;
    for (UInt32 i = 0; i < sample_bytes; ++i)
        samples[i] = (unsigned char)(17 + i * 29);
    format.mSampleRate = 44100;
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kAudioFormatFlagIsPacked;
    if (bits == 24)
        format.mFormatFlags |= kAudioFormatFlagIsSignedInteger;
    if (bits > 8)
        meaning_flags |= kAudioFormatFlagIsBigEndian;
    format.mBytesPerPacket = bits / 8;
    format.mFramesPerPacket = 1;
    format.mBytesPerFrame = bits / 8;
    format.mChannelsPerFrame = 1;
    format.mBitsPerChannel = bits;
    url = CFURLCreateFromFileSystemRepresentation(kCFAllocatorDefault,
                (const UInt8 *)path, (CFIndex)strlen(path), false);
    if (!check(url != NULL, "create file URL") ||
        !status_ok(AudioFileCreateWithURL(url, kAudioFileWAVEType, &format,
                                         kAudioFileFlags_EraseFile, &file),
                   "AudioFileCreateWithURL"))
        goto done;
    packet_count = frames;
    if (!status_ok(AudioFileWritePackets(file, false, sample_bytes, NULL, 0,
                                        &packet_count, samples),
                   "AudioFileWritePackets") ||
        !check(packet_count == frames, "write all requested frames"))
        goto done;
    {
        OSStatus status = AudioFileClose(file);
        file = NULL;
        if (!status_ok(status, "AudioFileClose writer"))
            goto done;
    }
    if (!inspect_riff(path, samples, sample_bytes) ||
        !status_ok(AudioFileOpenURL(url, kAudioFileReadPermission, 0, &file),
                   "AudioFileOpenURL"))
        goto done;
    if (!property_u64(file, kAudioFilePropertyAudioDataByteCount, sample_bytes,
                      "audio byte count excludes padding") ||
        !property_u64(file, kAudioFilePropertyAudioDataPacketCount, frames,
                      "audio packet count excludes padding"))
        goto done;
    size = sizeof(reopened);
    if (!status_ok(AudioFileGetProperty(file, kAudioFilePropertyDataFormat,
                                       &size, &reopened), "reopened format") ||
        !check(size == sizeof(reopened) &&
               reopened.mSampleRate == format.mSampleRate &&
               reopened.mFormatID == kAudioFormatLinearPCM &&
               reopened.mBytesPerPacket == bits / 8 &&
               reopened.mFramesPerPacket == 1 &&
               reopened.mBytesPerFrame == bits / 8 &&
               reopened.mChannelsPerFrame == 1 &&
               reopened.mBitsPerChannel == bits,
               "reopened PCM rate, format and frame layout") ||
        /* Full-width mono samples make packing, alignment and interleaving
         * flag normalization immaterial; byte order matters only above 8 bits. */
        !check((reopened.mFormatFlags & meaning_flags) ==
               (format.mFormatFlags & meaning_flags),
               "reopened PCM sample interpretation"))
        goto done;
    packet_count = frames;
    bytes = sizeof(actual);
    if (!status_ok(AudioFileReadPacketData(file, false, &bytes, NULL, 0,
                                          &packet_count, actual),
                   "AudioFileReadPacketData") ||
        !check(packet_count == frames && bytes == sample_bytes &&
               memcmp(actual, samples, sample_bytes) == 0,
               "readback returns exactly the original frames"))
        goto done;
    /* Request one extra frame with enough capacity for it. The documented
     * output counts at EOF must exclude physical RIFF padding. */
    packet_count = frames + 1;
    bytes = packet_count * format.mBytesPerPacket;
    if (!check(bytes <= sizeof(actual), "bounded read beyond audio end"))
        goto done;
    memset(actual, 0, sizeof(actual));
    {
        OSStatus status = AudioFileReadPacketData(file, false, &bytes, NULL, 0,
                                                  &packet_count, actual);
        /* The public contract describes reduced counts and an EOF result;
         * do not require a particular success/EOF reporting convention. */
        if (!check(status == noErr || status == kAudioFileEndOfFileError,
                   "extended packet read succeeds or reports EOF") ||
            !check(packet_count == frames && bytes == sample_bytes &&
                   memcmp(actual, samples, sample_bytes) == 0,
                   "read beyond audio end excludes padding and extra frames"))
            goto done;
    }
    if (!status_ok(ExtAudioFileOpenURL(url, &extended), "ExtAudioFileOpenURL"))
        goto done;
    size = sizeof(frame_count);
    if (!status_ok(ExtAudioFileGetProperty(extended,
                   kExtAudioFileProperty_FileLengthFrames, &size, &frame_count),
                   "file frame count") ||
        !check(size == sizeof(frame_count) && frame_count == frames,
               "file frame count excludes padding"))
        goto done;
    ok = 1;
done:
    if (extended && !status_ok(ExtAudioFileDispose(extended), "ExtAudioFileDispose"))
        ok = 0;
    if (file && !status_ok(AudioFileClose(file), "AudioFileClose reader/cleanup"))
        ok = 0;
    if (url)
        CFRelease(url);
    /* Each path belongs to this run's private mkdtemp directory. */
    if (access(path, F_OK) == 0 && unlink(path) != 0)
        ok = check(0, "remove temporary WAVE file");
    printf("%s: WAVE mono %u-bit %u frames\n", ok ? "PASS" : "FAIL",
           (unsigned)bits, (unsigned)frames);
    return ok;
}

int main(void)
{
    char directory[] = "/tmp/maclinx-wave-alignment-XXXXXX";
    const UInt32 frame_counts[] = {1, 2, 3, 4};
    unsigned cases = 0;
    int ok = 1;
    if (!check(mkdtemp(directory) != NULL, "create private fixture directory")) {
        ok = 0;
        goto done;
    }
    for (size_t i = 0; i < sizeof(frame_counts) / sizeof(frame_counts[0]); ++i) {
        cases += run_case(directory, 8, frame_counts[i]);
        cases += run_case(directory, 24, frame_counts[i]);
    }
    ok = check(rmdir(directory) == 0, "remove private fixture directory");
done:
    ok = ok && cases == 8 && failures == 0;
    printf("{\"schema_version\":1,\"probe\":\"wave_alignment\",\"status\":\"%s\","
           "\"checks\":%u,\"failures\":%u,\"cases\":%u}\n",
           ok ? "PASS" : "FAIL", checks, failures, cases);
    return ok ? 0 : 1;
}
