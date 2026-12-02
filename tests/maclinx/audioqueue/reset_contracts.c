/* Original public-API reset regression; see README.md for contract sources.
 * This fixture never starts an audio device or uses private queue state. */
#include <AudioToolbox/AudioQueue.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

struct callback_state {
    int armed;
    int resetting;
    int attempts;
    int completed;
    int inside_reset;
    int identity_ok;
    OSStatus enqueue_status;
    AudioQueueRef queue;
    AudioQueueBufferRef buffer;
};

/* Static storage remains valid even when a broken runtime cannot drain. */
static struct callback_state state;
static int checks;
static int failures;
static int blocked;

#define LOAD(field) __atomic_load_n(&state.field, __ATOMIC_SEQ_CST)
#define STORE(field, value) __atomic_store_n(&state.field, (value), __ATOMIC_SEQ_CST)
#define CHECK(test) do { ++checks; if (!(test)) { ++failures; \
    printf("FAIL line %d: %s\n", __LINE__, #test); } } while (0)

static void output_callback(void *context, AudioQueueRef queue,
                            AudioQueueBufferRef buffer)
{
    struct callback_state *callback = context;
    int expected = 1;
    if (!__atomic_compare_exchange_n(&callback->armed, &expected, 2, 0,
                                     __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
        return;

    STORE(attempts, 1);
    int inside = LOAD(resetting);
    int identity = queue == LOAD(queue) && buffer == LOAD(buffer);
    STORE(identity_ok, identity);
    /* Only the supplied, known-valid queue buffer is ever re-enqueued. */
    if (identity) {
        OSStatus result = AudioQueueEnqueueBuffer(queue, buffer, 0, NULL);
        STORE(enqueue_status, result);
    }
    STORE(inside_reset, inside && LOAD(resetting));
    STORE(completed, 1);
}

static void prerequisite(const char *name, OSStatus result)
{
    ++checks;
    ++failures;
    blocked = 1;
    printf("BLOCKED %s: OSStatus=%ld\n", name, (long)result);
}

int main(void)
{
    AudioStreamBasicDescription format;
    AudioQueueRef queue = NULL;
    AudioQueueBufferRef buffer = NULL;
    OSStatus result;
    int admitted = 0;
    memset(&format, 0, sizeof(format));
    format.mSampleRate = 44100;
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kAudioFormatFlagIsSignedInteger |
                          kAudioFormatFlagIsPacked;
    format.mBytesPerPacket = 2;
    format.mFramesPerPacket = 1;
    format.mBytesPerFrame = 2;
    format.mChannelsPerFrame = 1;
    format.mBitsPerChannel = 16;

    CHECK(kAudioQueueErr_EnqueueDuringReset == -66632);
    result = AudioQueueNewOutput(&format, output_callback, &state,
                                 NULL, NULL, 0, &queue);
    if (result != 0 || queue == NULL) {
        prerequisite("PCM output queue creation", result);
        goto cleanup;
    }
    STORE(queue, queue);
    result = AudioQueueAllocateBuffer(queue, 128, &buffer);
    if (result != 0 || buffer == NULL) {
        prerequisite("buffer allocation", result);
        goto cleanup;
    }
    if (buffer->mAudioData == NULL || buffer->mAudioDataBytesCapacity < 128) {
        prerequisite("valid nonempty buffer storage", 0);
        goto cleanup;
    }
    memset(buffer->mAudioData, 0, 128);
    buffer->mAudioDataByteSize = 128;
    STORE(buffer, buffer);
    result = AudioQueueEnqueueBuffer(queue, buffer, 0, NULL);
    if (result != 0) {
        prerequisite("initial enqueue", result);
        goto cleanup;
    }

    STORE(resetting, 1);
    STORE(armed, 1);
    result = AudioQueueReset(queue);
    STORE(resetting, 0);
    /* The claimed gate, rather than a later callback store, tells cleanup
     * whether an enqueue may still be in flight. */
    admitted = __atomic_exchange_n(&state.armed, 0, __ATOMIC_SEQ_CST) == 2;
    CHECK(result == 0);

    /* A callback already admitted before disarming may still finish. Bound
     * the observation wait; never dispose while that enqueue is in flight. */
    for (int i = 0; admitted && !LOAD(completed) && i < 200; ++i) {
        const struct timespec pause = { 0, 10000000 };
        nanosleep(&pause, NULL);
    }
    if (!LOAD(attempts) || !LOAD(completed) || !LOAD(inside_reset)) {
        prerequisite("callback enqueue wholly observed during reset", 0);
        if (admitted && !LOAD(completed))
            goto summary;
        goto cleanup;
    }
    CHECK(LOAD(attempts) == 1);
    CHECK(LOAD(identity_ok));
    CHECK(LOAD(enqueue_status) == kAudioQueueErr_EnqueueDuringReset);
    printf("reset callback enqueue OSStatus=%ld\n", (long)LOAD(enqueue_status));

cleanup:
    /* In particular, a wrongly accepted enqueue cannot recur during dispose. */
    STORE(armed, 0);
    if (queue != NULL)
        CHECK(AudioQueueDispose(queue, 1) == 0);
summary:
    printf("{\"schema_version\":1,\"probe\":\"audioqueue_reset\","
           "\"status\":\"%s\",\"checks\":%d,\"failures\":%d,"
           "\"blocked\":%s}\n", failures == 0 ? "PASS" : "FAIL",
           checks, failures, blocked ? "true" : "false");
    return failures == 0 ? 0 : (blocked ? 77 : 1);
}
