/* Declaration-only host compilation context for the actual CMTime sources.
 * No CF function is implemented. Uncalled dictionary sections are discarded by
 * the host linker; dictionary behavior is not tested in this lane. */
#ifndef MACLINX_TIME_HOST_CF_H
#define MACLINX_TIME_HOST_CF_H
#include <stddef.h>
#include <stdint.h>
#define CF_OPTIONS(type, name) type name; enum
#define CF_ENUM(type, name) type name; enum
#define CF_SWIFT_NAME(name)
#define CF_RETURNS_RETAINED
#define CFSTR(value) ((CFStringRef)(value))
typedef const void *CFTypeRef;
typedef const void *CFAllocatorRef;
typedef const void *CFStringRef;
typedef const void *CFDictionaryRef;
typedef const void *CFNumberRef;
typedef unsigned long CFTypeID;
typedef long CFIndex;
enum { kCFNumberSInt32Type = 3, kCFNumberSInt64Type = 4 };
/* These objects' sizes and representation are irrelevant to discarded code. */
extern const unsigned char kCFTypeDictionaryKeyCallBacks;
extern const unsigned char kCFTypeDictionaryValueCallBacks;
CFNumberRef CFNumberCreate(CFAllocatorRef, int, const void *);
unsigned char CFNumberGetValue(CFNumberRef, int, void *);
CFTypeID CFGetTypeID(CFTypeRef);
CFTypeID CFNumberGetTypeID(void);
CFTypeID CFDictionaryGetTypeID(void);
CFDictionaryRef CFDictionaryCreate(CFAllocatorRef, const void **, const void **,
    CFIndex, const void *, const void *);
const void *CFDictionaryGetValue(CFDictionaryRef, const void *);
void CFRelease(CFTypeRef);
#endif
