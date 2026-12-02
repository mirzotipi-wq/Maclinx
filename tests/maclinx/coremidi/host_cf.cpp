/* The only host substitution is CF string storage. Packet/routing/lifetime
 * behavior comes from src/frameworks/CoreMIDI/src/MIDI1.cpp unchanged. */
#include <CoreMIDI/MIDIServices.h>
#include <cstdlib>
#include <cstring>
#include <atomic>

static std::atomic<void (*)(const char *)> releaseHook{nullptr};
static std::atomic<bool> failNextCopy{false};

extern "C" {
void MXTestSetCFReleaseHook(void (*hook)(const char *)) { releaseHook.store(hook); }
void MXTestFailNextCFStringCopy() { failNextCopy.store(true); }
CFStringRef CFStringCreateCopy(CFAllocatorRef, CFStringRef value)
{
    if (failNextCopy.exchange(false)) return nullptr;
    if (!value) return nullptr;
    size_t bytes = std::strlen(value) + 1;
    char *copy = static_cast<char *>(std::malloc(bytes));
    if (copy) std::memcpy(copy, value, bytes);
    return copy;
}
void CFRelease(CFTypeRef value)
{
    auto hook = releaseHook.load();
    if (hook) hook(static_cast<const char *>(value));
    std::free(const_cast<void *>(value));
}
unsigned char CFEqual(CFTypeRef first, CFTypeRef second)
{
    return first && second && std::strcmp(static_cast<const char *>(first),
                                         static_cast<const char *>(second)) == 0;
}
const CFStringRef kMIDIPropertyName = CFSTR("name");
const CFStringRef kMIDIPropertyDisplayName = CFSTR("displayName");
const CFStringRef kMIDIPropertyUniqueID = CFSTR("uniqueID");
const CFStringRef kMIDIPropertyOffline = CFSTR("offline");
}
