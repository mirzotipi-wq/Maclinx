/* SPDX-License-Identifier: GPL-3.0-or-later
 * Original application workload. Framework behavior is reached through public
 * AudioToolbox, AudioUnit and CoreMIDI APIs, never through private backends.
 */
#include "StudioAudio.h"
#include "StudioAudioBuffers.h"
#include "StudioMix.h"
#include "../audiounit/OriginalAUHost.h"
#include <AudioToolbox/AudioFile.h>
#include <AudioToolbox/AudioQueue.h>
#include <AudioToolbox/ExtendedAudioFile.h>
#include <CarbonCore/MacErrors.h>
#include <CoreFoundation/CFURL.h>
#include <CoreMIDI/MIDI1.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits.h>
#include <memory>
#include <new>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {
constexpr size_t QueueFrames = 1024;
constexpr size_t QueueBytes = QueueFrames * mxstudio::StereoFrameBytes;
constexpr size_t QueueBuffers = 3;
constexpr uint32_t MIDIQueueSize = 64;
static_assert(std::atomic<uint64_t>::is_always_lock_free && std::atomic<uint32_t>::is_always_lock_free
              && std::atomic<bool>::is_always_lock_free && std::atomic<OSStatus>::is_always_lock_free,
              "Studio callbacks require lock-free counters on the selected target");

struct Track {
    MXStudioAudioTrack settings{440, 1, 0, false};
    std::vector<float> media;
    bool loadFailed = false;
};
struct BufferIdentity {
    AudioQueueBufferRef buffer = nullptr;
    void* data = nullptr;
    UInt32 capacity = 0;
};
struct QueueState {
    AudioQueueRef queue = nullptr;
    std::array<BufferIdentity, QueueBuffers> buffers{};
    std::atomic_flag callback = ATOMIC_FLAG_INIT;
    std::atomic<bool> accepting{false}, requeue{false}, complete{false};
    std::atomic<OSStatus> error{noErr};
    std::atomic<uint64_t> copied{0};
    size_t cursor = 0; // callback entry guard, or control thread after drain
    bool started = false, drainRequested = false;
    const float* output = nullptr;
    size_t frames = 0;
    std::vector<float> capture;
};
struct MIDIMessage { uint8_t status, data1, data2; };
struct MIDIState {
    MIDIClientRef client{};
    MIDIEndpointRef destination{};
    MIDIPortRef output{};
    bool ready = false;
    OSStatus status = noErr;
    std::atomic<bool> accepting{false};
    std::atomic_flag producer = ATOMIC_FLAG_INIT;
    std::atomic<uint32_t> head{0}, tail{0};
    std::atomic<uint64_t> received{0}, dropped{0};
    std::array<MIDIMessage, MIDIQueueSize> messages{};
    bool overrideTone = false;
    uint8_t channel = 0, note = 69, velocity = 0;
};
}

struct MXStudioAudio {
    MXStudioAudioConfig config{};
    std::array<Track, MXStudioAudioMaximumTracks> tracks;
    std::vector<float> rendered, captured;
    MXStudioMeter renderMeter{}, captureMeter{};
    uint64_t revision = 1, renderedRevision = 0;
    uint64_t playbackCopied = 0, captureCopied = 0;
    bool captureFull = false, destroying = false;
    OSStatus lastStatus = noErr;
    std::unique_ptr<QueueState> playback, recording;
    MIDIState midi;
};

