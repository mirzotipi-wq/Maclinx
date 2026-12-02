/*
 This file is part of Darling.

 Copyright (C) 2026 Darling Developers

 Darling is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 Darling is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with Darling.  If not, see <http://www.gnu.org/licenses/>.
*/

#import "AVAssetReaderPrivate.h"
#import <AVFoundation/AVAssetTrack.h>
#import <AVFoundation/AVAudioSettings.h>
#import <AVFAudio/AVAudioFormat.h>
#import <AudioToolbox/AudioConverter.h>
#import <VideoToolbox/VideoToolbox.h>
#import <CoreVideo/CoreVideo.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

@interface AVAssetReaderOutput (Reader)
- (AVAssetReader *)_reader;
@end

static void decoded(void *refCon, void *sourceFrameRefCon, OSStatus status, VTDecodeInfoFlags flags,
                    CVImageBufferRef image, CMTime pts, CMTime duration);
static OSStatus audioInput(AudioConverterRef converter, UInt32 *packets, AudioBufferList *data,
                           AudioStreamPacketDescription **descriptions, void *context);

// The instance variables live in this object, reached through the one instance variable the class has on
// macOS: the 32-bit Objective-C ABI does not allow them in the @implementation, and an application's
// subclass expects the instance size of macOS.
@interface _AVAssetReaderTrackOutputState : NSObject {
@public
	AVAssetTrack *_track;
	NSDictionary *_settings;
	pthread_mutex_t _lock; // protects _ready
	NSMutableArray *_ready; // sample buffers waiting for the client
	CFTypeRef _description;
	VTDecompressionSessionRef _session;
	AudioConverterRef _audioConverter;
	CMAudioFormatDescriptionRef _audioDescription;
	AudioStreamBasicDescription _audioSource, _audioOutput;
	AVPEPacket _audioPacket;
	size_t _audioOffset;
	AudioStreamPacketDescription _audioPacketDescription;
	BOOL _audioInputEnded;
	CMTime _audioStart;
	int64_t _audioFrames;
	BOOL _lockInitialized;
	BOOL _ended;
	BOOL _reportedEnd;
	CMTimeRange _used; // the part of the file that is used, in the output's times (invalid: all of it)
}
@end
@implementation _AVAssetReaderTrackOutputState
@end

#define STATE(self_) ((_AVAssetReaderTrackOutputState *)(self_)->_trackOutputInternal)

@implementation AVAssetReaderTrackOutput

+ (instancetype)assetReaderTrackOutputWithTrack:(AVAssetTrack *)track outputSettings:(NSDictionary<NSString *, id> *)outputSettings
{
	return [[[self alloc] initWithTrack:track outputSettings:outputSettings] autorelease];
}

- (instancetype)initWithTrack:(AVAssetTrack *)track outputSettings:(NSDictionary<NSString *, id> *)outputSettings
{
	self = [super init];
	if (self == nil)
		return nil;
	_trackOutputInternal = [[_AVAssetReaderTrackOutputState alloc] init];
	if (_trackOutputInternal == nil) {
		[self release];
		return nil;
	}
	if (pthread_mutex_init(&STATE(self)->_lock, NULL) != 0) {
		[self release];
		return nil;
	}
	STATE(self)->_lockInitialized = YES;
	STATE(self)->_track = [track retain];
	STATE(self)->_settings = [outputSettings copy];
	STATE(self)->_ready = [[NSMutableArray alloc] init];
	return self;
}

- (void)dealloc
{
	if (_trackOutputInternal == nil) {
		[super dealloc];
		return;
	}
	if (STATE(self)->_audioConverter != NULL)
		AudioConverterDispose(STATE(self)->_audioConverter);
	if (STATE(self)->_audioDescription != NULL)
		CFRelease(STATE(self)->_audioDescription);
	free(STATE(self)->_audioPacket.data);
	if (STATE(self)->_session != NULL) {
		VTDecompressionSessionInvalidate(STATE(self)->_session);
		CFRelease(STATE(self)->_session);
	}
	if (STATE(self)->_description != NULL)
		CFRelease(STATE(self)->_description);
	[STATE(self)->_track release];
	[STATE(self)->_settings release];
	[STATE(self)->_ready release];
	if (STATE(self)->_lockInitialized)
		pthread_mutex_destroy(&STATE(self)->_lock);
	[_trackOutputInternal release];
	[super dealloc];
}

