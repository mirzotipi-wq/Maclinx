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

#include "AudioHardwareStreamPA.h"
#include "AudioHardwareImplPA.h"
#include <iostream>
#include "PAPCM.h"

AudioHardwareStreamPA::AudioHardwareStreamPA(AudioHardwareImplPA* hw, AudioDeviceIOProc callback, void* clientData)
: AudioHardwareStream(hw, false), m_callback(callback), m_clientData(clientData)
{
}

void AudioHardwareStreamPA::initialize()
{
	AudioHardwareImplPA* hw = static_cast<AudioHardwareImplPA*>(m_hw);
	hw->getPAContext(^(pa_context* context) {
		if (!context)
		{
			std::cerr << "Failed to get PulseAudio context\n";
			return;
		}
		
		pa_sample_spec spec = AudioHardwareImplPA::paSampleSpecForASBD(hw->asbd(), &m_convertSignedUnsigned);
		
		if (!pa_sample_spec_valid(&spec))
		{
			std::cerr << "Failed to create a valid pa_sample_spec\n";
			return;
		}

		m_stream = pa_stream_new(context, "CoreAudio", &spec, nullptr);
		if (!m_stream)
			return;

		pa_stream_set_state_callback(m_stream, streamStateChanged, this);
		m_initialized = start();
		if (!m_initialized)
		{
			// A failed connect must not leave callbacks pointing at the rejected
			// C++ stream, or let createStream report a usable stream to the HAL.
			pa_stream_set_write_callback(m_stream, nullptr, nullptr);
			pa_stream_set_read_callback(m_stream, nullptr, nullptr);
			pa_stream_set_state_callback(m_stream, nullptr, nullptr);
			pa_stream_unref(m_stream);
			m_stream = nullptr;
		}
	});
	if (!m_initialized)
		m_startCompletion->complete(false);
}

AudioHardwareStreamPA::~AudioHardwareStreamPA()
{
	static_cast<AudioHardwareImplPA*>(m_hw)->syncPA(^{
		if (m_stream)
		{
			pa_stream_unref(m_stream);
			m_stream = nullptr;
		}
	});
}

bool AudioHardwareStreamPA::start()
{
	// Connect accepted the request. Only PA_STREAM_READY establishes the stream.
	return true;
}

void AudioHardwareStreamPA::streamStateChanged(pa_stream* stream, void* self)
{
	auto* This = static_cast<AudioHardwareStreamPA*>(self);
	switch (pa_stream_get_state(stream))
	{
		case PA_STREAM_READY:
			This->m_running = true;
			This->m_startCompletion->complete(true);
			break;
		case PA_STREAM_FAILED:
		case PA_STREAM_TERMINATED:
			This->m_running = false;
			This->m_startCompletion->complete(false);
			break;
		default:
			break;
	}
}

static void disconnectWhenReadyCB(pa_stream* stream, void*)
{
	switch (pa_stream_get_state(stream))
	{
		case PA_STREAM_READY:
			pa_stream_disconnect(stream);
			break;
		case PA_STREAM_FAILED:
		case PA_STREAM_TERMINATED:
			pa_stream_set_state_callback(stream, nullptr, nullptr);
			pa_stream_unref(stream);
			break;
		default:
			break;
	}
}

void AudioHardwareStreamPA::stop()
{
	static_cast<AudioHardwareImplPA*>(m_hw)->syncPA(^{
		// All stream operations and callbacks are serialized by syncPA, and an IOProc may
		// call stop() itself, so this must not take a lock the callbacks hold.
		m_running = false;
		m_startCompletion->complete(false);
		if (m_stream)
		{
			// Disconnect may leave queued protocol work holding a stream ref.
			// Detach client callbacks before the C++ owner can be destroyed.
			pa_stream_set_write_callback(m_stream, nullptr, nullptr);
			pa_stream_set_read_callback(m_stream, nullptr, nullptr);
			pa_stream_set_state_callback(m_stream, nullptr, nullptr);

			if (pa_stream_get_state(m_stream) == PA_STREAM_CREATING)
			{
				// A stream can't be disconnected until the server has answered the connection
				// request. It finishes on its own, holding a reference, after this object is gone.
				pa_stream_ref(m_stream);
				pa_stream_set_state_callback(m_stream, disconnectWhenReadyCB, nullptr);
			}
			else
				pa_stream_disconnect(m_stream);
		}
	});
}

bool AudioHardwareStreamPA::transformSignedUnsigned(AudioBufferList* abl) const
{
	if (!abl || abl->mNumberBuffers != 1)
		return false; // The PulseAudio stream is interleaved.
	const AudioStreamBasicDescription& asbd = m_hw->asbd();
	PAPCMLayout layout;
	if (!PAPCMGetLayout(asbd.mBitsPerChannel, asbd.mBytesPerFrame, asbd.mChannelsPerFrame,
		false, asbd.mFormatFlags & kAudioFormatFlagIsPacked,
		asbd.mFormatFlags & kAudioFormatFlagIsAlignedHigh, &layout))
		return false;
	AudioBuffer& buffer = abl->mBuffers[0];
	if (buffer.mNumberChannels != asbd.mChannelsPerFrame || buffer.mDataByteSize % asbd.mBytesPerFrame)
		return false;
	return PAPCMConvertSignedness(buffer.mData, buffer.mDataByteSize, layout,
		asbd.mFormatFlags & kAudioFormatFlagIsBigEndian);
}
