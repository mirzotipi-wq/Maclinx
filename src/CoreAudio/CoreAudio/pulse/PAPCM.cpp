#include "PAPCM.h"
#include <cstring>

static bool integerLayout(const PAPCMLayout& layout)
{
	switch (layout.bitsPerSample)
	{
		case 8: return layout.bytesPerSample == 1;
		case 16: return layout.bytesPerSample == 2;
		case 24: return layout.bytesPerSample == 3 || layout.bytesPerSample == 4;
		case 32: return layout.bytesPerSample == 4;
		default: return false;
	}
}

bool PAPCMGetLayout(uint32_t bitsPerSample, uint32_t bytesPerFrame, uint32_t channels,
	bool floatingPoint, bool packed, bool alignedHigh, PAPCMLayout* result)
{
	if (!result)
		return false;
	*result = {};
	if (!channels || !bytesPerFrame || bytesPerFrame % channels)
		return false;
	PAPCMLayout layout;
	layout.bitsPerSample = bitsPerSample;
	layout.bytesPerSample = bytesPerFrame / channels;
	if (!integerLayout(layout) || (floatingPoint && bitsPerSample != 32))
		return false;
	const bool hasPadding = bitsPerSample != layout.bytesPerSample * 8;
	if ((packed && hasPadding) || alignedHigh)
		return false;
	*result = layout;
	return true;
}

bool PAPCMConvertSignedness(void* data, size_t byteSize, const PAPCMLayout& layout, bool bigEndian)
{
	if (!integerLayout(layout) || byteSize % layout.bytesPerSample || (!data && byteSize))
		return false;
	const size_t signByte = bigEndian ? layout.bytesPerSample - layout.bitsPerSample / 8
		: layout.bitsPerSample / 8 - 1;
	unsigned char* bytes = static_cast<unsigned char*>(data);
	const size_t samples = byteSize / layout.bytesPerSample;
	for (size_t sample = 0; sample < samples; ++sample)
		bytes[sample * layout.bytesPerSample + signByte] ^= 0x80;
	return true;
}

bool PAPCMCopyInputBlock(void* destination, size_t capacity, const void* source,
	size_t byteSize, unsigned char silenceByte)
{
	if (byteSize > capacity || (!destination && byteSize))
		return false;
	if (byteSize)
	{
		if (source)
			std::memcpy(destination, source, byteSize);
		else
			std::memset(destination, silenceByte, byteSize);
	}
	return true;
}