- (AVAssetTrack *)track { return STATE(self)->_track; }
- (NSDictionary *)outputSettings { return STATE(self)->_settings; }
- (AVMediaType)mediaType { return [STATE(self)->_track mediaType]; }
- (CMPersistentTrackID)_trackID { return [STATE(self)->_track trackID]; }

- (BOOL)_decodes
{
	return STATE(self)->_settings != nil && [[STATE(self)->_track mediaType] isEqualToString:AVMediaTypeVideo];
}

- (OSStatus)_createSession
{
	NSNumber *format = STATE(self)->_settings[(id)kCVPixelBufferPixelFormatTypeKey] ?: @(kCVPixelFormatType_32BGRA);
	NSDictionary *attributes = @{ (id)kCVPixelBufferPixelFormatTypeKey: format };
	VTDecompressionOutputCallbackRecord record = { decoded, self };
	return VTDecompressionSessionCreate(kCFAllocatorDefault, (CMVideoFormatDescriptionRef)STATE(self)->_description, NULL,
		(CFDictionaryRef)attributes, &record, &STATE(self)->_session);
}

// Settings describe the requested representation; AVAudioFormat owns their
// default interpretation, and AudioConverter owns all sample conversion.
- (BOOL)_prepareAudio
{
	const AudioStreamBasicDescription *source = CMAudioFormatDescriptionGetStreamBasicDescription(
		(CMAudioFormatDescriptionRef)STATE(self)->_description);
	if (source == NULL || !isfinite(source->mSampleRate) || source->mSampleRate <= 0 ||
	    source->mChannelsPerFrame == 0 || source->mChannelsPerFrame > 32 ||
	    (source->mFormatID == kAudioFormatLinearPCM && (source->mFormatFlags & kAudioFormatFlagIsNonInterleaved))) {
		[[self _reader] _failWithMessage:@"The audio source format is not supported"];
		return NO;
	}
	NSDictionary *settings = STATE(self)->_settings;
	NSSet *keys = [NSSet setWithObjects:AVFormatIDKey, AVSampleRateKey, AVNumberOfChannelsKey,
		AVLinearPCMBitDepthKey, AVLinearPCMIsFloatKey, AVLinearPCMIsBigEndianKey,
		AVLinearPCMIsNonInterleaved, nil];
	if (![settings isKindOfClass:[NSDictionary class]]) {
		[[self _reader] _failWithMessage:@"Audio output settings must be a dictionary"];
		return NO;
	}
	for (id key in settings) {
		id value = [settings objectForKey:key];
		if (![keys containsObject:key] || ![value isKindOfClass:[NSNumber class]] || !isfinite([value doubleValue])) {
			[[self _reader] _failWithMessage:@"An audio output setting is unsupported or not a finite number"];
			return NO;
		}
	}
	id formatID = settings[AVFormatIDKey];
	if (formatID && [formatID doubleValue] != kAudioFormatLinearPCM) {
		[[self _reader] _failWithMessage:@"Audio track output requires linear PCM settings"];
		return NO;
	}
	if ([settings[AVLinearPCMIsNonInterleaved] boolValue]) {
		[[self _reader] _failWithMessage:@"Noninterleaved audio track output is not supported"];
		return NO;
	}
	NSMutableDictionary *resolved = [[settings mutableCopy] autorelease];
	if (resolved[AVSampleRateKey] == nil)
		resolved[AVSampleRateKey] = @(source->mSampleRate);
	if (resolved[AVNumberOfChannelsKey] == nil)
		resolved[AVNumberOfChannelsKey] = @(source->mChannelsPerFrame);
	double rate = [resolved[AVSampleRateKey] doubleValue];
	double channels = [resolved[AVNumberOfChannelsKey] doubleValue];
	id depthValue = resolved[AVLinearPCMBitDepthKey];
	double depth = [depthValue doubleValue];
	if (rate <= 0 || rate > INT32_MAX || floor(rate) != rate || channels < 1 || channels > 32 ||
	    floor(channels) != channels || (depthValue && depth != 8 && depth != 16 && depth != 24 && depth != 32 && depth != 64)) {
		[[self _reader] _failWithMessage:@"The requested PCM rate, channel count, or bit depth is not supported"];
		return NO;
	}
	AVAudioFormat *format = [[AVAudioFormat alloc] initWithSettings:resolved];
	if (format == nil) {
		[[self _reader] _failWithMessage:@"The requested audio settings do not describe a PCM format"];
		return NO;
	}
	STATE(self)->_audioSource = *source;
	STATE(self)->_audioOutput = *[format streamDescription];
	[format release];
	AudioStreamBasicDescription *output = &STATE(self)->_audioOutput;
	BOOL isFloat = (output->mFormatFlags & kAudioFormatFlagIsFloat) != 0;
	if (output->mFormatID != kAudioFormatLinearPCM || output->mBytesPerFrame == 0 ||
	    (isFloat ? (output->mBitsPerChannel != 32 && output->mBitsPerChannel != 64) : output->mBitsPerChannel == 64)) {
		[[self _reader] _failWithMessage:@"The requested PCM representation is not supported"];
		return NO;
	}
	OSStatus status = AudioConverterNew(source, output, &STATE(self)->_audioConverter);
	if (status == noErr && source->mFormatID != kAudioFormatLinearPCM) {
		size_t cookieSize = 0;
		const void *cookie = CMAudioFormatDescriptionGetMagicCookie(
			(CMAudioFormatDescriptionRef)STATE(self)->_description, &cookieSize);
		if (cookieSize > UINT32_MAX || (cookieSize && cookie == NULL))
			status = kAudioConverterErr_BadPropertySizeError;
		else if (cookieSize)
			status = AudioConverterSetProperty(STATE(self)->_audioConverter,
				kAudioConverterDecompressionMagicCookie, (UInt32)cookieSize, cookie);
	}
	if (status == noErr)
		status = CMAudioFormatDescriptionCreate(kCFAllocatorDefault, output, 0, NULL, 0, NULL,
			NULL, &STATE(self)->_audioDescription);
	if (status != noErr) {
		[[self _reader] _failWithMessage:[NSString stringWithFormat:@"Audio conversion could not be configured (OSStatus %d)", (int)status]];
		return NO;
	}
	return YES;
}

