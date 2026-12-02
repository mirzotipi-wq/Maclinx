/* SPDX-License-Identifier: GPL-3.0-or-later. Original application-local workload. */
#ifndef MACLINX_STUDIO_AUDIO_H
#define MACLINX_STUDIO_AUDIO_H
#include <CoreAudio/CoreAudioTypes.h>
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum {
    MXStudioAudioMaximumTracks = 8,
    MXStudioAudioMaximumFrames = 1048576,
    MXStudioAudioRenderSliceFrames = 256,
    MXStudioAudioMaximumFileBytes = 64 * 1024 * 1024,
    kMXStudioAudioInvalidState = -77001,
    kMXStudioAudioLimitExceeded = -77002,
    kMXStudioAudioInvalidMedia = -77003
};
typedef struct MXStudioAudio MXStudioAudio;
typedef struct MXStudioAudioConfig {
    double sampleRate; /* Integral 8000..192000 Hz. */
    uint32_t trackCount; /* 1..8. */
    uint64_t maximumFrames; /* 1..1048576. */
} MXStudioAudioConfig;
typedef struct MXStudioAudioTrack {
    double frequency, gain, pan; /* Frequency1..20000 and below Nyquist; gain0..2, pan-1..1; all finite. */
    bool mute;
} MXStudioAudioTrack;
typedef struct MXStudioAudioSnapshot {
    double sampleRate;
    uint32_t trackCount;
    uint64_t maximumFrames, configurationRevision, renderedRevision;
    uint64_t renderedFrames, capturedFrames;
    uint64_t playbackFramesCopied, captureFramesCopied;
    uint64_t midiReceived, midiDropped;
    double renderRMS[2], renderPeak[2], captureRMS[2], capturePeak[2];
    bool playing, recording, captureFull, configurationReady, renderMatchesConfiguration, midiReady;
    OSStatus lastStatus, midiStatus;
} MXStudioAudioSnapshot;

/* Serialize all control calls. No model/AppKit pointers retained. Configuration,
 * loading and rendering require stopped playback/recording. Invalid mutations
 * preserve prior valid data. Failed LoadFile blocks new rendering until a
 * successful load or explicit ClearFile: no missing-file tone fallback. */
OSStatus MXStudioAudioCreate(const MXStudioAudioConfig *config, MXStudioAudio **out);
/* On teardown failure, retain the object for stop/destroy retry. Success invalidates it. */
OSStatus MXStudioAudioDestroy(MXStudioAudio *engine);
OSStatus MXStudioAudioSetTrack(MXStudioAudio *engine, uint32_t index, const MXStudioAudioTrack *track);
OSStatus MXStudioAudioLoadFile(MXStudioAudio *engine, uint32_t index, const char *path);
OSStatus MXStudioAudioClearFile(MXStudioAudio *engine, uint32_t index);
/* Offline render ahead through public AudioUnit APIs; success atomically replaces
 * prior render. Gain/pan applied once by StudioMix, using constant-power pan.
 * Summed amplitudes may exceed2; no limiter or normalization is implied. */
OSStatus MXStudioAudioRender(MXStudioAudio *engine, uint64_t frames);
/* Borrowed interleaved stereo float bytes until next mutation/destruction. Only
 * read/copy during serialized control work. Capture is unavailable until stopped
 * and callbacks drained. Queries do not erase lastStatus. Check render revision. */
OSStatus MXStudioAudioGetRenderedPCM(MXStudioAudio *engine, const float **samples, uint64_t *frames);
OSStatus MXStudioAudioGetCapturedPCM(MXStudioAudio *engine, const float **samples, uint64_t *frames);
/* Poll during playback. This control-thread call requests EOF drain and retires
 * a stopped queue; callback-copy counts alone never establish playback completion.
 * Playing/recording also remain true for a retained queue requiring stop retry. */
OSStatus MXStudioAudioGetSnapshot(MXStudioAudio *engine, MXStudioAudioSnapshot *snapshot);
/* Public AudioToolbox/ExtAudioFile exports. Replace destination only on success. */
OSStatus MXStudioAudioExportWAV(MXStudioAudio *engine, const char *path);
OSStatus MXStudioAudioExportCaptureWAV(MXStudioAudio *engine, const char *path);
/* Render-ahead playback. Callbacks copy preallocated bytes and requeue.
 * playbackFramesCopied includes initial control-thread queue priming (up to
 * 3072 frames). It is NOT heard/played frames or hardware latency evidence.
 * Stop drains callbacks and resets cursor. Playback and recording are exclusive. */
OSStatus MXStudioAudioStartPlayback(MXStudioAudio *engine);
OSStatus MXStudioAudioStopPlayback(MXStudioAudio *engine);
/* Bounded preallocated capture; captureFull still requires StopRecording.
 * Stop validates/publishes frozen data after drain, preserving old capture on
 * failure. No GUI/timer reads the live capture storage. */
OSStatus MXStudioAudioStartRecording(MXStudioAudio *engine);
OSStatus MXStudioAudioStopRecording(MXStudioAudio *engine);
/* Transient session media; export capture and persist/reload its path to save it. */
OSStatus MXStudioAudioUseCapture(MXStudioAudio *engine, uint32_t index);
/* Process-local virtual CoreMIDI input. Bounded callback queue for explicit
 * three-byte note-on/off messages. ProcessMIDI sets track0's monophonic note
 * state for NEXT render through the original public AU MIDI selector; file media
 * ignores this tone state. SetTrack/ClearFile reset it. No live playback rerender,
 * running status, SysEx, timestamp scheduling or physical MIDI discovery. */
OSStatus MXStudioAudioInjectMIDI(MXStudioAudio *engine, uint8_t status, uint8_t data1, uint8_t data2);
OSStatus MXStudioAudioProcessMIDI(MXStudioAudio *engine);
#ifdef __cplusplus
}
#endif
#endif