namespace {
OSStatus save(MXStudioAudio* engine, OSStatus status)
{
    if (engine) engine->lastStatus = status;
    return status;
}
template<class Work> OSStatus control(MXStudioAudio* engine, Work work)
{
    if (!engine) return kAudio_ParamError;
    try { return save(engine, work()); }
    catch (const std::bad_alloc&) { return save(engine, memFullErr); }
}
bool idle(const MXStudioAudio& engine)
{ return !engine.destroying && !engine.playback && !engine.recording; }
bool ready(const MXStudioAudio& engine)
{
    if (engine.destroying) return false;
    for (uint32_t i = 0; i < engine.config.trackCount; ++i)
        if (engine.tracks[i].loadFailed) return false;
    return true;
}
bool currentRender(const MXStudioAudio& engine)
{ return ready(engine) && !engine.rendered.empty() && engine.renderedRevision == engine.revision; }
bool validTrack(const MXStudioAudio& engine, const MXStudioAudioTrack* track)
{
    return track && std::isfinite(track->frequency) && track->frequency >= 1
        && track->frequency <= 20000 && track->frequency < engine.config.sampleRate / 2
        && std::isfinite(track->gain) && track->gain >= 0 && track->gain <= 2
        && std::isfinite(track->pan) && track->pan >= -1 && track->pan <= 1;
}
AudioStreamBasicDescription pcmFormat(double rate)
{
    AudioStreamBasicDescription format{};
    format.mSampleRate = rate; format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kAudioFormatFlagsNativeFloatPacked;
    format.mBytesPerPacket = format.mBytesPerFrame = 8;
    format.mFramesPerPacket = 1; format.mChannelsPerFrame = 2; format.mBitsPerChannel = 32;
    return format;
}
OSStatus meter(const std::vector<float>& data, MXStudioMeter& result)
{
    return MXStudioMeasureStereo(data.data(), data.size() / 2, &result) == MXStudioMixSuccess
        ? noErr : kMXStudioAudioInvalidMedia;
}
OSStatus fileError()
{ return errno == ENOENT ? fnfErr : ioErr; }
bool validPath(const char* path)
{ return path && *path && ::strnlen(path, PATH_MAX) < PATH_MAX - 24; }
CFURLRef fileURL(const char* path)
{
    return CFURLCreateFromFileSystemRepresentation(kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(path), static_cast<CFIndex>(std::strlen(path)), false);
}
struct FileHandles {
    AudioFileID file = nullptr;
    ExtAudioFileRef extended = nullptr;
    OSStatus close()
    {
        OSStatus result = noErr;
        if (extended) { result = ExtAudioFileDispose(extended); extended = nullptr; }
        if (file) {
            const OSStatus next = AudioFileClose(file); file = nullptr;
            if (result == noErr) result = next;
        }
        return result;
    }
    ~FileHandles() { try { close(); } catch (...) {} }
};
struct TemporaryFile {
    std::string path;
    bool created = false, published = false;
    ~TemporaryFile() { if (created && !published) ::unlink(path.c_str()); }
};
struct HostSet {
    std::array<MXAUHost*, MXStudioAudioMaximumTracks> hosts{};
    OSStatus close()
    {
        OSStatus result = noErr;
        for (auto& host : hosts) if (host) {
            MXAUHost* current = host; host = nullptr;
            const OSStatus next = MXAUHostDestroy(current);
            if (result == noErr) result = next;
        }
        return result;
    }
    ~HostSet() { try { close(); } catch (...) {} }
};

void queueError(QueueState& state, OSStatus error)
{
    OSStatus expected = noErr;
    state.error.compare_exchange_strong(expected, error, std::memory_order_relaxed);
    state.accepting.store(false, std::memory_order_release);
    state.requeue.store(false, std::memory_order_release);
}
bool knownBuffer(const QueueState& state, AudioQueueBufferRef buffer)
{
    for (const auto& known : state.buffers)
        if (known.buffer == buffer && buffer)
            return buffer->mAudioData == known.data && buffer->mAudioDataBytesCapacity == known.capacity;
    return false;
}
OSStatus enqueue(AudioQueueRef queue, AudioQueueBufferRef buffer) noexcept
{
    // Public C callbacks must not let an exception escape. No allocation occurs
    // in our callback; an inherited framework allocation failure is a status.
    try { return AudioQueueEnqueueBuffer(queue, buffer, 0, nullptr); }
    catch (const std::bad_alloc&) { return memFullErr; }
    catch (...) { return kMXStudioAudioInvalidState; }
}
void outputCallback(void* context, AudioQueueRef queue, AudioQueueBufferRef buffer)
{
    auto& state = *static_cast<QueueState*>(context);
    if (!state.accepting.load(std::memory_order_acquire)) return;
    if (state.callback.test_and_set(std::memory_order_acquire)) {
        queueError(state, kMXStudioAudioInvalidState); return;
    }
    if (!knownBuffer(state, buffer)) queueError(state, kAudioQueueErr_InvalidBuffer);
    else {
        size_t bytes = 0;
        if (!mxstudio::copyPlayback(state.output, state.frames, state.cursor,
                                   buffer->mAudioData, buffer->mAudioDataBytesCapacity, bytes))
            queueError(state, kAudioQueueErr_InvalidBuffer);
        else {
            state.copied.store(state.cursor, std::memory_order_release);
            buffer->mAudioDataByteSize = static_cast<UInt32>(bytes);
            if (bytes && state.requeue.load(std::memory_order_acquire)) {
                const OSStatus result = enqueue(queue, buffer);
                if (result != noErr) queueError(state, result);
            }
            if (state.cursor == state.frames) state.complete.store(true, std::memory_order_release);
        }
    }
    state.callback.clear(std::memory_order_release);
}
void inputCallback(void* context, AudioQueueRef queue, AudioQueueBufferRef buffer,
                   const AudioTimeStamp*, UInt32, const AudioStreamPacketDescription*)
{
    auto& state = *static_cast<QueueState*>(context);
    if (!state.accepting.load(std::memory_order_acquire)) return;
    if (state.callback.test_and_set(std::memory_order_acquire)) {
        queueError(state, kMXStudioAudioInvalidState); return;
    }
    size_t copied = 0;
    if (!knownBuffer(state, buffer)
        || !mxstudio::appendCapture(buffer->mAudioData, buffer->mAudioDataByteSize,
              buffer->mAudioDataBytesCapacity, state.capture.data(), state.frames, state.cursor, copied))
        queueError(state, kAudioQueueErr_InvalidBuffer);
    else {
        state.copied.store(state.cursor, std::memory_order_release);
        if (state.cursor == state.frames) {
            state.complete.store(true, std::memory_order_release);
            state.requeue.store(false, std::memory_order_release);
        }
        if (state.requeue.load(std::memory_order_acquire)) {
            buffer->mAudioDataByteSize = 0;
            const OSStatus result = enqueue(queue, buffer);
            if (result != noErr) queueError(state, result);
        }
    }
    state.callback.clear(std::memory_order_release);
}

bool noteMessage(const MIDIMessage& message)
{
    return ((message.status & 0xf0) == 0x80 || (message.status & 0xf0) == 0x90)
        && message.data1 < 128 && message.data2 < 128;
}
void midiCallback(const MIDIPacketList* list, void* context, void*)
{
    auto& state = *static_cast<MIDIState*>(context);
    if (!state.accepting.load(std::memory_order_acquire)) return;
    if (!list || list->numPackets > 64 || state.producer.test_and_set(std::memory_order_acquire)) {
        state.dropped.fetch_add(1, std::memory_order_relaxed); return;
    }
    const MIDIPacket* packet = &list->packet[0];
    for (UInt32 i = 0; i < list->numPackets; ++i, packet = MIDIPacketNext(packet)) {
        // This fixture accepts explicit three-byte note messages, not running
        // status, SysEx, timestamps, MIDI 2.0 or arbitrary controller mapping.
        if (!packet->length || packet->length > 256 || packet->length % 3) {
            state.dropped.fetch_add(1, std::memory_order_relaxed); continue;
        }
        for (UInt16 byte = 0; byte < packet->length; byte += 3) {
            const MIDIMessage message{packet->data[byte], packet->data[byte + 1], packet->data[byte + 2]};
            const uint32_t head = state.head.load(std::memory_order_relaxed);
            if (!noteMessage(message) || head - state.tail.load(std::memory_order_acquire) >= MIDIQueueSize) {
                state.dropped.fetch_add(1, std::memory_order_relaxed); continue;
            }
            state.messages[head % MIDIQueueSize] = message;
            state.head.store(head + 1, std::memory_order_release);
            // A snapshot's receipt count is a lower bound that a subsequent
            // control-thread ring drain can safely use for an injection ack.
            state.received.fetch_add(1, std::memory_order_release);
        }
    }
    state.producer.clear(std::memory_order_release);
}
void initializeMIDI(MXStudioAudio& engine)
{
    auto& state = engine.midi;
    state.status = MIDIClientCreate(CFSTR("Maclinx Studio local input"), nullptr, nullptr, &state.client);
    if (state.status == noErr)
        state.status = MIDIDestinationCreate(state.client, CFSTR("Studio note destination"),
                                             midiCallback, &state, &state.destination);
    if (state.status == noErr)
        state.status = MIDIOutputPortCreate(state.client, CFSTR("Studio injection"), &state.output);
    state.ready = state.status == noErr;
    state.accepting.store(state.ready, std::memory_order_release);
    // A partially initialized client remains owned here until Destroy, so a
    // cleanup failure cannot leave an asynchronous callback with a dead context.
}

OSStatus readFile(MXStudioAudio& engine, const char* path, std::vector<float>& result)
{
    if (!validPath(path)) return kAudio_ParamError;
    struct stat attributes{};
    if (::stat(path, &attributes) != 0) return fileError();
    if (!S_ISREG(attributes.st_mode) || attributes.st_size <= 0) return kMXStudioAudioInvalidMedia;
    if (attributes.st_size > MXStudioAudioMaximumFileBytes) return kMXStudioAudioLimitExceeded;
    CFURLRef url = fileURL(path);
    if (!url) return memFullErr;
    FileHandles handles;
    OSStatus status = ExtAudioFileOpenURL(url, &handles.extended);
    CFRelease(url);
    if (status != noErr) return status;
    if (!handles.extended) return kMXStudioAudioInvalidMedia;
    AudioStreamBasicDescription source{};
    UInt32 size = sizeof(source);
    status = ExtAudioFileGetProperty(handles.extended, kExtAudioFileProperty_FileDataFormat, &size, &source);
    if (status != noErr) return status;
    if (size != sizeof(source) || !std::isfinite(source.mSampleRate) || source.mSampleRate <= 0
        || !source.mChannelsPerFrame || source.mChannelsPerFrame > 32) return kMXStudioAudioInvalidMedia;
    const AudioStreamBasicDescription client = pcmFormat(engine.config.sampleRate);
    status = ExtAudioFileSetProperty(handles.extended, kExtAudioFileProperty_ClientDataFormat,
                                     sizeof(client), &client);
    if (status != noErr) return status;
    result.resize(static_cast<size_t>(engine.config.maximumFrames) * 2);
    size_t total = 0;
    std::array<float, 2> extra{};
    for (;;) {
        const size_t available = static_cast<size_t>(engine.config.maximumFrames) - total;
        const UInt32 request = static_cast<UInt32>(std::min(available, QueueFrames));
        // One extra frame distinguishes an exact-capacity file from truncation.
        UInt32 count = available ? request : 1;
        const UInt32 capacity = count * 8;
        float* destination = available ? result.data() + total * 2 : extra.data();
        AudioBufferList buffer{};
        buffer.mNumberBuffers = 1; buffer.mBuffers[0] = {2, capacity, destination};
        status = ExtAudioFileRead(handles.extended, &count, &buffer);
        if (status != noErr) return status;
        if (count > (available ? request : 1) || buffer.mNumberBuffers != 1
            || buffer.mBuffers[0].mNumberChannels != 2 || buffer.mBuffers[0].mData != destination
            || buffer.mBuffers[0].mDataByteSize != count * 8) return kMXStudioAudioInvalidMedia;
        if (!count) break;
        if (!available) return kMXStudioAudioLimitExceeded;
        total += count;
    }
    if (!total) return kMXStudioAudioInvalidMedia;
    result.resize(total * 2);
    MXStudioMeter checked{};
    status = meter(result, checked);
    const OSStatus close = handles.close();
    return status != noErr ? status : close;
}

OSStatus exportFile(MXStudioAudio& engine, const char* path, const std::vector<float>& data)
{
    if (!validPath(path)) return kAudio_ParamError;
    if (data.empty()) return kMXStudioAudioInvalidState;
    struct stat existing{};
    if (::lstat(path, &existing) == 0) {
        if (!S_ISREG(existing.st_mode)) return kMXStudioAudioInvalidMedia;
    } else if (errno != ENOENT) return fileError();
    TemporaryFile temporary;
    temporary.path = std::string(path) + ".mxstudio-XXXXXX";
    const int descriptor = ::mkstemp(&temporary.path[0]);
    if (descriptor < 0) return fileError();
    temporary.created = true;
    if (::close(descriptor) != 0) return fileError();
    CFURLRef url = fileURL(temporary.path.c_str());
    if (!url) return memFullErr;
    FileHandles handles;
    AudioStreamBasicDescription format = pcmFormat(engine.config.sampleRate);
    format.mFormatFlags &= ~kAudioFormatFlagIsBigEndian; // WAV's little-endian float32 storage
    OSStatus status = AudioFileCreateWithURL(url, kAudioFileWAVEType, &format,
                                            kAudioFileFlags_EraseFile, &handles.file);
    CFRelease(url);
    if (status != noErr) return status;
    if (!handles.file) return kMXStudioAudioInvalidMedia;
    status = ExtAudioFileWrapAudioFileID(handles.file, true, &handles.extended);
    if (status != noErr) return status;
    if (!handles.extended) return kMXStudioAudioInvalidMedia;
    const AudioStreamBasicDescription client = pcmFormat(engine.config.sampleRate);
    status = ExtAudioFileSetProperty(handles.extended, kExtAudioFileProperty_ClientDataFormat,
                                     sizeof(client), &client);
    const size_t total = data.size() / 2;
    for (size_t frame = 0; frame < total && status == noErr; frame += QueueFrames) {
        const UInt32 count = static_cast<UInt32>(std::min(total - frame, QueueFrames));
        AudioBufferList buffer{};
        buffer.mNumberBuffers = 1;
        buffer.mBuffers[0] = {2, count * 8, const_cast<float*>(data.data() + frame * 2)};
        status = ExtAudioFileWrite(handles.extended, count, &buffer);
    }
    // Ownership stays with AudioFileID so final close errors are observable.
    const OSStatus close = handles.close();
    if (status == noErr) status = close;
    if (status != noErr) return status;
    // The temporary file is in the destination directory; rename publishes the
    // complete result atomically. This is not a crash-durability guarantee.
    if (::rename(temporary.path.c_str(), path) != 0) return fileError();
    temporary.published = true;
    return noErr;
}

OSStatus prepareHost(MXStudioAudio& engine, uint32_t track, MXAUHost* host)
{
    struct Setting { MXOriginalKind kind; uint32_t parameter; float value; };
    const Setting neutral[] = {{MXOriginalGain, 0, 1}, {MXOriginalDelay, 1, 0},
        {MXOriginalDelay, 2, 0}, {MXOriginalEQ, 1, 1}, {MXOriginalEQ, 2, 1},
        {MXOriginalCompressor, 1, 1}, {MXOriginalCompressor, 2, 1}, {MXOriginalSine, 1, 0.25f}};
    for (const auto& setting : neutral) {
        const OSStatus result = MXAUHostSet(host, setting.kind, setting.parameter, setting.value);
        if (result != noErr) return result;
    }
    if (!engine.tracks[track].media.empty()) return noErr;
    if (!track && engine.midi.overrideTone)
        return MXAUHostMIDI(host, (engine.midi.velocity ? 0x90 : 0x80) | engine.midi.channel,
                            engine.midi.note, engine.midi.velocity, 0);
    OSStatus result = MXAUHostMIDI(host, 0x90, 69, 127, 0);
    if (result == noErr)
        result = MXAUHostSchedule(host, MXOriginalSine, 0,
                                 static_cast<float>(engine.tracks[track].settings.frequency), 0);
    return result;
}
OSStatus render(MXStudioAudio& engine, uint64_t frames)
{
    if (!idle(engine) || !ready(engine)) return kMXStudioAudioInvalidState;
    if (!frames || frames > engine.config.maximumFrames) return kMXStudioAudioLimitExceeded;
    std::vector<float> rendered(static_cast<size_t>(frames) * 2);
    HostSet hostSet;
    for (uint32_t i = 0; i < engine.config.trackCount; ++i) {
        OSStatus result = noErr;
        hostSet.hosts[i] = MXAUHostCreate(engine.config.sampleRate, MXStudioAudioRenderSliceFrames, &result);
        if (result != noErr) return result;
        if (!hostSet.hosts[i]) return kAudioUnitErr_FailedInitialization;
        result = prepareHost(engine, i, hostSet.hosts[i]);
        if (result != noErr) return result;
    }
    std::array<std::array<float, MXStudioAudioRenderSliceFrames * 2>, MXStudioAudioMaximumTracks> tracks{};
    std::array<float, MXStudioAudioRenderSliceFrames * 2> scratch{};
    std::array<MXStudioMixInput, MXStudioAudioMaximumTracks> inputs{};
    const MXOriginalKind chain[] = {MXOriginalGain, MXOriginalDelay, MXOriginalEQ, MXOriginalCompressor};
    for (uint64_t frame = 0; frame < frames; frame += MXStudioAudioRenderSliceFrames) {
        const uint32_t count = static_cast<uint32_t>(std::min<uint64_t>(frames - frame, MXStudioAudioRenderSliceFrames));
        for (uint32_t i = 0; i < engine.config.trackCount; ++i) {
            const auto& track = engine.tracks[i];
            float* source = tracks[i].data();
            float* destination = scratch.data();
            OSStatus result = noErr;
            if (track.media.empty())
                result = MXAUHostRender(hostSet.hosts[i], MXOriginalSine, nullptr, source, count, frame);
            else {
                std::fill_n(source, count * 2, 0.0f);
                const size_t mediaFrames = track.media.size() / 2;
                if (frame < mediaFrames) {
                    const size_t available = std::min<size_t>(count, mediaFrames - static_cast<size_t>(frame));
                    std::memcpy(source, track.media.data() + static_cast<size_t>(frame) * 2, available * 8);
                }
            }
            for (const auto kind : chain) {
                if (result != noErr) break;
                result = MXAUHostRender(hostSet.hosts[i], kind, source, destination, count, frame);
                std::swap(source, destination);
            }
            if (result != noErr) return result;
            // Four stages leave each track in its own storage, not scratch.
            inputs[i] = {source, static_cast<float>(track.settings.gain),
                         static_cast<float>(track.settings.pan), track.settings.mute ? 1 : 0};
        }
        if (MXStudioMixStereo(inputs.data(), engine.config.trackCount, count,
                               rendered.data() + static_cast<size_t>(frame) * 2) != MXStudioMixSuccess)
            return kMXStudioAudioInvalidMedia;
    }
    MXStudioMeter measured{};
    OSStatus result = meter(rendered, measured);
    const OSStatus close = hostSet.close();
    if (result == noErr) result = close;
    if (result != noErr) return result;
    engine.rendered.swap(rendered);
    engine.renderMeter = measured;
    engine.renderedRevision = engine.revision;
    return noErr;
}

OSStatus allocateBuffers(QueueState& state)
{
    for (auto& known : state.buffers) {
        const OSStatus result = AudioQueueAllocateBuffer(state.queue, QueueBytes, &known.buffer);
        if (result != noErr) return result;
        if (!known.buffer || !known.buffer->mAudioData || known.buffer->mAudioDataBytesCapacity != QueueBytes)
            return kAudioQueueErr_InvalidBuffer;
        known.data = known.buffer->mAudioData;
        known.capacity = known.buffer->mAudioDataBytesCapacity;
    }
    return noErr;
}
OSStatus stopQueue(QueueState& state, bool captureTail)
{
    state.requeue.store(false, std::memory_order_release);
    if (!captureTail) state.accepting.store(false, std::memory_order_release);
    if (!state.queue) return noErr;
    OSStatus result = AudioQueueStop(state.queue, true);
    if (result != noErr) return result;
    state.accepting.store(false, std::memory_order_release);
    result = AudioQueueDispose(state.queue, true);
    if (result == noErr) { state.queue = nullptr; state.started = false; }
    return result;
}
OSStatus stopPlayback(MXStudioAudio& engine, bool includeCallbackError)
{
    if (!engine.playback) return noErr;
    auto& state = *engine.playback;
    const OSStatus result = stopQueue(state, false);
    if (result != noErr) return result;
    engine.playbackCopied = state.copied.load(std::memory_order_acquire);
    const OSStatus callback = state.error.load(std::memory_order_relaxed);
    engine.playback.reset();
    return includeCallbackError ? callback : noErr;
}
OSStatus stopRecording(MXStudioAudio& engine, bool publish)
{
    if (!engine.recording) return noErr;
    auto& state = *engine.recording;
    const bool started = state.started;
    OSStatus result = stopQueue(state, publish);
    if (result != noErr) return result;
    engine.captureCopied = state.copied.load(std::memory_order_acquire);
    engine.captureFull = state.complete.load(std::memory_order_acquire);
    if (publish && started) {
        result = state.error.load(std::memory_order_relaxed);
        if (result == noErr && !state.cursor) result = kMXStudioAudioInvalidMedia;
        if (result == noErr) {
            state.capture.resize(state.cursor * 2);
            MXStudioMeter measured{};
            result = meter(state.capture, measured);
            if (result == noErr) {
                engine.captured.swap(state.capture);
                engine.captureMeter = measured;
            }
        }
    }
    engine.recording.reset();
    return result;
}
OSStatus servicePlayback(MXStudioAudio& engine)
{
    if (!engine.playback || !engine.playback->started) return noErr;
    auto& state = *engine.playback;
    if (state.error.load(std::memory_order_relaxed) != noErr) return stopPlayback(engine, true);
    if (!state.complete.load(std::memory_order_acquire)) return noErr;
    if (!state.drainRequested) {
        const OSStatus result = AudioQueueStop(state.queue, false);
        if (result != noErr) return result;
        state.drainRequested = true;
    }
    UInt32 running = 1, size = sizeof(running);
    const OSStatus result = AudioQueueGetProperty(state.queue, kAudioQueueProperty_IsRunning, &running, &size);
    if (result != noErr) return result;
    if (size != sizeof(running) || running > 1) return kAudioQueueErr_InvalidPropertyValue;
    return running ? noErr : stopPlayback(engine, true);
}

OSStatus startPlayback(MXStudioAudio& engine)
{
    if (!idle(engine) || !currentRender(engine)) return kMXStudioAudioInvalidState;
    auto state = std::make_unique<QueueState>();
    state->output = engine.rendered.data(); state->frames = engine.rendered.size() / 2;
    // Publish ownership before an API can create asynchronous work. Failed
    // disposal leaves this context available for Stop/Destroy retry.
    engine.playback = std::move(state);
    OSStatus result = noErr;
    try {
        auto& queue = *engine.playback;
        const auto format = pcmFormat(engine.config.sampleRate);
        result = AudioQueueNewOutput(&format, outputCallback, &queue, nullptr, nullptr, 0, &queue.queue);
        if (result == noErr && !queue.queue) result = kAudioQueueErr_InvalidQueueType;
        if (result == noErr) result = allocateBuffers(queue);
        if (result == noErr) {
            queue.accepting.store(true, std::memory_order_release);
            queue.requeue.store(true, std::memory_order_release);
            for (const auto& buffer : queue.buffers) {
                outputCallback(&queue, queue.queue, buffer.buffer);
                result = queue.error.load(std::memory_order_relaxed);
                if (result != noErr || queue.complete.load(std::memory_order_acquire)) break;
            }
        }
        if (result == noErr) result = AudioQueueStart(queue.queue, nullptr);
        if (result == noErr) { queue.started = true; engine.playbackCopied = 0; }
    } catch (const std::bad_alloc&) { result = memFullErr; }
    if (result != noErr) {
        const OSStatus close = stopPlayback(engine, false);
        return close != noErr ? close : result;
    }
    return servicePlayback(engine);
}
OSStatus startRecording(MXStudioAudio& engine)
{
    if (!idle(engine)) return kMXStudioAudioInvalidState;
    auto state = std::make_unique<QueueState>();
    state->frames = static_cast<size_t>(engine.config.maximumFrames);
    state->capture.resize(state->frames * 2);
    engine.recording = std::move(state);
    OSStatus result = noErr;
    try {
        auto& queue = *engine.recording;
        const auto format = pcmFormat(engine.config.sampleRate);
        result = AudioQueueNewInput(&format, inputCallback, &queue, nullptr, nullptr, 0, &queue.queue);
        if (result == noErr && !queue.queue) result = kAudioQueueErr_InvalidQueueType;
        if (result == noErr) result = allocateBuffers(queue);
        if (result == noErr) {
            for (const auto& buffer : queue.buffers) {
                result = AudioQueueEnqueueBuffer(queue.queue, buffer.buffer, 0, nullptr);
                if (result != noErr) break;
            }
        }
        if (result == noErr) {
            queue.accepting.store(true, std::memory_order_release);
            queue.requeue.store(true, std::memory_order_release);
            result = AudioQueueStart(queue.queue, nullptr);
        }
        if (result == noErr) {
            queue.started = true; engine.captureCopied = 0; engine.captureFull = false;
        }
    } catch (const std::bad_alloc&) { result = memFullErr; }
    if (result != noErr) {
        const OSStatus close = stopRecording(engine, false);
        return close != noErr ? close : result;
    }
    return noErr;
}
} // namespace

