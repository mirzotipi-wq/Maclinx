/* Original CMSampleBuffer contract regressions.
 * Sources (public Apple documentation, no implementation consulted):
 * https://developer.apple.com/documentation/coremedia/cmsamplebuffergetpresentationtimestamp(_:)
 * https://developer.apple.com/documentation/coremedia/cmsamplebuffercallforeachsample(_:callback:refcon:)
 * Build against CoreMedia/CoreFoundation in a Darwin guest or native macOS.
 */
#include <CoreMedia/CMSampleBuffer.h>
#include <CoreFoundation/CFData.h>
#include <stdio.h>
#include <string.h>

static int checks;
static int failures;
#define CHECK(test) do { ++checks; if (!(test)) { ++failures; \
    printf("FAIL line %d: %s\n", __LINE__, #test); } } while (0)

struct iteration {
    int calls;
    CMItemCount stop;
    CMTime expected[3];
};

static OSStatus visit(CMSampleBufferRef sample, CMItemCount index, void *context)
{
    struct iteration *state = context;
    CHECK(index >= 0 && index < 3);
    if (index < 0 || index >= 3)
        return -19002;
    CHECK(index == state->calls);
    CHECK(CMSampleBufferGetNumSamples(sample) == 1);
    CHECK(CMTimeCompare(CMSampleBufferGetPresentationTimeStamp(sample), state->expected[index]) == 0);
    ++state->calls;
    return index == state->stop ? -19001 : 0;
}

static CMSampleBufferRef make_buffer(CMItemCount samples, CMItemCount entries,
    const CMSampleTimingInfo *timing, CMItemCount size_entries, const size_t *sizes)
{
    CMSampleBufferRef buffer = NULL;
    CHECK(CMSampleBufferCreateReady(NULL, NULL, NULL, samples, entries, timing,
        size_entries, sizes, &buffer) == 0);
    CHECK(buffer != NULL);
    return buffer;
}

static const UInt8 attachment_bytes[3][4] = {
    { 0x19, 0x00, 0x73, 0xff },
    { 0xa2, 0x01, 0x00, 0x45 },
    { 0x00, 0xe7, 0x02, 0x98 }
};

struct retained_iteration {
    int calls;
    const CMSampleTimingInfo *timing;
    const size_t *sizes;
    CMSampleBufferRef children[3];
};

static void check_child(CMSampleBufferRef sample, CMItemCount index,
    const struct retained_iteration *state)
{
    CHECK(CMSampleBufferGetNumSamples(sample) == 1);
    CMBlockBufferRef data = CMSampleBufferGetDataBuffer(sample);
    CHECK(data != NULL);
    if (data != NULL)
        CHECK(CMBlockBufferGetDataLength(data) == state->sizes[index]);
    CHECK(CMTimeCompare(CMSampleBufferGetDuration(sample), state->timing[index].duration) == 0);
    CHECK(CMTimeCompare(CMSampleBufferGetPresentationTimeStamp(sample),
        state->timing[index].presentationTimeStamp) == 0);
    CHECK(CMTimeCompare(CMSampleBufferGetDecodeTimeStamp(sample),
        state->timing[index].decodeTimeStamp) == 0);

    CFArrayRef attachments = CMSampleBufferGetSampleAttachmentsArray(sample, false);
    CHECK(attachments != NULL);
    if (attachments == NULL)
        return;
    CHECK(CFArrayGetCount(attachments) == 1);
    if (CFArrayGetCount(attachments) != 1)
        return;
    CFDictionaryRef dictionary = CFArrayGetValueAtIndex(attachments, 0);
    CHECK(dictionary != NULL && CFGetTypeID(dictionary) == CFDictionaryGetTypeID());
    if (dictionary == NULL || CFGetTypeID(dictionary) != CFDictionaryGetTypeID())
        return;
    CHECK(CFDictionaryGetValue(dictionary, kCMSampleAttachmentKey_NotSync)
        == (index == 1 ? kCFBooleanTrue : kCFBooleanFalse));
    CFTypeRef payload = CFDictionaryGetValue(dictionary,
        CFSTR("org.maclinx.samplebuffer.payload"));
    CHECK(payload != NULL && CFGetTypeID(payload) == CFDataGetTypeID());
    if (payload == NULL || CFGetTypeID(payload) != CFDataGetTypeID())
        return;
    CHECK(CFDataGetLength(payload) == sizeof(attachment_bytes[index]));
    if (CFDataGetLength(payload) == sizeof(attachment_bytes[index]))
        CHECK(memcmp(CFDataGetBytePtr(payload), attachment_bytes[index],
            sizeof(attachment_bytes[index])) == 0);
}

static OSStatus retain_child(CMSampleBufferRef sample, CMItemCount index, void *context)
{
    struct retained_iteration *state = context;
    CHECK(index >= 0 && index < 3);
    if (index < 0 || index >= 3)
        return -19002;
    CHECK(index == state->calls);
    ++state->calls;
    CHECK(sample != NULL && state->children[index] == NULL);
    if (sample == NULL || state->children[index] != NULL)
        return -19002;
    check_child(sample, index, state);
    state->children[index] = (CMSampleBufferRef)CFRetain(sample);
    return 0;
}

static void test_retained_children(void)
{
    const CMSampleTimingInfo timing[3] = {
        { CMTimeMake(1, 24), CMTimeMake(13, 24), CMTimeMake(11, 24) },
        { CMTimeMake(1, 30), CMTimeMake(8, 15), CMTimeMake(7, 15) },
        { CMTimeMake(1, 60), CMTimeMake(19, 30), CMTimeMake(3, 5) }
    };
    const size_t sizes[3] = { 2, 3, 5 };
    struct retained_iteration state = { 0, timing, sizes, { NULL, NULL, NULL } };
    CMBlockBufferRef data = NULL;
    CHECK(CMBlockBufferCreateWithMemoryBlock(NULL, NULL, 10, NULL, NULL, 0, 10,
        kCMBlockBufferAssureMemoryNowFlag, &data) == 0);
    CHECK(data != NULL);
    if (data == NULL)
        return;
    CMSampleBufferRef parent = NULL;
    CHECK(CMSampleBufferCreateReady(NULL, data, NULL, 3, 3, timing, 3, sizes, &parent) == 0);
    CFRelease(data);
    CHECK(parent != NULL);
    if (parent == NULL)
        return;
    CFArrayRef attachments = CMSampleBufferGetSampleAttachmentsArray(parent, true);
    CHECK(attachments != NULL && CFArrayGetCount(attachments) == 3);
    if (attachments == NULL || CFArrayGetCount(attachments) != 3) {
        CFRelease(parent);
        return;
    }
    for (CFIndex index = 0; index < 3; ++index) {
        CFMutableDictionaryRef dictionary = (CFMutableDictionaryRef)
            CFArrayGetValueAtIndex(attachments, index);
        CHECK(dictionary != NULL && CFGetTypeID(dictionary) == CFDictionaryGetTypeID());
        if (dictionary == NULL || CFGetTypeID(dictionary) != CFDictionaryGetTypeID())
            continue;
        CFDictionarySetValue(dictionary, kCMSampleAttachmentKey_NotSync,
            index == 1 ? kCFBooleanTrue : kCFBooleanFalse);
        CFDataRef payload = CFDataCreate(NULL, attachment_bytes[index],
            sizeof(attachment_bytes[index]));
        CHECK(payload != NULL);
        if (payload != NULL) {
            CFDictionarySetValue(dictionary, CFSTR("org.maclinx.samplebuffer.payload"), payload);
            // Only attachment dictionaries own this dynamic value from here on.
            CFRelease(payload);
        }
    }
    CHECK(CMSampleBufferCallForEachSample(parent, retain_child, &state) == 0);
    CHECK(state.calls == 3);
    CFRelease(parent);
    for (CMItemCount index = 0; index < 3; ++index) {
        CHECK(state.children[index] != NULL);
        if (state.children[index] != NULL) {
            check_child(state.children[index], index, &state);
            CFRelease(state.children[index]);
        }
    }
}

int main(void)
{
    CMSampleTimingInfo timing[3] = {
        { CMTimeMake(1, 10), CMTimeMake(9, 10), kCMTimeInvalid },
        { CMTimeMake(1, 10), CMTimeMake(3, 10), kCMTimeInvalid },
        { CMTimeMake(1, 10), CMTimeMake(7, 10), kCMTimeInvalid }
    };
    size_t size = 1;
    CMSampleBufferRef buffer = make_buffer(3, 3, timing, 1, &size);
    CHECK(CMTimeCompare(CMSampleBufferGetPresentationTimeStamp(buffer), CMTimeMake(3, 10)) == 0);
    struct iteration state = { 0, 1, {
        timing[0].presentationTimeStamp, timing[1].presentationTimeStamp,
        timing[2].presentationTimeStamp } };
    CHECK(CMSampleBufferCallForEachSample(buffer, visit, &state) == -19001);
    CHECK(state.calls == 2);
    state.calls = 0;
    state.stop = -1;
    CHECK(CMSampleBufferCallForEachSample(buffer, visit, &state) == 0);
    CHECK(state.calls == 3);
    CFRelease(buffer);

    // The smallest rational timestamp has the largest numerator here.
    timing[0].presentationTimeStamp = CMTimeMake(1, 2);
    timing[1].presentationTimeStamp = CMTimeMake(2, 3);
    timing[2].presentationTimeStamp = CMTimeMake(3, 8);
    buffer = make_buffer(3, 3, timing, 0, NULL);
    CHECK(CMTimeCompare(CMSampleBufferGetPresentationTimeStamp(buffer), CMTimeMake(3, 8)) == 0);
    state.calls = 0;
    CHECK(CMSampleBufferCallForEachSample(buffer, visit, &state) == kCMSampleBufferError_CannotSubdivide);
    CHECK(state.calls == 0);
    CFRelease(buffer);

    timing[1].presentationTimeStamp = CMTimeMake(-1, 3);
    buffer = make_buffer(3, 3, timing, 1, &size);
    CHECK(CMTimeCompare(CMSampleBufferGetPresentationTimeStamp(buffer), CMTimeMake(-1, 3)) == 0);
    CFRelease(buffer);

    // A shared timing entry remains the start time of the sample sequence.
    buffer = make_buffer(3, 1, timing, 1, &size);
    CHECK(CMTimeCompare(CMSampleBufferGetPresentationTimeStamp(buffer), CMTimeMake(1, 2)) == 0);
    CFRelease(buffer);
    buffer = make_buffer(1, 0, NULL, 0, NULL);
    CHECK(CMTIME_IS_INVALID(CMSampleBufferGetPresentationTimeStamp(buffer)));
    CFRelease(buffer);
    CHECK(CMTIME_IS_INVALID(CMSampleBufferGetPresentationTimeStamp(NULL)));
    test_retained_children();
    printf("{\"schema_version\":1,\"probe\":\"samplebuffer_contracts\","
           "\"status\":\"%s\",\"checks\":%d,\"failures\":%d}\n",
           failures == 0 ? "PASS" : "FAIL", checks, failures);
    return failures != 0;
}
