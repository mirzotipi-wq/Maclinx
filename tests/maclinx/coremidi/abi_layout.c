/* Independently compiled as C and C++ against the real source SDK.
 * Host compilation is useful but is not evidence of a Darwin ABI. */
#include <CoreMIDI/CoreMIDI.h>
#include <stddef.h>
#ifdef __cplusplus
#define ABI_ASSERT static_assert
#define ABI_ALIGN alignof
#else
#define ABI_ASSERT _Static_assert
#define ABI_ALIGN _Alignof
#endif

#if defined(__x86_64__)
ABI_ASSERT(sizeof(MIDIObjectRef) == 4, "MIDIObjectRef LP64 width");
ABI_ASSERT(sizeof(MIDITimeStamp) == 8, "timestamp width");
ABI_ASSERT(sizeof(ByteCount) == 8, "ByteCount LP64 width");
ABI_ASSERT(sizeof(ItemCount) == 8, "ItemCount LP64 width");
ABI_ASSERT(offsetof(MIDIPacket, timeStamp) == 0, "timestamp offset");
ABI_ASSERT(offsetof(MIDIPacket, length) == 8, "length offset");
ABI_ASSERT(offsetof(MIDIPacket, data) == 10, "payload offset");
ABI_ASSERT(sizeof(MIDIPacket) == 268, "packet fixed declaration size");
ABI_ASSERT(ABI_ALIGN(MIDIPacket) == 4, "packet alignment");
ABI_ASSERT(offsetof(MIDIPacketList, packet) == 4, "list payload offset");
ABI_ASSERT(sizeof(MIDIPacketList) == 272, "list fixed declaration size");
ABI_ASSERT(ABI_ALIGN(MIDIPacketList) == 4, "list alignment");
ABI_ASSERT(sizeof(MIDINotification) == 8, "notification header size");
ABI_ASSERT(offsetof(MIDISysexSendRequest, data) == 8, "sysex data pointer offset");
ABI_ASSERT(offsetof(MIDISysexSendRequest, completionProc) == 24, "sysex callback offset");
ABI_ASSERT(sizeof(MIDISysexSendRequest) == 40, "sysex request LP64 size");
#endif

/* Function-pointer assignments check C signatures without calling a framework. */
MIDIPacket *(*maclinx_packet_init_signature)(MIDIPacketList *) = MIDIPacketListInit;
MIDIPacket *(*maclinx_packet_add_signature)(MIDIPacketList *, ByteCount,
    MIDIPacket *, MIDITimeStamp, ByteCount, const Byte *) = MIDIPacketListAdd;
OSStatus (*maclinx_client_signature)(CFStringRef, MIDINotifyProc, void *, MIDIClientRef *) = MIDIClientCreate;
OSStatus (*maclinx_send_signature)(MIDIPortRef, MIDIEndpointRef, const MIDIPacketList *) = MIDISend;
ItemCount (*maclinx_count_signature)(void) = MIDIGetNumberOfSources;
