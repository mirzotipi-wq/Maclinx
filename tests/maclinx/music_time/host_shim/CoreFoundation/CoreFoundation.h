// Linux declaration boundary only. No CoreFoundation implementation is provided.
#pragma once
#include <cstdint>
using UInt8 = uint8_t;
using UInt16 = uint16_t;
using UInt32 = uint32_t;
using UInt64 = uint64_t;
using SInt16 = int16_t;
using SInt32 = int32_t;
using OSStatus = int32_t;
using Boolean = uint8_t;
using Byte = uint8_t;
using SignedByte = int8_t;
using Float32 = float;
using Float64 = double;
using CFPropertyListRef = const void*;
#define MUSIC_HOST_ENUM_1(type) enum : type
#define MUSIC_HOST_ENUM_2(type, name) type name; enum : type
#define MUSIC_HOST_ENUM_SELECT(_1, _2, name, ...) name
#define CF_ENUM(...) MUSIC_HOST_ENUM_SELECT(__VA_ARGS__, MUSIC_HOST_ENUM_2, MUSIC_HOST_ENUM_1)(__VA_ARGS__)
#define CF_OPTIONS(type, name) MUSIC_HOST_ENUM_2(type, name)
#define CF_INLINE static inline
extern "C" const void* CFRetain(const void*);
extern "C" void CFRelease(const void*);
