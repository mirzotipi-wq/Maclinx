// Original byte-pattern and partition tests for the production PCM helper.
// Build: c++ -std=c++17 PAPCMTest.cpp ../PAPCM.cpp -o PAPCMTest
#include "../PAPCM.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <vector>

static unsigned checks = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { \
	std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
	std::exit(1); } } while (false)

static void pattern(const PAPCMLayout& layout, bool bigEndian,
	std::initializer_list<unsigned char> source, std::initializer_list<unsigned char> expected)
{
	CHECK(source.size() == expected.size());
	// Deliberately unaligned and surrounded by canaries.
	std::vector<unsigned char> bytes(source.size() + 2, 0x5a);
	std::copy(source.begin(), source.end(), bytes.begin() + 1);
	CHECK(PAPCMConvertSignedness(bytes.data() + 1, source.size(), layout, bigEndian));
	CHECK(std::equal(expected.begin(), expected.end(), bytes.begin() + 1));
	CHECK(bytes.front() == 0x5a && bytes.back() == 0x5a);
	CHECK(PAPCMConvertSignedness(bytes.data() + 1, source.size(), layout, bigEndian));
	CHECK(std::equal(source.begin(), source.end(), bytes.begin() + 1));
	CHECK(bytes.front() == 0x5a && bytes.back() == 0x5a);
}

static void knownPatterns()
{
	pattern({8, 1}, false, {0x00, 0x7f, 0x80, 0xff}, {0x80, 0xff, 0x00, 0x7f});
	pattern({8, 1}, true, {0x00, 0x7f, 0x80, 0xff}, {0x80, 0xff, 0x00, 0x7f});
	pattern({16, 2}, false, {0x00, 0x00, 0xff, 0x7f, 0x00, 0x80, 0xff, 0xff},
		{0x00, 0x80, 0xff, 0xff, 0x00, 0x00, 0xff, 0x7f});
	pattern({16, 2}, true, {0x00, 0x00, 0x7f, 0xff, 0x80, 0x00, 0xff, 0xff},
		{0x80, 0x00, 0xff, 0xff, 0x00, 0x00, 0x7f, 0xff});
	// Five packed samples ensure that a four-byte stride cannot accidentally pass.
	pattern({24, 3}, false, {0x00,0x00,0x00, 0xff,0xff,0x7f, 0x00,0x00,0x80, 0xff,0xff,0xff, 0x56,0x34,0x12},
		{0x00,0x00,0x80, 0xff,0xff,0xff, 0x00,0x00,0x00, 0xff,0xff,0x7f, 0x56,0x34,0x92});
	pattern({24, 3}, true, {0x00,0x00,0x00, 0x7f,0xff,0xff, 0x80,0x00,0x00, 0xff,0xff,0xff, 0x12,0x34,0x56},
		{0x80,0x00,0x00, 0xff,0xff,0xff, 0x00,0x00,0x00, 0x7f,0xff,0xff, 0x92,0x34,0x56});
	// Nonzero padding is deliberately not a sign extension and must survive.
	pattern({24, 4}, false, {0x00,0x00,0x00,0xa5, 0xff,0xff,0x7f,0x62, 0x00,0x00,0x80,0x13},
		{0x00,0x00,0x80,0xa5, 0xff,0xff,0xff,0x62, 0x00,0x00,0x00,0x13});
	pattern({24, 4}, true, {0xa5,0x00,0x00,0x00, 0x62,0x7f,0xff,0xff, 0x13,0x80,0x00,0x00},
		{0xa5,0x80,0x00,0x00, 0x62,0xff,0xff,0xff, 0x13,0x00,0x00,0x00});
	pattern({32, 4}, false, {0x00,0x00,0x00,0x00, 0xff,0xff,0xff,0x7f, 0x00,0x00,0x00,0x80, 0xff,0xff,0xff,0xff},
		{0x00,0x00,0x00,0x80, 0xff,0xff,0xff,0xff, 0x00,0x00,0x00,0x00, 0xff,0xff,0xff,0x7f});
	pattern({32, 4}, true, {0x00,0x00,0x00,0x00, 0x7f,0xff,0xff,0xff, 0x80,0x00,0x00,0x00, 0xff,0xff,0xff,0xff},
		{0x80,0x00,0x00,0x00, 0xff,0xff,0xff,0xff, 0x00,0x00,0x00,0x00, 0x7f,0xff,0xff,0xff});
}

