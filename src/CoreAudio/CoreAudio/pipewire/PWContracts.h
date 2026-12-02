/* Private, portable contracts for the experimental PipeWire HAL.
 * Independently authored; see tests/README.md for public references and limits.
 */
#ifndef DARLING_PW_CONTRACTS_H
#define DARLING_PW_CONTRACTS_H

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#include <utility>

constexpr uint32_t kPWMinBufferFrames = 64;
constexpr uint32_t kPWMaxBufferFrames = 4096;
// The shared client supplies a spa_audio_info_raw channel-position array.
constexpr uint32_t kPWMaxChannels = 64;

inline bool PWValidSampleRate(double rate)
{
	return std::isfinite(rate) && rate > 0
		&& rate <= std::numeric_limits<uint32_t>::max() && std::floor(rate) == rate;
}

// The public format constants are supplied by PWConfig, not redeclared here.
// A template lets host tests exercise this exact predicate without a fake SDK
// or claims about the ABI of a host-only test structure.
template<class Format>
bool PWValidFloat32Format(const Format& format, uint32_t linearPCM,
	uint32_t floatFlag, uint32_t packedFlag, uint32_t endianFlag,
	uint32_t nativeEndian)
{
	const uint32_t allowed = floatFlag | packedFlag | endianFlag;
	if (format.mFormatID != linearPCM || !(format.mFormatFlags & floatFlag)
		|| (format.mFormatFlags & ~allowed)
		|| (format.mFormatFlags & endianFlag) != nativeEndian
		|| !PWValidSampleRate(format.mSampleRate)
		|| format.mChannelsPerFrame == 0 || format.mChannelsPerFrame > kPWMaxChannels
		|| format.mBitsPerChannel != 32 || format.mFramesPerPacket != 1
		|| format.mReserved != 0)
		return false;
	const uint32_t frameBytes = format.mChannelsPerFrame * 4;
	return format.mBytesPerFrame == frameBytes && format.mBytesPerPacket == frameBytes;
}

inline bool PWBufferBytesForFrames(uint32_t frames, uint32_t frameBytes, uint32_t* bytes)
{
	if (!bytes || !frameBytes || frames < kPWMinBufferFrames || frames > kPWMaxBufferFrames
		|| frameBytes > std::numeric_limits<uint32_t>::max() / frames)
		return false;
	*bytes = frames * frameBytes;
	return true;
}

inline bool PWBufferFramesForBytes(uint32_t bytes, uint32_t frameBytes, uint32_t* frames)
{
	if (!frames || !frameBytes || bytes % frameBytes)
		return false;
	const uint32_t count = bytes / frameBytes;
	if (count < kPWMinBufferFrames || count > kPWMaxBufferFrames)
		return false;
	*frames = count;
	return true;
}

inline uint64_t PWAdvanceFramePosition(uint64_t position, uint32_t count)
{
	const uint64_t limit = std::numeric_limits<uint64_t>::max();
	return count > limit - position ? limit : position + count;
}

// Tracks the furthest per-stream software endpoint, not a sum of concurrent
// IOProcs. Streams start at current(). This is submitted/delivered progress,
// not a measured hardware position or a host/sample clock correlation.
class PWFrameProgress
{
public:
	uint64_t current() const { return m_position.load(std::memory_order_relaxed); }
	double sampleTime() const { return static_cast<double>(current()); }
	void publish(uint64_t endpoint)
	{
		uint64_t previous = current();
		while (endpoint > previous && !m_position.compare_exchange_weak(previous, endpoint,
			std::memory_order_relaxed, std::memory_order_relaxed)) {}
	}
private:
	std::atomic<uint64_t> m_position{0};
};

// Preserve the input request before clearing the result. Unsupported time
// representations remain invalid; a stopped device has no valid timestamp.
template<class Timestamp>
bool PWCurrentTimestamp(Timestamp& output, bool running, double sampleTime,
	uint64_t hostTime, uint32_t sampleFlag, uint32_t hostFlag)
{
	const uint32_t requested = output.mFlags;
	output = {};
	if (!running)
		return false;
	output.mFlags = static_cast<decltype(output.mFlags)>(requested & (sampleFlag | hostFlag));
	if (requested & sampleFlag)
		output.mSampleTime = sampleTime;
	if (requested & hostFlag)
		output.mHostTime = hostTime;
	return true;
}

struct PWOutputBuffer
{
	uint32_t buffers;
	uint32_t channels;
	size_t bytes;
	void* data;
};

struct PWOutputResult
{
	size_t bytes;
	bool invalidLayout;
};

// Core Audio IOProc output starts zeroed. Its return status is documented as
// unused, and this fixed PCM layout must not be changed by the callback.
// Never read through a callback-substituted pointer. Zero returned bytes lets
// the caller return its PipeWire buffer without submitting audio after a stop.
template<class Callback, class Running>
PWOutputResult PWRenderFloat32Output(void* data, size_t bytes, uint32_t channels,
	Callback callback, Running running)
{
	if (!running() || bytes == 0)
		return {0, false};
	if (!data || !channels || channels > kPWMaxChannels
		|| bytes > std::numeric_limits<uint32_t>::max() || bytes % (channels * 4))
		return {0, true};
	std::memset(data, 0, bytes);
	PWOutputBuffer output{1, channels, bytes, data};
	(void)callback(output);
	if (!running())
		return {0, false};
	if (output.buffers != 1 || output.channels != channels
		|| output.bytes != bytes || output.data != data)
		return {0, true};
	return {bytes, false};
}

// Transfer ownership under the registry lock. The returned object must be
// stopped/destroyed and listeners called after this function returns. prepare
// may request a stop or schedule self-stop cleanup; if it throws, the registry
// retains ownership. It must not join or invoke client callbacks.
template<class Map, class Key, class Prepare>
typename Map::mapped_type PWTakeStream(Map& streams, std::mutex& mutex,
	const Key& key, Prepare prepare)
{
	std::lock_guard<std::mutex> lock(mutex);
	auto found = streams.find(key);
	if (found == streams.end())
		return {};
	prepare(found->second.get());
	auto stream = std::move(found->second);
	streams.erase(found);
	return stream;
}

#endif