extern "C" OSStatus MXStudioAudioCreate(const MXStudioAudioConfig* config, MXStudioAudio** out)
{
    if (!out) return kAudio_ParamError;
    *out = nullptr;
    if (!config || !std::isfinite(config->sampleRate) || std::floor(config->sampleRate) != config->sampleRate
        || config->sampleRate < 8000 || config->sampleRate > 192000 || !config->trackCount
        || !config->maximumFrames) return kAudio_ParamError;
    if (config->trackCount > MXStudioAudioMaximumTracks || config->maximumFrames > MXStudioAudioMaximumFrames)
        return kMXStudioAudioLimitExceeded;
    auto* engine = new(std::nothrow) MXStudioAudio;
    if (!engine) return memFullErr;
    engine->config = *config;
    // MIDI is optional: an unavailable endpoint does not turn offline rendering
    // into a failure. Its real status remains visible in every snapshot.
    try { initializeMIDI(*engine); }
    catch (const std::bad_alloc&) { engine->midi.status = memFullErr; }
    *out = engine;
    return noErr;
}
extern "C" OSStatus MXStudioAudioDestroy(MXStudioAudio* engine)
{
    if (!engine) return kAudio_ParamError;
    engine->destroying = true;
    try {
        OSStatus result = stopPlayback(*engine, false);
        if (result != noErr) return save(engine, result);
        result = stopRecording(*engine, false);
        if (result != noErr) return save(engine, result);
        engine->midi.accepting.store(false, std::memory_order_release);
        if (engine->midi.client) {
            result = MIDIClientDispose(engine->midi.client);
            if (result != noErr) return save(engine, result);
        }
    } catch (const std::bad_alloc&) { return save(engine, memFullErr); }
    delete engine;
    return noErr;
}
extern "C" OSStatus MXStudioAudioSetTrack(MXStudioAudio* engine, uint32_t index, const MXStudioAudioTrack* track)
{
    return control(engine, [&]() -> OSStatus {
        if (index >= engine->config.trackCount || !validTrack(*engine, track)) return kAudio_ParamError;
        if (!idle(*engine)) return kMXStudioAudioInvalidState;
        if (engine->revision == UINT64_MAX) return kMXStudioAudioLimitExceeded;
        engine->tracks[index].settings = *track;
        if (!index) {
            engine->midi.overrideTone = false; engine->midi.note = 69;
            engine->midi.channel = engine->midi.velocity = 0;
        }
        ++engine->revision;
        return noErr;
    });
}
extern "C" OSStatus MXStudioAudioLoadFile(MXStudioAudio* engine, uint32_t index, const char* path)
{
    return control(engine, [&]() -> OSStatus {
        if (index >= engine->config.trackCount) return kAudio_ParamError;
        if (!idle(*engine)) return kMXStudioAudioInvalidState;
        if (engine->revision == UINT64_MAX) return kMXStudioAudioLimitExceeded;
        auto& track = engine->tracks[index];
        track.loadFailed = true; ++engine->revision;
        std::vector<float> loaded;
        const OSStatus result = readFile(*engine, path, loaded);
        if (result != noErr) return result;
        track.media.swap(loaded); track.loadFailed = false;
        return noErr;
    });
}
extern "C" OSStatus MXStudioAudioClearFile(MXStudioAudio* engine, uint32_t index)
{
    return control(engine, [&]() -> OSStatus {
        if (index >= engine->config.trackCount) return kAudio_ParamError;
        if (!idle(*engine)) return kMXStudioAudioInvalidState;
        if (engine->revision == UINT64_MAX) return kMXStudioAudioLimitExceeded;
        engine->tracks[index].media.clear(); engine->tracks[index].loadFailed = false;
        if (!index) {
            engine->midi.overrideTone = false; engine->midi.note = 69;
            engine->midi.channel = engine->midi.velocity = 0;
        }
        ++engine->revision;
        return noErr;
    });
}
extern "C" OSStatus MXStudioAudioRender(MXStudioAudio* engine, uint64_t frames)
{ return control(engine, [&] { return render(*engine, frames); }); }