- (OSStatus)_provideAudioPackets:(UInt32 *)packets data:(AudioBufferList *)data
                    descriptions:(AudioStreamPacketDescription **)descriptions
{
	UInt32 requested = *packets;
	*packets = 0;
	data->mNumberBuffers = 1;
	data->mBuffers[0] = (AudioBuffer){ STATE(self)->_audioSource.mChannelsPerFrame, 0, NULL };
	if (descriptions)
		*descriptions = NULL;
	if (requested == 0 || STATE(self)->_audioInputEnded)
		return noErr;
	if ([[self _reader] status] != AVAssetReaderStatusReading)
		return kAudioConverterErr_UnspecifiedError;
	AVPEPacket *packet = &STATE(self)->_audioPacket;
	if (STATE(self)->_audioOffset == packet->size) {
		// The converter has called us again, so the previous input is no longer borrowed.
		free(packet->data);
		memset(packet, 0, sizeof(*packet));
		STATE(self)->_audioOffset = 0;
		int result = [[self _reader] _readPacket:packet forOutput:self];
		if (result < 0)
			return kAudioConverterErr_UnspecifiedError;
		if (result == 0) {
			STATE(self)->_audioInputEnded = YES;
			return noErr;
		}
		if (packet->data == NULL || packet->size == 0 || packet->size > UINT32_MAX || packet->timeScale <= 0)
			return kAudioConverterErr_InvalidInputSize;
		if (!CMTIME_IS_VALID(STATE(self)->_audioStart))
			STATE(self)->_audioStart = CMTimeAdd(CMTimeMake(packet->pts, packet->timeScale),
				[[self _reader] _timeShiftForOutput:self]);
	}
	size_t bytes = packet->size - STATE(self)->_audioOffset;
	BOOL pcm = STATE(self)->_audioSource.mFormatID == kAudioFormatLinearPCM;
	if (pcm) {
		UInt32 stride = STATE(self)->_audioSource.mBytesPerFrame;
		if (stride == 0 || bytes % stride != 0)
			return kAudioConverterErr_InvalidInputSize;
		*packets = (UInt32)(bytes / stride);
		if (*packets > requested)
			*packets = requested;
		bytes = (size_t)*packets * stride;
	} else {
		*packets = 1;
		STATE(self)->_audioPacketDescription = (AudioStreamPacketDescription){ 0, 0, (UInt32)bytes };
		if (descriptions)
			*descriptions = &STATE(self)->_audioPacketDescription;
	}
	data->mBuffers[0].mData = packet->data + STATE(self)->_audioOffset;
	data->mBuffers[0].mDataByteSize = (UInt32)bytes;
	STATE(self)->_audioOffset += bytes;
	return noErr;
}

