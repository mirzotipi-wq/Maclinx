/* Original public MIDI 1 interface declarations for Darling.
 * ABI provenance: tests/maclinx/coremidi/README.md. */
#ifndef DARLING_COREMIDI_MIDI1_H
#define DARLING_COREMIDI_MIDI1_H

#include <MacTypes.h>
#include <CoreFoundation/CoreFoundation.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if __LP64__
typedef UInt32 MIDIObjectRef;
typedef MIDIObjectRef MIDIClientRef;
typedef MIDIObjectRef MIDIPortRef;
typedef MIDIObjectRef MIDIEndpointRef;
typedef MIDIObjectRef MIDIDeviceRef;
typedef MIDIObjectRef MIDIEntityRef;
#else
typedef void *MIDIObjectRef;
typedef struct OpaqueMIDIClient *MIDIClientRef;
typedef struct OpaqueMIDIPort *MIDIPortRef;
typedef struct OpaqueMIDIEndpoint *MIDIEndpointRef;
typedef struct OpaqueMIDIDevice *MIDIDeviceRef;
typedef struct OpaqueMIDIEntity *MIDIEntityRef;
#endif
typedef UInt64 MIDITimeStamp;
typedef SInt32 MIDIUniqueID;

enum {
    kMIDIInvalidClient = -10830,
    kMIDIInvalidPort = -10831,
    kMIDIWrongEndpointType = -10832,
    kMIDINoConnection = -10833,
    kMIDIUnknownEndpoint = -10834,
    kMIDIUnknownProperty = -10835,
    kMIDIWrongPropertyType = -10836,
    kMIDINoCurrentSetup = -10837,
    kMIDIMessageSendErr = -10838,
    kMIDIServerStartErr = -10839,
    kMIDISetupFormatErr = -10840,
    kMIDIWrongThread = -10841,
    kMIDIObjectNotFound = -10842,
    kMIDIIDNotUnique = -10843,
    kMIDINotPermitted = -10844,
    kMIDIInvalidUniqueID = 0
};

#pragma pack(push, 4)
typedef struct MIDIPacket {
    MIDITimeStamp timeStamp;
    UInt16 length;
    Byte data[256];
} MIDIPacket;
typedef struct MIDIPacketList {
    UInt32 numPackets;
    MIDIPacket packet[1];
} MIDIPacketList;
#pragma pack(pop)

typedef enum MIDINotificationMessageID {
    kMIDIMsgSetupChanged = 1,
    kMIDIMsgObjectAdded = 2,
    kMIDIMsgObjectRemoved = 3,
    kMIDIMsgPropertyChanged = 4,
    kMIDIMsgThruConnectionsChanged = 5,
    kMIDIMsgSerialPortOwnerChanged = 6,
    kMIDIMsgIOError = 7
} MIDINotificationMessageID;
typedef struct MIDINotification {
    MIDINotificationMessageID messageID;
    UInt32 messageSize;
} MIDINotification;
typedef void (*MIDINotifyProc)(const MIDINotification *, void *);
typedef void (*MIDIReadProc)(const MIDIPacketList *, void *, void *);

typedef struct MIDISysexSendRequest MIDISysexSendRequest;
typedef void (*MIDICompletionProc)(MIDISysexSendRequest *);
struct MIDISysexSendRequest {
    MIDIEndpointRef destination;
    const Byte *data;
    UInt32 bytesToSend;
    Boolean complete;
    Byte reserved[3];
    MIDICompletionProc completionProc;
    void *completionRefCon;
};

/* Intel packets are byte-contiguous, including unaligned packet addresses.
 * Do not dereference a potentially unaligned MIDIPacket to read its length. */
#if !defined(__i386__) && !defined(__x86_64__) && !defined(__arm__)
__attribute__((unavailable("MIDIPacketNext ABI is not qualified for this architecture")))
#endif
static inline MIDIPacket *MIDIPacketNext(const MIDIPacket *packet)
{
    UInt16 length;
    const unsigned char *bytes = (const unsigned char *)packet;
    __builtin_memcpy(&length, bytes + offsetof(MIDIPacket, length), sizeof(length));
    uintptr_t next = (uintptr_t)bytes + offsetof(MIDIPacket, data) + length;
#if defined(__arm__)
    /* The public legacy ARM interface requires four-byte packet alignment. */
    next = (next + 3U) & ~(uintptr_t)3U;
#endif
    return (MIDIPacket *)next;
}

