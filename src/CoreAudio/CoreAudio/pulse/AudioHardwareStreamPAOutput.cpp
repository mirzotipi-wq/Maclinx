/*
This file is part of Darling.

Copyright (C) 2020 Lubos Dolezel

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

#include "AudioHardwareStreamPAOutput.h"
#include "AudioHardwareImplPA.h"
#include <cstring>
#include <algorithm>
#include <limits>
#include <mach/mach_time.h>
#include "CoreAudio/HostTime.h"

// Real HALs call an output IOProc with the same frame count on every IO cycle
// (kAudioDevicePropertyBufferFrameSize), so PulseAudio's write requests are served in whole blocks.

// The total latency requested from PulseAudio, in blocks. Stopping a device discards what is
// queued, so this is kept small. The server may grant more if its sink can't go this low.
static const unsigned kTargetBlocks = 3;

AudioHardwareStreamPAOutput::AudioHardwareStreamPAOutput(AudioHardwareImplPA* hw, AudioDeviceIOProc callback, void* clientData)
: AudioHardwareStreamPA(hw, callback, clientData)
{
	initialize();
}

uint32_t AudioHardwareStreamPAOutput::queuedFrames(uint32_t blockFrames)
{
	return (kTargetBlocks - 1) * blockFrames;
}

uint64_t AudioHardwareStreamPAOutput::outputLatencyNs(size_t writable)
{
	pa_usec_t usec = 0;
	int negative = 0;
	if (pa_stream_get_latency(m_stream, &usec, &negative) == 0)
		return negative ? 0 : uint64_t(usec) * 1000;

	// No timing info yet: at least account for what is queued in the PulseAudio buffer.
	const pa_buffer_attr* attr = pa_stream_get_buffer_attr(m_stream);
	const pa_sample_spec* spec = pa_stream_get_sample_spec(m_stream);
	if (!attr || !spec || attr->tlength <= writable)
		return 0;
	return uint64_t(pa_bytes_to_usec(attr->tlength - writable, spec)) * 1000;
}

bool AudioHardwareStreamPAOutput::renderBlock()
{
	if (!m_running || !m_stream || !m_blockBytes)
		return false;

	const size_t writable = pa_stream_writable_size(m_stream);
	if (writable == size_t(-1) || writable < m_blockBytes)
		return false;

	AudioBufferList bufferList = {};
	AudioBufferList* abl = &bufferList;
	// The validated PulseAudio layout is interleaved.
	abl->mNumberBuffers = 1;
	abl->mBuffers[0].mNumberChannels = m_hw->asbd().mChannelsPerFrame;

	size_t rqsize = m_blockBytes;
	if (pa_stream_begin_write(m_stream, &abl->mBuffers[0].mData, &rqsize) != 0)
		return false;
	if (!abl->mBuffers[0].mData || rqsize < m_blockBytes)
	{
		pa_stream_cancel_write(m_stream);
		return false;
	}
	abl->mBuffers[0].mDataByteSize = m_blockBytes;
	void* const writeData = abl->mBuffers[0].mData;

	const uint64_t latencyNs = outputLatencyNs(writable);
	const double rate = m_hw->asbd().mSampleRate;
	const double latencyFrames = rate > 0 ? double(latencyNs) * rate / 1e9 : 0;
	static_cast<AudioHardwareImplPA*>(m_hw)->setMeasuredOutputLatency(uint32_t(latencyFrames));
	const uint64_t nowHost = mach_absolute_time();

	AudioTimeStamp now = {};
	now.mHostTime = nowHost;
	// The position being played now: the block about to be rendered starts latencyFrames after it.
	now.mSampleTime = std::max(0.0, double(m_frames) - latencyFrames);
	now.mRateScalar = 1.0;
	now.mFlags = kAudioTimeStampHostTimeValid | kAudioTimeStampSampleTimeValid | kAudioTimeStampRateScalarValid;

	AudioTimeStamp output = now;
	output.mHostTime = nowHost + AudioConvertNanosToHostTime(latencyNs);
	output.mSampleTime = double(m_frames);

	// AudioDeviceIOProc receives zeroed output storage. Its return status is
	// documented as unused; only explicit stop or invalid fixed-PCM metadata
	// prevents this block from being submitted.
	std::memset(writeData, 0, m_blockBytes);
	m_callback(m_hw->id(), &now, nullptr, nullptr, abl, &output, m_clientData);

	if (!m_running)
	{
		// The client stopped the stream from its IOProc.
		pa_stream_cancel_write(m_stream);
		return false;
	}

	// The IOProc fills this borrowed block; it must not cause conversion or
	// submission to run beyond the buffer returned by pa_stream_begin_write.
	if (abl->mNumberBuffers != 1 || abl->mBuffers[0].mData != writeData
		|| abl->mBuffers[0].mDataByteSize != m_blockBytes
		|| abl->mBuffers[0].mNumberChannels != m_hw->asbd().mChannelsPerFrame)
	{
		pa_stream_cancel_write(m_stream);
		return false;
	}
	if (m_convertSignedUnsigned && !transformSignedUnsigned(abl))
	{
		pa_stream_cancel_write(m_stream);
		return false;
	}

	if (pa_stream_write(m_stream, abl->mBuffers[0].mData, m_blockBytes, nullptr, 0, PA_SEEK_RELATIVE) != 0)
		return false;

	m_frames += m_blockFrames;
	return true;
}

void AudioHardwareStreamPAOutput::paStreamWriteCB(pa_stream*, size_t, void* self)
{
	AudioHardwareStreamPAOutput* This = static_cast<AudioHardwareStreamPAOutput*>(self);

	if (!This->m_running)
	{
		if (pa_operation* op = pa_stream_cork(This->m_stream, true, nullptr, nullptr))
			pa_operation_unref(op);
		return;
	}

	while (This->renderBlock())
		;
}

bool AudioHardwareStreamPAOutput::start()
{
	struct pa_buffer_attr battr;

	// Size the server buffer in whole IOProc blocks, so that every request can be served by one.
	const uint32_t bpf = m_hw->asbd().mBytesPerFrame;
	if (!bpf)
		return false;
	const uint32_t block = (m_hw->bufferSize() / bpf) * bpf;
	if (!block)
		return false;
	if (block > std::numeric_limits<uint32_t>::max() / (2 * kTargetBlocks))
		return false;

	battr.fragsize = uint32_t(-1);
	battr.maxlength = block * 2 * kTargetBlocks;
	battr.minreq = block;
	// Starting before the buffer is full makes the server play past the data that has arrived
	// and drop the blocks written for that time, so playback waits for the whole target (the default).
	battr.prebuf = uint32_t(-1);
	battr.tlength = block * kTargetBlocks;

	m_blockBytes = block;
	m_blockFrames = bpf ? block / bpf : 0;
	// A measurement from an earlier stream may be for another format or buffer size.
	static_cast<AudioHardwareImplPA*>(m_hw)->setMeasuredOutputLatency(0);

	pa_stream_set_write_callback(m_stream, paStreamWriteCB, this);

	const int rv = pa_stream_connect_playback(m_stream, static_cast<AudioHardwareImplPA*>(m_hw)->paDeviceName(), &battr, pa_stream_flags_t(PA_STREAM_INTERPOLATE_TIMING
                                 |PA_STREAM_ADJUST_LATENCY
                                 |PA_STREAM_AUTO_TIMING_UPDATE),
			nullptr, nullptr);

	if (rv != 0)
		return false;
	return AudioHardwareStreamPA::start();
}
