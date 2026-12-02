/* Test-only CF string adapter, never included by a Darwin framework build.
 * It permits execution of the actual MIDI router without a host CF framework. */
#ifndef MACLINX_MIDI_TEST_CF_H
#define MACLINX_MIDI_TEST_CF_H
#include <stddef.h>
#define API_AVAILABLE(...)
#define CFSTR(value) (value)
typedef const char *CFStringRef;
typedef const void *CFTypeRef;
typedef const void *CFAllocatorRef;
#define kCFAllocatorDefault ((CFAllocatorRef)0)
#ifdef __cplusplus
extern "C" {
#endif
CFStringRef CFStringCreateCopy(CFAllocatorRef, CFStringRef);
void CFRelease(CFTypeRef);
unsigned char CFEqual(CFTypeRef, CFTypeRef);
void MXTestSetCFReleaseHook(void (*)(const char *));
void MXTestFailNextCFStringCopy(void);
#ifdef __cplusplus
}
#endif
#endif
