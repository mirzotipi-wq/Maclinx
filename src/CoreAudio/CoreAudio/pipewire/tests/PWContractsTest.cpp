// Original contract tests for portable production helpers, not a guest HAL test.
#include "../PWContracts.h"
#include <array>
#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

static unsigned checks = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { \
	std::cerr << __LINE__ << ": " #condition "\n"; std::exit(1); } } while (0)

// Plain field fixture, never passed to an Apple API or treated as an ABI type.
// Synthetic constants intentionally differ from the public Core Audio values.
struct Format
{
	double mSampleRate = 48000;
	uint32_t mFormatID = 91, mFormatFlags = 0x100;
	uint32_t mBytesPerPacket = 8, mFramesPerPacket = 1, mBytesPerFrame = 8;
	uint32_t mChannelsPerFrame = 2, mBitsPerChannel = 32, mReserved = 0;
};

static bool valid(const Format& format, uint32_t nativeEndian = 0)
{
	return PWValidFloat32Format(format, 91, 0x100, 0x200, 0x400, nativeEndian);
}

static void formats()
{
	const double rates[] = {44100, 48000, 88200, 96000};
	for (double rate : rates)
	{
		for (uint32_t channels = 1; channels <= 64; ++channels)
		{
			Format f;
			f.mSampleRate = rate;
			f.mChannelsPerFrame = channels;
			f.mBytesPerFrame = f.mBytesPerPacket = channels * 4;
			CHECK(valid(f));
			f.mFormatFlags |= 0x200; // Exact stride makes the packed bit optional.
			CHECK(valid(f));
			f.mFormatFlags |= 0x400;
			CHECK(!valid(f));
			CHECK(valid(f, 0x400));
		}
	}
	for (double rate : {0.0, -1.0, 44100.25, 48000.9, 4294967296.0,
		std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
		std::numeric_limits<double>::quiet_NaN()})
	{
		Format f;
		f.mSampleRate = rate;
		CHECK(!valid(f));
		CHECK(!PWValidSampleRate(rate));
	}
	CHECK(PWValidSampleRate(1));
	CHECK(PWValidSampleRate(4294967295.0));
	Format f;
	f.mFormatID = 0; CHECK(!valid(f));
	f = {}; f.mFormatFlags = 0; CHECK(!valid(f));
	for (unsigned bit = 0; bit < 32; ++bit)
	{
		if (bit == 8 || bit == 9 || bit == 10)
			continue;
		f = {}; f.mFormatFlags |= uint32_t(1) << bit; CHECK(!valid(f));
	}
	for (uint32_t channels : {0u, 65u, UINT32_MAX})
	{
		f = {}; f.mChannelsPerFrame = channels; CHECK(!valid(f));
	}
	for (uint32_t bits : {0u, 8u, 16u, 24u, 64u, UINT32_MAX})
	{
		f = {}; f.mBitsPerChannel = bits; CHECK(!valid(f));
	}
	for (uint32_t bytes : {0u, 1u, 4u, 7u, 9u, 16u, UINT32_MAX})
	{
		f = {}; f.mBytesPerFrame = bytes; CHECK(!valid(f));
		f = {}; f.mBytesPerPacket = bytes; CHECK(!valid(f));
	}
	for (uint32_t frames : {0u, 2u, UINT32_MAX})
	{
		f = {}; f.mFramesPerPacket = frames; CHECK(!valid(f));
	}
	f = {}; f.mReserved = 1; CHECK(!valid(f));
}

static void buffers()
{
	for (uint32_t channels : {1u, 2u, 6u, 64u})
	{
		for (uint32_t frames = 32; frames <= 1024; ++frames)
		{
			uint32_t bytes = 123, recovered = 456;
			const bool expected = frames >= 64;
			CHECK(PWBufferBytesForFrames(frames, channels * 4, &bytes) == expected);
			if (expected)
			{
				CHECK(bytes == frames * channels * 4);
				CHECK(PWBufferFramesForBytes(bytes, channels * 4, &recovered));
				CHECK(recovered == frames);
				CHECK(!PWBufferFramesForBytes(bytes + 1, channels * 4, &recovered));
				CHECK(recovered == frames);
			}
			else
				CHECK(bytes == 123);
		}
	}
	uint32_t result = 123;
	CHECK(PWBufferBytesForFrames(4096, 8, &result));
	CHECK(result == 32768);
	for (uint32_t frames : {0u, 63u, 4097u, UINT32_MAX})
		CHECK(!PWBufferBytesForFrames(frames, 8, &result));
	CHECK(result == 32768);
	CHECK(!PWBufferBytesForFrames(1024, UINT32_MAX, &result));
	CHECK(!PWBufferBytesForFrames(1024, 0, &result));
	CHECK(!PWBufferBytesForFrames(1024, 8, nullptr));
	CHECK(!PWBufferFramesForBytes(8192, 0, &result));
	CHECK(!PWBufferFramesForBytes(8192, 8, nullptr));
	CHECK(!PWBufferFramesForBytes(0, 8, &result));
	CHECK(!PWBufferFramesForBytes(32776, 8, &result));
}

static void clocks()
{
	for (uint32_t rate : {44100u, 48000u, 88200u, 96000u})
	{
		for (uint32_t block : {32u, 64u, 128u, 256u, 512u, 1024u})
		{
			PWFrameProgress clock;
			uint64_t a = 0, b = 0;
			while (a < rate)
			{
				a = PWAdvanceFramePosition(a, block);
				clock.publish(a);
				b = PWAdvanceFramePosition(b, block);
				clock.publish(b);
				CHECK(clock.current() == a); // Two equal IOProcs do not double time.
				CHECK(clock.sampleTime() == double(a)); // Frames, never seconds.
			}
			uint64_t late = clock.current();
			late = PWAdvanceFramePosition(late, block);
			clock.publish(late);
			clock.publish(0);
			CHECK(clock.current() == late);
			CHECK(clock.sampleTime() == double(a + block));
		}
	}
	PWFrameProgress concurrent;
	std::vector<std::thread> threads;
	for (uint64_t offset = 0; offset < 8; ++offset)
		threads.emplace_back([&, offset] {
			for (uint64_t n = 1; n <= 1000; ++n)
				concurrent.publish(n * 8 + offset);
		});
	for (auto& thread : threads) thread.join();
	CHECK(concurrent.current() == 8007);
	CHECK(PWAdvanceFramePosition(UINT64_MAX - 4, 3) == UINT64_MAX - 1);
	CHECK(PWAdvanceFramePosition(UINT64_MAX - 4, 4) == UINT64_MAX);
	CHECK(PWAdvanceFramePosition(UINT64_MAX - 4, 5) == UINT64_MAX);
	CHECK(PWAdvanceFramePosition(UINT64_MAX, UINT32_MAX) == UINT64_MAX);
}

static void timestamps()
{
	struct Timestamp
	{
		double mSampleTime;
		uint64_t mHostTime;
		uint32_t mFlags;
		double unsupported;
	};
	// Synthetic flag values also pin that this code uses the supplied constants.
	for (uint32_t request : {0u, 0x10u, 0x20u, 0x30u, 0x40u, UINT32_MAX})
	{
		Timestamp stamp = {99, 99, request, 99};
		CHECK(PWCurrentTimestamp(stamp, true, 1024, 87654321, 0x10, 0x20));
		CHECK(stamp.mFlags == (request & 0x30));
		CHECK(stamp.mSampleTime == ((request & 0x10) ? 1024 : 0));
		CHECK(stamp.mHostTime == ((request & 0x20) ? 87654321u : 0u));
		CHECK(stamp.unsupported == 0);
		stamp = {99, 99, request, 99};
		CHECK(!PWCurrentTimestamp(stamp, false, 1024, 87654321, 0x10, 0x20));
		CHECK(stamp.mFlags == 0 && stamp.mSampleTime == 0 && stamp.mHostTime == 0);
		CHECK(stamp.unsupported == 0);
	}
}

static void output()
{
	std::array<unsigned char, 24> data;
	data.fill(0xa5);
	bool running = true;
	unsigned calls = 0;
	const auto isRunning = [&] { return running; };
	auto render = [&](PWOutputBuffer& view) {
		++calls;
		CHECK(view.buffers == 1 && view.channels == 2 && view.bytes == 16);
		CHECK(view.data == data.data());
		for (size_t i = 0; i < 16; ++i) CHECK(data[i] == 0);
		data[0] = 0x31;
		return -50; // The documented unused status does not erase valid output.
	};
	auto result = PWRenderFloat32Output(data.data(), 16, 2, render, isRunning);
	CHECK(result.bytes == 16 && !result.invalidLayout && calls == 1);
	CHECK(data[0] == 0x31);
	for (size_t i = 16; i < data.size(); ++i) CHECK(data[i] == 0xa5);
	result = PWRenderFloat32Output(data.data(), 16, 2, [&](PWOutputBuffer&) {
		data[0] = 0x77;
		running = false;
		return 0;
	}, isRunning);
	CHECK(result.bytes == 0 && !result.invalidLayout); // Self-stop submits no audio.
	result = PWRenderFloat32Output(data.data(), 16, 2, render, isRunning);
	CHECK(result.bytes == 0 && calls == 1); // No callback after stop was observed.
	CHECK(data[0] == 0x77);
	running = true;
	for (unsigned mutation = 0; mutation < 4; ++mutation)
	{
		result = PWRenderFloat32Output(data.data(), 16, 2, [&](PWOutputBuffer& view) {
			if (mutation == 0) view.data = reinterpret_cast<void*>(uintptr_t(1));
			if (mutation == 1) view.bytes = SIZE_MAX;
			if (mutation == 2) view.buffers = UINT32_MAX;
			if (mutation == 3) view.channels = 1;
			return 0;
		}, isRunning);
		CHECK(result.bytes == 0 && result.invalidLayout);
	}
	result = PWRenderFloat32Output(nullptr, 0, 2, render, isRunning);
	CHECK(result.bytes == 0 && !result.invalidLayout && calls == 1);
	result = PWRenderFloat32Output(nullptr, 16, 2, render, isRunning);
	CHECK(result.bytes == 0 && result.invalidLayout && calls == 1);
	result = PWRenderFloat32Output(data.data(), 15, 2, render, isRunning);
	CHECK(result.bytes == 0 && result.invalidLayout && calls == 1);
	result = PWRenderFloat32Output(data.data(), SIZE_MAX, 2, render, isRunning);
	CHECK(result.bytes == 0 && result.invalidLayout && calls == 1);
	for (uint32_t channels : {0u, 65u, UINT32_MAX})
	{
		result = PWRenderFloat32Output(data.data(), 16, channels, render, isRunning);
		CHECK(result.bytes == 0 && result.invalidLayout && calls == 1);
	}
}

struct Stream
{
	explicit Stream(std::atomic<unsigned>& count) : destroyed(count) {}
	~Stream() { ++destroyed; }
	std::atomic<unsigned>& destroyed;
};

static void ownership()
{
	std::mutex mutex;
	std::atomic<unsigned> destroyed{0}, callbacks{0};
	std::map<int, std::unique_ptr<Stream>> streams;
	streams.emplace(7, std::make_unique<Stream>(destroyed));
	try
	{
		PWTakeStream(streams, mutex, 7, [](Stream*) { throw std::runtime_error("no reaper"); });
		CHECK(false);
	}
	catch (const std::runtime_error&) {}
	CHECK(streams.size() == 1);
	CHECK(destroyed == 0);
	auto stream = PWTakeStream(streams, mutex, 7, [](Stream*) {});
	CHECK(stream != nullptr);
	// Models joining an IOProc that reenters the registry during shutdown.
	std::thread callback([&] {
		std::lock_guard<std::mutex> lock(mutex);
		if (streams.empty()) ++callbacks;
	});
	callback.join();
	CHECK(callbacks == 1);
	stream.reset();
	CHECK(destroyed == 1);
	CHECK(!PWTakeStream(streams, mutex, 7, [](Stream*) {}));
	streams.emplace(9, std::make_unique<Stream>(destroyed));
	std::atomic<unsigned> taken{0};
	std::array<std::thread, 2> stoppers;
	for (auto& stopper : stoppers)
		stopper = std::thread([&] {
			auto owned = PWTakeStream(streams, mutex, 9, [](Stream*) {});
			if (owned) ++taken;
		});
	for (auto& stopper : stoppers) stopper.join();
	CHECK(taken == 1);
	CHECK(destroyed == 2);
	CHECK(streams.empty());
}

int main()
{
	formats();
	buffers();
	clocks();
	timestamps();
	output();
	ownership();
	std::cout << "PipeWire portable contracts: " << checks << " checks passed\n";
}