static void layoutAndRejection()
{
	PAPCMLayout output;
	for (uint32_t channels : {1u, 2u, 8u, 32u})
	{
		for (uint32_t bits : {8u, 16u, 24u, 32u})
		{
			for (bool packed : {false, true})
			{
				CHECK(PAPCMGetLayout(bits, channels * (bits / 8), channels, false, packed, false, &output));
				CHECK(output.bitsPerSample == bits && output.bytesPerSample == bits / 8);
			}
		}
		CHECK(PAPCMGetLayout(24, channels * 4, channels, false, false, false, &output));
		CHECK(output.bitsPerSample == 24 && output.bytesPerSample == 4);
		CHECK(!PAPCMGetLayout(24, channels * 4, channels, false, true, false, &output));
		CHECK(!PAPCMGetLayout(24, channels * 4, channels, false, false, true, &output));
		CHECK(PAPCMGetLayout(32, channels * 4, channels, true, false, false, &output));
		CHECK(PAPCMGetLayout(32, channels * 4, channels, true, true, false, &output));
		CHECK(!PAPCMGetLayout(64, channels * 8, channels, true, true, false, &output));
	}
	CHECK(!PAPCMGetLayout(24, 7, 2, false, false, false, &output));
	CHECK(!PAPCMGetLayout(16, 4, 2, true, true, false, &output));
	CHECK(!PAPCMGetLayout(20, 3, 1, false, true, false, &output));
	CHECK(!PAPCMGetLayout(16, 4, 1, false, false, false, &output));
	CHECK(!PAPCMGetLayout(24, 0, 0, false, false, false, &output));
	CHECK(!PAPCMGetLayout(32, 8, 2, false, true, true, &output));
	CHECK(!PAPCMGetLayout(32, 8, 2, false, true, false, nullptr));
	CHECK(output.bitsPerSample == 0 && output.bytesPerSample == 0);

	for (PAPCMLayout layout : {PAPCMLayout{8,1}, {16,2}, {24,3}, {24,4}, {32,4}})
	{
		CHECK(PAPCMConvertSignedness(nullptr, 0, layout, false));
		CHECK(!PAPCMConvertSignedness(nullptr, layout.bytesPerSample, layout, false));
		if (layout.bytesPerSample > 1)
		{
			std::vector<unsigned char> bytes(3 * layout.bytesPerSample + 2, 0x36);
			const auto saved = bytes;
			CHECK(!PAPCMConvertSignedness(bytes.data() + 1, bytes.size() - 3, layout, false));
			CHECK(bytes == saved);
		}
	}
	for (PAPCMLayout layout : {PAPCMLayout{0,0}, {8,2}, {16,1}, {24,2}, {32,8}, {64,8}})
	{
		unsigned char bytes[] = {0x80, 0x20, 0x40, 0xff};
		CHECK(!PAPCMConvertSignedness(bytes, sizeof(bytes), layout, false));
		CHECK(bytes[0] == 0x80 && bytes[1] == 0x20 && bytes[2] == 0x40 && bytes[3] == 0xff);
		CHECK(!PAPCMConvertSignedness(nullptr, 0, layout, false));
	}
}

static void encode(unsigned char* bytes, uint64_t value, const PAPCMLayout& layout, bool bigEndian)
{
	std::fill(bytes, bytes + layout.bytesPerSample, 0xa7);
	for (uint32_t i = 0; i < layout.bitsPerSample / 8; ++i)
	{
		const uint32_t index = bigEndian ? layout.bytesPerSample - 1 - i : i;
		bytes[index] = static_cast<unsigned char>(value % 256);
		value /= 256;
	}
}

