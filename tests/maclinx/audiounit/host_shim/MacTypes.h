/* Linux declarations only. AudioUnit interfaces come from production headers. */
#pragma once
#include <stdint.h>
#include <stddef.h>
typedef uint8_t UInt8, Boolean;
typedef uint16_t UInt16, UniChar;
typedef uint32_t UInt32, OSType;
typedef uint64_t UInt64;
typedef int8_t SInt8;
typedef int16_t SInt16, OSErr;
typedef int32_t SInt32, OSStatus, Fixed;
typedef int64_t SInt64;
typedef float Float32;
typedef double Float64;
typedef long Size;
typedef char* Ptr;
typedef char** Handle;
typedef const unsigned char* ConstStr255Param;
enum { noErr = 0 };
