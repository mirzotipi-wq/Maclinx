// Native-only platform adapters. No component registry or selector is emulated.
// Directory scans produce an explicit empty result. Unsupported metadata,
// bundle loading and Carbon resource/lifecycle paths abort if accidentally used.
#include "host_platform.h"
#include <CoreFoundation/CoreFoundation.h>
#include <CarbonCore/MacMemory.h>
#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>

struct HostCFObject { unsigned kind; bool owned; std::string bytes; };
static const HostCFObject trueValue{5, false, "1"}, falseValue{5, false, "0"};
const CFBooleanRef kCFBooleanTrue = &trueValue, kCFBooleanFalse = &falseValue;
HostPlatformObservations& hostPlatform() { static HostPlatformObservations value; return value; }
[[noreturn]] static void unavailable(const char* name) {
    std::fprintf(stderr, "FAIL host platform boundary unexpectedly entered: %s\n", name);
    std::abort();
}
extern "C" {
CFStringRef HostCFConstant(const char* text) {
    static std::mutex mutex;
    static std::map<std::string, std::unique_ptr<HostCFObject>> constants;
    std::lock_guard<std::mutex> lock(mutex);
    auto& value = constants[text];
    if (!value) value = std::make_unique<HostCFObject>(HostCFObject{1, false, text});
    return value.get();
}
CFTypeID CFGetTypeID(CFTypeRef value) { return value ? value->kind : 0; }
CFTypeID CFStringGetTypeID() { return 1; }
CFTypeID CFArrayGetTypeID() { return 2; }
CFTypeID CFDictionaryGetTypeID() { return 3; }
CFTypeID CFNumberGetTypeID() { return 4; }
CFIndex CFStringGetLength(CFStringRef value) { return value->bytes.size(); }
CFIndex CFStringGetBytes(CFStringRef value, CFRange range, CFStringEncoding encoding,
    UInt8, Boolean, UInt8* output, CFIndex capacity, CFIndex* used) {
    // This lane deliberately uses ASCII names. Unicode CF semantics belong to
    // the unchanged guest fixture and must not be inferred from this adapter.
    if (encoding != kCFStringEncodingUTF8 || range.location < 0 || range.length < 0
        || size_t(range.location + range.length) > value->bytes.size()) unavailable("CFStringGetBytes range");
    for (unsigned char c : value->bytes) if (c >= 128) unavailable("non-ASCII host CF string");
    CFIndex length = output ? std::min(capacity, range.length) : range.length;
    if (output) std::memcpy(output, value->bytes.data() + range.location, length);
    if (used) *used = length;
    return length;
}
CFStringRef CFStringCreateWithCString(CFAllocatorRef, const char* text, CFStringEncoding) {
    return new HostCFObject{1, true, text};
}
CFStringRef CFStringCreateWithBytes(CFAllocatorRef, const UInt8* bytes, CFIndex count, CFStringEncoding, Boolean) {
    return new HostCFObject{1, true, std::string(reinterpret_cast<const char*>(bytes), count)};
}
void CFRelease(CFTypeRef value) { if (value && value->owned) delete value; }
CFURLRef CFURLCreateWithFileSystemPath(CFAllocatorRef, CFStringRef path, int, Boolean) {
    return new HostCFObject{6, true, path->bytes};
}
CFArrayRef CFBundleCreateBundlesFromDirectory(CFAllocatorRef, CFURLRef, CFStringRef) {
    ++hostPlatform().scans;
    return nullptr; // No host or guest filesystem discovery in this lane.
}
CFStringRef CFStringCreateWithPascalString(CFAllocatorRef, ConstStr255Param, CFStringEncoding) { unavailable(__func__); }
CFStringRef CFURLCopyFileSystemPath(CFURLRef, int) { unavailable(__func__); }
CFBundleRef CFBundleCreate(CFAllocatorRef, CFURLRef) { unavailable(__func__); }
CFDictionaryRef CFBundleGetInfoDictionary(CFBundleRef) { unavailable(__func__); }
CFURLRef CFBundleCopyBundleURL(CFBundleRef) { unavailable(__func__); }
void* CFBundleGetFunctionPointerForName(CFBundleRef, CFStringRef) { unavailable(__func__); }
CFIndex CFArrayGetCount(CFArrayRef) { unavailable(__func__); }
const void* CFArrayGetValueAtIndex(CFArrayRef, CFIndex) { unavailable(__func__); }
const void* CFDictionaryGetValue(CFDictionaryRef, const void*) { unavailable(__func__); }
Boolean CFNumberGetValue(CFNumberRef, int, void*) { unavailable(__func__); }
Component FindNextComponent(Component, ComponentDescription*) { ++hostPlatform().carbonEnumerations; return nullptr; }
ComponentResult CallComponentDispatch(ComponentParameters* parameters) {
    auto& observed = hostPlatform();
    ++observed.legacyCalls;
    observed.selector = parameters->what;
    observed.flags = parameters->flags;
    observed.paramSize = parameters->paramSize;
    if (parameters->paramSize > sizeof(observed.params)) unavailable("Carbon parameter size");
    std::memcpy(observed.params, parameters->params, parameters->paramSize);
    return -23801;
}
OSErr GetComponentInfo(Component, ComponentDescription*, Handle, Handle, Handle) { unavailable(__func__); }
OSErr OpenAComponentResFile(Component, ResFileRefNum*) { unavailable(__func__); }
OSErr CloseComponentResFile(ResFileRefNum) { unavailable(__func__); }
OSErr OpenAComponent(Component, ComponentInstance*) { unavailable(__func__); }
OSErr CloseComponent(ComponentInstance) { unavailable(__func__); }
Component GetComponentIDFromComponentInstance(ComponentInstance) { unavailable(__func__); }
ComponentResult CallComponentCanDo(ComponentInstance, SInt16) { unavailable(__func__); }
ResFileRefNum CurResFile() { unavailable(__func__); }
void UseResFile(ResFileRefNum) { unavailable(__func__); }
ResourceCount Count1Resources(OSType) { unavailable(__func__); }
Handle Get1IndResource(OSType, SInt16) { unavailable(__func__); }
Handle NewEmptyHandle() { unavailable(__func__); }
void DisposeHandle(Handle) { unavailable(__func__); }
Size GetHandleSize(Handle) { unavailable(__func__); }
}
void AUListenersForgetUnit(AudioUnit unit) {
    ++hostPlatform().listenerDetachments;
    hostPlatform().lastDetached = unit;
}