- (CMSampleBufferRef)_copyNextAudioSampleBuffer
{
	if (STATE(self)->_audioConverter == NULL && ![self _prepareAudio])
		return NULL;
	const UInt32 capacity = 4096;
	const UInt32 stride = STATE(self)->_audioOutput.mBytesPerFrame;
	const UInt32 bytes = capacity * stride; // At most 32 channels of 64-bit PCM.
	const int32_t rate = (int32_t)STATE(self)->_audioOutput.mSampleRate;
	for (;;) {
		void *storage = malloc(bytes);
		if (storage == NULL) {
			[[self _reader] _failWithMessage:@"A PCM sample buffer could not be allocated"];
			return NULL;
		}
		AudioBufferList output = { 1, { { STATE(self)->_audioOutput.mChannelsPerFrame, bytes, storage } } };
		UInt32 frames = capacity;
		OSStatus status = AudioConverterFillComplexBuffer(STATE(self)->_audioConverter, audioInput,
			self, &frames, &output, NULL);
		if ([[self _reader] status] != AVAssetReaderStatusReading) {
			free(storage);
			return NULL;
		}
		if (status != noErr || frames > capacity || output.mNumberBuffers != 1 ||
		    output.mBuffers[0].mNumberChannels != STATE(self)->_audioOutput.mChannelsPerFrame ||
		    output.mBuffers[0].mData != storage || output.mBuffers[0].mDataByteSize != frames * stride) {
			free(storage);
			[[self _reader] _failWithMessage:[NSString stringWithFormat:@"Audio conversion failed or returned invalid PCM geometry (OSStatus %d)", (int)status]];
			return NULL;
		}
		if (frames == 0) {
			free(storage);
			if (!STATE(self)->_audioInputEnded) {
				[[self _reader] _failWithMessage:@"Audio conversion stopped without reaching the end of input"];
				return NULL;
			}
			STATE(self)->_ended = YES;
			STATE(self)->_reportedEnd = YES;
			[[self _reader] _outputDidFinish:self];
			return NULL;
		}
		if (!CMTIME_IS_NUMERIC(STATE(self)->_audioStart) || STATE(self)->_audioFrames > INT64_MAX - frames) {
			free(storage);
			[[self _reader] _failWithMessage:@"The PCM sample timeline is not representable"];
			return NULL;
		}
		// This path currently covers continuous packet streams. Gap reconstruction
		// and codec-specific priming/edit metadata are not implemented here.
		CMTime pts = CMTimeAdd(STATE(self)->_audioStart, CMTimeMake(STATE(self)->_audioFrames, rate));
		if (!CMTIME_IS_NUMERIC(pts)) {
			free(storage);
			[[self _reader] _failWithMessage:@"The PCM presentation timestamp is not representable"];
			return NULL;
		}
		STATE(self)->_audioFrames += frames;
		UInt32 first = 0, limit = frames;
		CMTimeRange ranges[2] = { [[self _reader] _sourceRangeForOutput:self], [[self _reader] timeRange] };
		ranges[0].start = CMTimeAdd(ranges[0].start, [[self _reader] _timeShiftForOutput:self]);
		for (unsigned i = 0; i < 2; ++i) {
			BOOL finiteEnd = CMTIME_IS_NUMERIC(ranges[i].duration);
			if (!CMTIME_IS_NUMERIC(ranges[i].start) || (!finiteEnd && !CMTIME_IS_POSITIVE_INFINITY(ranges[i].duration)))
				continue;
			CMTime begin = CMTimeConvertScale(CMTimeSubtract(ranges[i].start, pts), rate,
				kCMTimeRoundingMethod_RoundTowardPositiveInfinity);
			CMTime end = finiteEnd ? CMTimeConvertScale(CMTimeSubtract(CMTimeRangeGetEnd(ranges[i]), pts), rate,
				kCMTimeRoundingMethod_RoundTowardPositiveInfinity) : kCMTimePositiveInfinity;
			if (!CMTIME_IS_NUMERIC(begin) || (finiteEnd && !CMTIME_IS_NUMERIC(end))) {
				free(storage);
				[[self _reader] _failWithMessage:@"The requested PCM time range is not representable"];
				return NULL;
			}
			if (begin.value > first)
				first = begin.value >= frames ? frames : (UInt32)begin.value;
			if (finiteEnd && end.value < limit)
				limit = end.value <= 0 ? 0 : (UInt32)end.value;
		}
		if (first >= limit) {
			free(storage);
			continue;
		}
		CMBlockBufferRef block = NULL;
		size_t size = (size_t)(limit - first) * stride;
		status = CMBlockBufferCreateWithMemoryBlock(kCFAllocatorDefault, storage, bytes, kCFAllocatorMalloc,
			NULL, (size_t)first * stride, size, 0, &block);
		if (status != noErr) {
			free(storage);
			[[self _reader] _failWithMessage:@"A PCM data buffer could not be created"];
			return NULL;
		}
		CMSampleTimingInfo timing = { CMTimeMake(1, rate), CMTimeAdd(pts, CMTimeMake(first, rate)), kCMTimeInvalid };
		if (!CMTIME_IS_NUMERIC(timing.presentationTimeStamp)) {
			CFRelease(block);
			[[self _reader] _failWithMessage:@"The trimmed PCM presentation timestamp is not representable"];
			return NULL;
		}
		size_t sampleSize = stride;
		CMSampleBufferRef sample = NULL;
		status = CMSampleBufferCreateReady(kCFAllocatorDefault, block, STATE(self)->_audioDescription,
			limit - first, 1, &timing, 1, &sampleSize, &sample);
		CFRelease(block);
		if (status != noErr)
			[[self _reader] _failWithMessage:@"A PCM sample buffer could not be created"];
		return sample;
	}
}