extern "C" OSStatus MXStudioAudioGetRenderedPCM(MXStudioAudio* engine, const float** samples, uint64_t* frames)
{
    if (samples) *samples = nullptr;
    if (frames) *frames = 0;
    if (!engine || !samples || !frames) return kAudio_ParamError;
    if (engine->rendered.empty()) return kMXStudioAudioInvalidState;
    *samples = engine->rendered.data(); *frames = engine->rendered.size() / 2;
    return noErr;
}
extern "C" OSStatus MXStudioAudioGetCapturedPCM(MXStudioAudio* engine, const float** samples, uint64_t* frames)
{
    if (samples) *samples = nullptr;
    if (frames) *frames = 0;
    if (!engine || !samples || !frames) return kAudio_ParamError;
    if (engine->recording || engine->captured.empty()) return kMXStudioAudioInvalidState;
    *samples = engine->captured.data(); *frames = engine->captured.size() / 2;
    return noErr;
}
extern "C" OSStatus MXStudioAudioGetSnapshot(MXStudioAudio* engine, MXStudioAudioSnapshot* snapshot)
{
    if (!engine || !snapshot) return kAudio_ParamError;
    // This serialized control-thread query services EOF: request asynchronous
    // playback drain, then dispose only once the public running property is off.
    // A copied-buffer callback alone cannot establish physical playback completion.
    try {
        const OSStatus result = servicePlayback(*engine);
        if (result != noErr) engine->lastStatus = result;
    } catch (const std::bad_alloc&) { engine->lastStatus = memFullErr; }
    *snapshot = {};
    snapshot->sampleRate = engine->config.sampleRate;
    snapshot->trackCount = engine->config.trackCount;
    snapshot->maximumFrames = engine->config.maximumFrames;
    snapshot->configurationRevision = engine->revision;
    snapshot->renderedRevision = engine->renderedRevision;
    snapshot->renderedFrames = engine->rendered.size() / 2;
    snapshot->capturedFrames = engine->captured.size() / 2;
    snapshot->playing = bool(engine->playback); snapshot->recording = bool(engine->recording);
    snapshot->playbackFramesCopied = engine->playback ? engine->playback->copied.load(std::memory_order_acquire) : engine->playbackCopied;
    snapshot->captureFramesCopied = engine->recording ? engine->recording->copied.load(std::memory_order_acquire) : engine->captureCopied;
    snapshot->captureFull = engine->recording ? engine->recording->complete.load(std::memory_order_acquire) : engine->captureFull;
    snapshot->configurationReady = ready(*engine);
    snapshot->renderMatchesConfiguration = currentRender(*engine);
    snapshot->midiReady = engine->midi.ready && !engine->destroying;
    snapshot->midiStatus = engine->midi.status;
    snapshot->midiReceived = engine->midi.received.load(std::memory_order_acquire);
    snapshot->midiDropped = engine->midi.dropped.load(std::memory_order_relaxed);
    for (size_t channel = 0; channel < 2; ++channel) {
        snapshot->renderRMS[channel] = engine->renderMeter.rms[channel];
        snapshot->renderPeak[channel] = engine->renderMeter.peak[channel];
        snapshot->captureRMS[channel] = engine->captureMeter.rms[channel];
        snapshot->capturePeak[channel] = engine->captureMeter.peak[channel];
    }
    if (engine->recording && engine->recording->error.load(std::memory_order_relaxed) != noErr)
        engine->lastStatus = engine->recording->error.load(std::memory_order_relaxed);
    snapshot->lastStatus = engine->lastStatus;
    return noErr;
}