MIDIPacket *MIDIPacketListInit(MIDIPacketList *list);
MIDIPacket *MIDIPacketListAdd(MIDIPacketList *list, ByteCount listSize,
    MIDIPacket *current, MIDITimeStamp time, ByteCount dataSize, const Byte *data);
OSStatus MIDIClientCreate(CFStringRef name, MIDINotifyProc notify,
    void *notifyRefCon, MIDIClientRef *client);
OSStatus MIDIClientDispose(MIDIClientRef client);
OSStatus MIDIInputPortCreate(MIDIClientRef client, CFStringRef name,
    MIDIReadProc read, void *readRefCon, MIDIPortRef *port);
OSStatus MIDIOutputPortCreate(MIDIClientRef client, CFStringRef name, MIDIPortRef *port);
OSStatus MIDIPortDispose(MIDIPortRef port);
OSStatus MIDIPortConnectSource(MIDIPortRef port, MIDIEndpointRef source, void *connectionRefCon);
OSStatus MIDIPortDisconnectSource(MIDIPortRef port, MIDIEndpointRef source);
OSStatus MIDISourceCreate(MIDIClientRef client, CFStringRef name, MIDIEndpointRef *source);
OSStatus MIDIDestinationCreate(MIDIClientRef client, CFStringRef name,
    MIDIReadProc read, void *readRefCon, MIDIEndpointRef *destination);
OSStatus MIDIEndpointDispose(MIDIEndpointRef endpoint);
OSStatus MIDIEndpointGetEntity(MIDIEndpointRef endpoint, MIDIEntityRef *entity);
OSStatus MIDIEndpointSetRefCons(MIDIEndpointRef endpoint, void *ref1, void *ref2);
OSStatus MIDIEndpointGetRefCons(MIDIEndpointRef endpoint, void **ref1, void **ref2);
ItemCount MIDIGetNumberOfSources(void);
ItemCount MIDIGetNumberOfDestinations(void);
MIDIEndpointRef MIDIGetSource(ItemCount index);
MIDIEndpointRef MIDIGetDestination(ItemCount index);
ItemCount MIDIGetNumberOfDevices(void);
ItemCount MIDIGetNumberOfExternalDevices(void);
MIDIDeviceRef MIDIGetDevice(ItemCount index);
MIDIDeviceRef MIDIGetExternalDevice(ItemCount index);
OSStatus MIDISend(MIDIPortRef port, MIDIEndpointRef destination, const MIDIPacketList *packets);
OSStatus MIDIReceived(MIDIEndpointRef source, const MIDIPacketList *packets);
OSStatus MIDIFlushOutput(MIDIEndpointRef destination);
OSStatus MIDIRestart(void);
OSStatus MIDISendSysex(MIDISysexSendRequest *request);
OSStatus MIDIObjectGetStringProperty(MIDIObjectRef object, CFStringRef property, CFStringRef *value);
OSStatus MIDIObjectGetIntegerProperty(MIDIObjectRef object, CFStringRef property, SInt32 *value);
OSStatus MIDIObjectSetStringProperty(MIDIObjectRef object, CFStringRef property, CFStringRef value);
OSStatus MIDIObjectSetIntegerProperty(MIDIObjectRef object, CFStringRef property, SInt32 value);

#ifdef __BLOCKS__
typedef void (^MIDINotifyBlock)(const MIDINotification *);
typedef void (^MIDIReadBlock)(const MIDIPacketList *, void *);
OSStatus MIDIClientCreateWithBlock(CFStringRef name, MIDIClientRef *client, MIDINotifyBlock notify);
OSStatus MIDIInputPortCreateWithBlock(MIDIClientRef client, CFStringRef name,
    MIDIPortRef *port, MIDIReadBlock read);
OSStatus MIDIDestinationCreateWithBlock(MIDIClientRef client, CFStringRef name,
    MIDIEndpointRef *destination, MIDIReadBlock read);
#endif

#ifdef __cplusplus
}
#endif
#endif