- (CMSampleBufferRef)copyNextSampleBuffer
{
	AVAssetReader *reader = [self _reader];
	if (reader == nil || [reader status] != AVAssetReaderStatusReading)
		return NULL;
	for (;;) {
		pthread_mutex_lock(&STATE(self)->_lock);
		CMSampleBufferRef ready = [STATE(self)->_ready count] > 0 ? (CMSampleBufferRef)CFRetain([STATE(self)->_ready objectAtIndex:0]) : NULL;
		if (ready != NULL)
			[STATE(self)->_ready removeObjectAtIndex:0];
		pthread_mutex_unlock(&STATE(self)->_lock);
		if (ready != NULL)
			return ready;
		if (STATE(self)->_ended && !STATE(self)->_reportedEnd) {
			STATE(self)->_reportedEnd = YES;
			[reader _outputDidFinish:self];
		}
		if (STATE(self)->_ended || reader == nil)
			return NULL;
		if (STATE(self)->_description == NULL) {
			STATE(self)->_description = [reader _copyFormatDescriptionForOutput:self];
			if (STATE(self)->_description == NULL) {
				[reader _failWithMessage:@"The track has no format that can be read"];
				return NULL;
			}
		}
		if (STATE(self)->_settings != nil && [[STATE(self)->_track mediaType] isEqualToString:AVMediaTypeAudio])
			return [self _copyNextAudioSampleBuffer];
		AVPEPacket packet;
		int result = [reader _readPacket:&packet forOutput:self];
		if (result < 0)
			return NULL;
		if (result == 0) {
			STATE(self)->_ended = YES;
			if (STATE(self)->_session != NULL)
				VTDecompressionSessionFinishDelayedFrames(STATE(self)->_session);
			continue;
		}
		[self _handle:&packet];
	}
}