extern "C" OSStatus MXStudioAudioExportWAV(MXStudioAudio* engine, const char* path)
{
    return control(engine, [&]() -> OSStatus {
        if (!idle(*engine) || !currentRender(*engine)) return kMXStudioAudioInvalidState;
        return exportFile(*engine, path, engine->rendered);
    });
}
extern "C" OSStatus MXStudioAudioExportCaptureWAV(MXStudioAudio* engine, const char* path)
{
    return control(engine, [&]() -> OSStatus {
        if (!idle(*engine)) return kMXStudioAudioInvalidState;
        return exportFile(*engine, path, engine->captured);
    });
}
extern "C" OSStatus MXStudioAudioStartPlayback(MXStudioAudio* engine)
{ return control(engine, [&] { return startPlayback(*engine); }); }
extern "C" OSStatus MXStudioAudioStopPlayback(MXStudioAudio* engine)
{ return control(engine, [&] { return stopPlayback(*engine, true); }); }
extern "C" OSStatus MXStudioAudioStartRecording(MXStudioAudio* engine)
{ return control(engine, [&] { return startRecording(*engine); }); }
extern "C" OSStatus MXStudioAudioStopRecording(MXStudioAudio* engine)
{ return control(engine, [&] { return stopRecording(*engine, true); }); }
extern "C" OSStatus MXStudioAudioUseCapture(MXStudioAudio* engine, uint32_t index)
{
    return control(engine, [&]() -> OSStatus {
        if (index >= engine->config.trackCount) return kAudio_ParamError;
        if (!idle(*engine) || engine->captured.empty()) return kMXStudioAudioInvalidState;
        if (engine->revision == UINT64_MAX) return kMXStudioAudioLimitExceeded;
        std::vector<float> copy = engine->captured;
        engine->tracks[index].media.swap(copy); engine->tracks[index].loadFailed = false;
        ++engine->revision;
        return noErr;
    });
}
extern "C" OSStatus MXStudioAudioInjectMIDI(MXStudioAudio* engine, uint8_t status, uint8_t data1, uint8_t data2)
{
    return control(engine, [&]() -> OSStatus {
        if (!noteMessage({status, data1, data2})) return kAudio_ParamError;
        if (engine->destroying || !engine->midi.ready) return kMXStudioAudioInvalidState;
        MIDIPacketList packets{};
        MIDIPacket* packet = MIDIPacketListInit(&packets);
        const Byte bytes[] = {status, data1, data2};
        if (!MIDIPacketListAdd(&packets, sizeof(packets), packet, 0, sizeof(bytes), bytes)) return kAudio_ParamError;
        engine->midi.status = MIDISend(engine->midi.output, engine->midi.destination, &packets);
        return engine->midi.status;
    });
}
extern "C" OSStatus MXStudioAudioProcessMIDI(MXStudioAudio* engine)
{
    if (!engine) return kAudio_ParamError;
    if (engine->destroying || !engine->midi.ready) return save(engine, kMXStudioAudioInvalidState);
    auto& state = engine->midi;
    uint32_t tail = state.tail.load(std::memory_order_relaxed);
    const uint32_t end = state.head.load(std::memory_order_acquire);
    if (tail == end) return noErr; // polling an empty inbox does not erase a prior error
    if (engine->revision == UINT64_MAX) return save(engine, kMXStudioAudioLimitExceeded);
    // This is control state for the next offline render. The public AU MIDI
    // selector performs synthesis/format validation when that render is prepared.
    for (; tail != end; ++tail) {
        const auto message = state.messages[tail % MIDIQueueSize];
        if ((message.status & 0xf0) == 0x90 && message.data2) {
            state.overrideTone = true; state.channel = message.status & 0xf;
            state.note = message.data1; state.velocity = message.data2;
        } else if (state.channel == (message.status & 0xf) && state.note == message.data1) {
            state.overrideTone = true; state.channel = message.status & 0xf;
            state.note = message.data1; state.velocity = 0;
        }
    }
    state.tail.store(tail, std::memory_order_release);
    ++engine->revision;
    return save(engine, noErr);
}
