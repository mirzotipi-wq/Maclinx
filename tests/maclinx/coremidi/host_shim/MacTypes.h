/* Test-only native type adapter. Real ABI checks use the Darling SDK instead. */
#ifndef MACLINX_MIDI_TEST_MACTYPES_H
#define MACLINX_MIDI_TEST_MACTYPES_H
#include <stdint.h>
typedef uint8_t Byte;
typedef uint8_t Boolean;
typedef uint16_t UInt16;
typedef uint32_t UInt32;
typedef uint64_t UInt64;
typedef int32_t SInt32;
typedef int32_t OSStatus;
typedef unsigned long ByteCount;
typedef unsigned long ItemCount;
#endif