- (void)_handle:(AVPEPacket *)packet
{
	AVAssetReader *reader = [self _reader];
	CMTime shift = [reader _timeShiftForOutput:self];
	CMTimeRange source = [reader _sourceRangeForOutput:self];
	CMTime pts = CMTimeMake(packet->pts, packet->timeScale);
	// Samples outside the part of the file that is used are still decoded (they are references) but not delivered.
	STATE(self)->_used = source;
	STATE(self)->_used.start = CMTimeAdd(source.start, shift);
	CMSampleTimingInfo timing = {
		packet->duration > 0 ? CMTimeMake(packet->duration, packet->timeScale) : kCMTimeInvalid,
		CMTimeAdd(pts, shift),
		CMTimeAdd(CMTimeMake(packet->dts, packet->timeScale), shift),
	};
	CMBlockBufferRef block = NULL;
	size_t size = packet->size;
	if (CMBlockBufferCreateWithMemoryBlock(kCFAllocatorDefault, packet->data, size, kCFAllocatorMalloc, NULL, 0, size, 0, &block) != noErr) {
		free(packet->data);
		[[self _reader] _failWithMessage:@"A sample could not be allocated"];
		return;
	}
	CMSampleBufferRef sample = NULL;
	OSStatus status = CMSampleBufferCreate(kCFAllocatorDefault, block, true, NULL, NULL, STATE(self)->_description, 1, 1, &timing, 1, &size, &sample);
	CFRelease(block);
	if (status != noErr) {
		[[self _reader] _failWithMessage:@"A sample could not be created"];
		return;
	}
	if ([self _decodes]) {
		if (STATE(self)->_session == NULL && [self _createSession] != noErr) {
			CFRelease(sample);
			[[self _reader] _failWithMessage:@"The video decoder could not be created"];
			return;
		}
		VTDecompressionSessionDecodeFrame(STATE(self)->_session, sample, 0, NULL, NULL);
		CFRelease(sample);
		return;
	}
	if (!packet->keyFrame) {
		CFArrayRef attachments = CMSampleBufferGetSampleAttachmentsArray(sample, true);
		if (attachments != NULL && CFArrayGetCount(attachments) > 0)
			CFDictionarySetValue((CFMutableDictionaryRef)CFArrayGetValueAtIndex(attachments, 0), kCMSampleAttachmentKey_NotSync, kCFBooleanTrue);
	}
	[self _enqueue:sample];
	CFRelease(sample);
}

- (void)_enqueue:(CMSampleBufferRef)sample
{
	CMTimeRange range = [[self _reader] timeRange];
	CMTime pts = CMSampleBufferGetPresentationTimeStamp(sample);
	if (CMTIME_IS_VALID(STATE(self)->_used.start) && CMTIME_IS_VALID(STATE(self)->_used.duration) &&
	    (CMTimeCompare(pts, STATE(self)->_used.start) < 0 || CMTimeCompare(pts, CMTimeRangeGetEnd(STATE(self)->_used)) >= 0))
		return;
	if ((CMTIME_IS_VALID(range.start) && CMTIME_IS_VALID(range.duration)) && (CMTimeCompare(pts, range.start) < 0 || CMTimeCompare(pts, CMTimeRangeGetEnd(range)) >= 0))
		return;
	pthread_mutex_lock(&STATE(self)->_lock);
	[STATE(self)->_ready addObject:(id)sample];
	pthread_mutex_unlock(&STATE(self)->_lock);
}

// A decoded frame, in presentation order.
- (void)_decoded:(CVImageBufferRef)image pts:(CMTime)pts duration:(CMTime)duration
{
	CMVideoFormatDescriptionRef description = NULL;
	if (CMVideoFormatDescriptionCreateForImageBuffer(kCFAllocatorDefault, image, &description) != noErr)
		return;
	CMSampleTimingInfo timing = { duration, pts, kCMTimeInvalid };
	CMSampleBufferRef sample = NULL;
	if (CMSampleBufferCreateReadyWithImageBuffer(kCFAllocatorDefault, image, description, &timing, &sample) == noErr) {
		[self _enqueue:sample];
		CFRelease(sample);
	}
	CFRelease(description);
}

static void decoded(void *refCon, void *sourceFrameRefCon, OSStatus status, VTDecodeInfoFlags flags,
                    CVImageBufferRef image, CMTime pts, CMTime duration)
{
	(void)sourceFrameRefCon;
	(void)flags;
	if (status == noErr && image != NULL)
		[(AVAssetReaderTrackOutput *)refCon _decoded:image pts:pts duration:duration];
}

static OSStatus audioInput(AudioConverterRef converter, UInt32 *packets, AudioBufferList *data,
                           AudioStreamPacketDescription **descriptions, void *context)
{
	(void)converter;
	return [(AVAssetReaderTrackOutput *)context _provideAudioPackets:packets data:data descriptions:descriptions];
}

@end
