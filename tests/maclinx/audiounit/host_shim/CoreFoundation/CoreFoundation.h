/* Declaration-only CF boundary for native execution; not an ABI replacement. */
#pragma once
#include <MacTypes.h>
typedef long CFIndex;
typedef unsigned long CFTypeID;
typedef UInt32 CFStringEncoding;
struct HostCFObject;
typedef const HostCFObject* CFTypeRef;
typedef const HostCFObject* CFStringRef;
typedef const HostCFObject* CFArrayRef;
typedef const HostCFObject* CFDictionaryRef;
typedef const HostCFObject* CFNumberRef;
typedef const HostCFObject* CFBooleanRef;
typedef const HostCFObject* CFURLRef;
typedef HostCFObject* CFBundleRef;
typedef const void* CFAllocatorRef;
struct CFRange { CFIndex location, length; };
inline CFRange CFRangeMake(CFIndex start, CFIndex length) { return {start, length}; }
enum { kCFStringEncodingUTF8 = 0x08000100, kCFStringEncodingMacRoman = 0,
       kCFURLPOSIXPathStyle = 0, kCFNumberSInt32Type = 3 };
extern "C" {
CFStringRef HostCFConstant(const char*);
CFTypeID CFGetTypeID(CFTypeRef);
CFTypeID CFStringGetTypeID(void);
CFTypeID CFArrayGetTypeID(void);
CFTypeID CFDictionaryGetTypeID(void);
CFTypeID CFNumberGetTypeID(void);
CFIndex CFStringGetLength(CFStringRef);
CFIndex CFStringGetBytes(CFStringRef, CFRange, CFStringEncoding, UInt8, Boolean, UInt8*, CFIndex, CFIndex*);
CFStringRef CFStringCreateWithCString(CFAllocatorRef, const char*, CFStringEncoding);
CFStringRef CFStringCreateWithBytes(CFAllocatorRef, const UInt8*, CFIndex, CFStringEncoding, Boolean);
CFStringRef CFStringCreateWithPascalString(CFAllocatorRef, ConstStr255Param, CFStringEncoding);
CFURLRef CFURLCreateWithFileSystemPath(CFAllocatorRef, CFStringRef, int, Boolean);
CFStringRef CFURLCopyFileSystemPath(CFURLRef, int);
CFArrayRef CFBundleCreateBundlesFromDirectory(CFAllocatorRef, CFURLRef, CFStringRef);
CFBundleRef CFBundleCreate(CFAllocatorRef, CFURLRef);
CFDictionaryRef CFBundleGetInfoDictionary(CFBundleRef);
CFURLRef CFBundleCopyBundleURL(CFBundleRef);
void* CFBundleGetFunctionPointerForName(CFBundleRef, CFStringRef);
CFIndex CFArrayGetCount(CFArrayRef);
const void* CFArrayGetValueAtIndex(CFArrayRef, CFIndex);
const void* CFDictionaryGetValue(CFDictionaryRef, const void*);
Boolean CFNumberGetValue(CFNumberRef, int, void*);
void CFRelease(CFTypeRef);
extern const CFBooleanRef kCFBooleanTrue, kCFBooleanFalse;
}
#define CFSTR(value) HostCFConstant(value)
#define CF_OPTIONS(type, name) type name; enum
#define CF_ENUM(type, name) type name; enum
#define API_AVAILABLE(...)
#define CF_AVAILABLE(...)
#define CF_AVAILABLE_MAC(...)
