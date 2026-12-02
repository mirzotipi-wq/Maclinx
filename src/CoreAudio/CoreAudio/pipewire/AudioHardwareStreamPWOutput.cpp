/*
This file is part of Darling.

Copyright (C) 2026 Darling developers

Darling is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
*/

#include "AudioHardwareStreamPWOutput.h"
#include "AudioHardwareImplPW.h"
#include "PWConfig.h"
#include "PWContracts.h"
#include <algorithm>
#include <cstring>

void AudioHardwareStreamPWOutput::processBuffer(const darling_pw_buffer& buffer,
	void* cookie)
{
	const uint32_t bytesPerFrame = frameBytes();
	if (!buffer.data || !bytesPerFrame)
	{
		darling_pw_stream_queue(m_stream, cookie, 0);
		return;
	}

	uint32_t frames = blockFrames();
	if (buffer.requested_frames)
		frames = std::min(frames, buffer.requested_frames);
	frames = std::min<uint32_t>(frames, PWFramesForBytes(buffer.capacity, bytesPerFrame));

	const size_t bytes = size_t(frames) * bytesPerFrame;
	const uint64_t startFrame = frameCount();
	const Timestamps stamp = timestamps(startFrame, false);

	const PWOutputResult rendered = PWRenderFloat32Output(buffer.data, bytes, channels(),
		[&](PWOutputBuffer& output) {
			AudioBufferList list{};
			list.mNumberBuffers = output.buffers;
			list.mBuffers[0].mNumberChannels = output.channels;
			list.mBuffers[0].mDataByteSize = static_cast<UInt32>(output.bytes);
			list.mBuffers[0].mData = output.data;
			const OSStatus status = m_callback(m_hw->id(), &stamp.now, nullptr, nullptr,
				&list, &stamp.io, m_clientData);
			output = {list.mNumberBuffers, list.mBuffers[0].mNumberChannels,
				list.mBuffers[0].mDataByteSize, list.mBuffers[0].mData};
			return status;
		}, [this] { return running(); });
	if (rendered.invalidLayout)
		requestStop();
	const int queued = darling_pw_stream_queue(m_stream, cookie, rendered.bytes);

	const uint32_t played = PWFramesForBytes(rendered.bytes, bytesPerFrame);
	if (queued == 0 && played)
		advanceFrames(played);
}
