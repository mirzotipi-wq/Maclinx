// Private, platform-independent layout checks and integer PCM sign conversion.
// No allocations, typed sample loads, or dependency on a running sound server.
#ifndef DARLING_PA_PCM_H
#define DARLING_PA_PCM_H

#include <cstddef>
#include <cstdint>

struct PAPCMLayout
{
	uint32_t bitsPerSample = 0;
	uint32_t bytesPerSample = 0;
};

// Supports packed 8/16/24/32-bit integers, low-aligned 24-bit integers in four
// bytes, and packed float32. The packed flag may be omitted when the stride
// already implies packed samples, as specified by Core Audio.
__attribute__((visibility("hidden"))) bool PAPCMGetLayout(uint32_t bitsPerSample, uint32_t bytesPerFrame, uint32_t channels,
	bool floatingPoint, bool packed, bool alignedHigh, PAPCMLayout* result);

// Converts offset-binary unsigned PCM to two's-complement signed PCM, or back.
// Exactly the sample's sign bit changes; 24-in-32 padding bytes are preserved.
// A malformed layout, null nonempty buffer, or partial sample returns false
// before any bytes are changed. An empty buffer is valid for a valid layout.
__attribute__((visibility("hidden"))) bool PAPCMConvertSignedness(void* data, size_t byteSize, const PAPCMLayout& layout, bool bigEndian);

// Copies one captured block into preallocated storage. A null source denotes
// a PulseAudio hole: fill with the transport's silence byte (0x80 for U8,
// zero for the other supported formats). Non-null source and destination
// regions must not overlap. Invalid capacity/null destination changes nothing.
__attribute__((visibility("hidden"))) bool PAPCMCopyInputBlock(void* destination, size_t capacity, const void* source,
	size_t byteSize, unsigned char silenceByte);

#endif