static void partitionMatrix()
{
	const size_t frames = 2065; // Also exercises a partial final block at every size.
	for (uint32_t rate : {44100u, 48000u, 88200u, 96000u})
	for (uint32_t channels : {1u, 2u})
	for (PAPCMLayout layout : {PAPCMLayout{8,1}, {16,2}, {24,3}, {24,4}, {32,4}})
	for (bool bigEndian : {false, true})
	{
		const size_t frameBytes = channels * layout.bytesPerSample;
		std::vector<unsigned char> source(frames * frameBytes + 2, 0x69);
		auto expected = source;
		const int64_t bias = int64_t(1) << (layout.bitsPerSample - 1);
		const uint64_t modulus = uint64_t(1) << layout.bitsPerSample;
		for (size_t frame = 0; frame < frames; ++frame)
		for (uint32_t channel = 0; channel < channels; ++channel)
		{
			// Independent arithmetic reference: encode a signed value modulo 2^N,
			// then compare conversion to unsigned value + the N-bit midpoint.
			const double phase = 6.28318530717958647692 * (997 + 211 * channel) * double(frame) / rate;
			const int64_t value = static_cast<int64_t>((bias - 1) * std::sin(phase));
			const uint64_t signedCode = value < 0 ? modulus - uint64_t(-value) : uint64_t(value);
			const size_t offset = 1 + frame * frameBytes + channel * layout.bytesPerSample;
			encode(source.data() + offset, signedCode, layout, bigEndian);
			encode(expected.data() + offset, uint64_t(value + bias), layout, bigEndian);
		}
		auto whole = source;
		CHECK(PAPCMConvertSignedness(whole.data() + 1, frames * frameBytes, layout, bigEndian));
		CHECK(whole == expected);
		for (size_t blockFrames : {32u, 64u, 128u, 256u, 512u, 1024u})
		{
			auto partitioned = source;
			for (size_t frame = 0; frame < frames; frame += blockFrames)
			{
				const size_t count = std::min(blockFrames, frames - frame) * frameBytes;
				CHECK(PAPCMConvertSignedness(partitioned.data() + 1 + frame * frameBytes, count, layout, bigEndian));
			}
			CHECK(partitioned == expected);
			CHECK(PAPCMConvertSignedness(partitioned.data() + 1, frames * frameBytes, layout, bigEndian));
			CHECK(partitioned == source);
		}
	}
}

static void inputBlocks()
{
	for (PAPCMLayout layout : {PAPCMLayout{8,1}, {16,2}, {24,3}, {24,4}, {32,4}})
	for (bool bigEndian : {false, true})
	{
		const size_t frameBytes = 2 * layout.bytesPerSample;
		const size_t blockBytes = 7 * frameBytes;
		std::vector<unsigned char> source(29 * frameBytes);
		for (size_t i = 0; i < source.size(); ++i)
			source[i] = static_cast<unsigned char>(i * 37 + 11);
		const auto original = source;
		auto expected = source;
		CHECK(PAPCMConvertSignedness(expected.data(), expected.size(), layout, bigEndian));
		std::vector<unsigned char> scratch(blockBytes + 2, 0x59), received;
		received.reserve(source.size());
		unsigned char* const storage = scratch.data() + 1;
		for (size_t offset = 0; offset < source.size(); offset += blockBytes)
		{
			const size_t count = std::min(blockBytes, source.size() - offset);
			CHECK(PAPCMCopyInputBlock(storage, blockBytes, source.data() + offset, count, 0));
			CHECK(PAPCMConvertSignedness(storage, count, layout, bigEndian));
			received.insert(received.end(), storage, storage + count);
			CHECK(storage == scratch.data() + 1 && scratch.front() == 0x59 && scratch.back() == 0x59);
		}
		CHECK(source == original && received == expected);
		// A PA U8 hole becomes zero signed8 after conversion. Other transport
		// integer holes are zero and become the unsigned midpoint as appropriate.
		CHECK(PAPCMCopyInputBlock(storage, blockBytes, nullptr, blockBytes,
			layout.bitsPerSample == 8 ? 0x80 : 0));
		CHECK(PAPCMConvertSignedness(storage, blockBytes, layout, bigEndian));
		std::vector<unsigned char> one(layout.bytesPerSample, 0);
		if (layout.bitsPerSample != 8)
			one[bigEndian ? layout.bytesPerSample - layout.bitsPerSample / 8 : layout.bitsPerSample / 8 - 1] = 0x80;
		for (size_t offset = 0; offset < blockBytes; offset += layout.bytesPerSample)
			CHECK(std::equal(one.begin(), one.end(), storage + offset));
		CHECK(scratch.front() == 0x59 && scratch.back() == 0x59);
		const auto saved = scratch;
		CHECK(!PAPCMCopyInputBlock(storage, blockBytes, source.data(), blockBytes + 1, 0));
		CHECK(scratch == saved);
	}
	CHECK(PAPCMCopyInputBlock(nullptr, 0, nullptr, 0, 0));
	CHECK(!PAPCMCopyInputBlock(nullptr, 4, nullptr, 4, 0));
	unsigned char floatHole[16];
	std::fill(floatHole, floatHole + sizeof(floatHole), 0xa5);
	CHECK(PAPCMCopyInputBlock(floatHole, sizeof(floatHole), nullptr, sizeof(floatHole), 0));
	CHECK(std::all_of(floatHole, floatHole + sizeof(floatHole), [](unsigned char byte) { return byte == 0; }));
}

int main()
{
	knownPatterns();
	layoutAndRejection();
	partitionMatrix();
	inputBlocks();
	std::printf("PASS PAPCM checks=%u; 480 rate/channel/layout/endian/block cases; no server or hardware measurement\n", checks);
	return 0;
}
