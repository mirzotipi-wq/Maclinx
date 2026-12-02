/* Original process-local MIDI 1 implementation. Public-contract provenance and
 * explicit transport/scheduling limits: tests/maclinx/coremidi/README.md. */
#include <CoreMIDI/MIDIServices.h>

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <system_error>
#include <thread>
#include <vector>

namespace {
#if defined(__i386__) || defined(__x86_64__)
constexpr bool supportedArchitecture = true;
#else
constexpr bool supportedArchitecture = false;
#endif
constexpr OSStatus parameterError = -50;
constexpr OSStatus memoryError = -108;
constexpr OSStatus unsupported = -4;
constexpr size_t listHeader = offsetof(MIDIPacketList, packet);
constexpr size_t packetHeader = offsetof(MIDIPacket, data);
constexpr size_t maxListBytes = 65536;
constexpr size_t maxObjects = 1024;
constexpr size_t maxConnections = 4096;
constexpr size_t maxDeliveries = 1024;
constexpr size_t maxQueuedBytes = 4 * 1024 * 1024;

static_assert(listHeader == 4 && packetHeader == 10, "legacy MIDI packet offsets");
static_assert(sizeof(MIDIPacket) == 268 && alignof(MIDIPacket) == 4, "legacy packet ABI");
static_assert(sizeof(MIDIPacketList) == 272, "legacy packet list ABI");
#if __LP64__
static_assert(sizeof(MIDIObjectRef) == 4, "LP64 MIDI handles are UInt32");
#endif

template<class T> T load(const void *address)
{
    T value;
    std::memcpy(&value, address, sizeof(value));
    return value;
}
template<class T> void store(void *address, T value)
{
    std::memcpy(address, &value, sizeof(value));
}
using Id = uintptr_t;
template<class Ref> Id id(Ref value) { return (uintptr_t)value; }
template<class Ref> Ref ref(Id value) { return (Ref)value; }

enum class Kind { client, input, output, source, destination };
bool endpoint(Kind kind) { return kind == Kind::source || kind == Kind::destination; }
bool port(Kind kind) { return kind == Kind::input || kind == Kind::output; }

struct Name {
    CFStringRef value;
    explicit Name(CFStringRef label) : value(CFStringCreateCopy(kCFAllocatorDefault, label)) {}
    ~Name() { if (value) CFRelease(value); }
};
struct Object {
    Kind kind;
    Id id = 0, client = 0;
    std::shared_ptr<Name> name;
    MIDIReadProc read;
    void *readContext;
    void *ref1 = nullptr, *ref2 = nullptr;
    bool live = true;
    size_t active = 0;
    Object(Kind type, CFStringRef label, MIDIReadProc callback, void *context)
        : kind(type), name(std::make_shared<Name>(label)),
          read(callback), readContext(context) {}
};
struct Connection {
    std::shared_ptr<Object> input, source;
    void *context;
    bool live = true;
    size_t active = 0;
};
using PacketBytes = std::vector<unsigned char>;
struct Delivery {
    std::shared_ptr<Object> receiver;
    std::shared_ptr<Connection> connection;
    std::shared_ptr<PacketBytes> bytes;
};

/* Send/Received have no caller-buffer-size parameter. As required by their C
 * contract, callers must supply a readable, complete packet list. This checks
 * all arithmetic against the documented list limit; it cannot validate a raw
 * pointer's allocation extent. No unaligned typed packet dereferences occur. */
OSStatus copyPackets(const MIDIPacketList *packets, bool output,
                     std::shared_ptr<PacketBytes>& result)
{
    if (!packets) return parameterError;
    const auto *bytes = reinterpret_cast<const unsigned char *>(packets);
    UInt32 count = load<UInt32>(bytes);
    if (count > (maxListBytes - listHeader) / packetHeader) return parameterError;
    size_t offset = listHeader;
    MIDITimeStamp previous = 0;
    for (UInt32 i = 0; i < count; ++i) {
        if (offset > maxListBytes - packetHeader) return parameterError;
        MIDITimeStamp time = load<MIDITimeStamp>(bytes + offset);
        UInt16 length = load<UInt16>(bytes + offset + offsetof(MIDIPacket, length));
        if (length > maxListBytes - offset - packetHeader || (i && time < previous))
            return parameterError;
        if (output && time != 0) return unsupported;
        previous = time;
        offset += packetHeader + length;
    }
    result = std::make_shared<PacketBytes>(bytes, bytes + offset);
    return 0;
}

class Router {
    std::mutex mutex;
    std::condition_variable changed;
    std::map<Id, std::shared_ptr<Object>> objects;
    std::list<std::shared_ptr<Connection>> connections;
    std::list<Delivery> deliveries;
    size_t queuedBytes = 0;
    Id nextId = 1;
    bool stopping = false;
    std::thread worker;

    std::shared_ptr<Object> lookup(Id object)
    {
        auto found = objects.find(object);
        return found == objects.end() ? nullptr : found->second;
    }

    static bool deliverable(const Delivery& delivery)
    {
        return delivery.receiver->live && (!delivery.connection ||
            (delivery.connection->live && delivery.connection->source->live));
    }

    template<class Predicate>
    void retireDeliveries(std::list<Delivery>& retired, Predicate predicate)
    {
        for (auto it = deliveries.begin(); it != deliveries.end();) {
            auto current = it++;
            if (predicate(*current)) {
                queuedBytes -= current->bytes->size();
                retired.splice(retired.end(), deliveries, current);
            }
        }
    }

    void receive()
    {
        for (;;) {
            std::list<Delivery> selected;
            bool invoke = false;
            {
                std::unique_lock<std::mutex> lock(mutex);
                changed.wait(lock, [&] { return stopping || !deliveries.empty(); });
                if (stopping) return;
                selected.splice(selected.end(), deliveries, deliveries.begin());
                auto& delivery = selected.front();
                queuedBytes -= delivery.bytes->size();
                invoke = deliverable(delivery);
                if (invoke) {
                    ++delivery.receiver->active;
                    if (delivery.connection) ++delivery.connection->active;
                }
            }
            auto& delivery = selected.front();
            if (invoke) {
                /* The C callback must not throw. Still retire its active slot
                 * if a C++ client violates that contract. */
                try {
                    delivery.receiver->read(
                        reinterpret_cast<const MIDIPacketList *>(delivery.bytes->data()),
                        delivery.receiver->readContext,
                        delivery.connection ? delivery.connection->context : nullptr);
                } catch (...) {}
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    --delivery.receiver->active;
                    if (delivery.connection) --delivery.connection->active;
                }
                changed.notify_all();
            }
            /* Packet, connection and CF-name owners are destroyed unlocked. */
        }
    }

public:
    Router() : worker([this] { receive(); }) {}
    ~Router()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
        }
        changed.notify_all();
        worker.join();
        /* Members release owners only after the worker has stopped. */
    }

    OSStatus create(Kind kind, Id client, CFStringRef name, MIDIReadProc read,
                    void *context, Id& created)
    {
        if (!name || ((kind == Kind::input || kind == Kind::destination) && !read))
            return parameterError;
        auto object = std::make_shared<Object>(kind, name, read, context);
        if (!object->name->value) return memoryError;
        std::lock_guard<std::mutex> lock(mutex);
        if (kind != Kind::client) {
            auto owner = lookup(client);
            if (!owner || owner->kind != Kind::client) return kMIDIInvalidClient;
        }
        if (objects.size() >= maxObjects || nextId > INT32_MAX) return memoryError;
        object->id = nextId;
        object->client = client;
        objects.emplace(nextId, object);
        created = nextId++;
        return 0;
    }

    OSStatus dispose(Id value, Kind expected)
    {
        /* Node extraction/splicing needs no allocation and keeps every final
         * release outside mutex, including CFRelease in Object's destructor. */
        std::map<Id, std::shared_ptr<Object>> retiredObjects;
        std::list<std::shared_ptr<Connection>> retiredConnections;
        std::list<Delivery> retiredDeliveries;
        std::unique_lock<std::mutex> lock(mutex);
        auto found = objects.find(value);
        OSStatus invalid = expected == Kind::client ? kMIDIInvalidClient :
            expected == Kind::input ? kMIDIInvalidPort : kMIDIUnknownEndpoint;
        if (found == objects.end()) return invalid;
        Kind actual = found->second->kind;
        if ((expected == Kind::client && actual != Kind::client) ||
            (expected == Kind::input && !port(actual)) ||
            (expected == Kind::source && !endpoint(actual))) return invalid;
        for (auto it = objects.begin(); it != objects.end();) {
            auto current = it++;
            if (current->first == value ||
                (expected == Kind::client && current->second->client == value)) {
                current->second->live = false;
                retiredObjects.insert(objects.extract(current));
            }
        }
        for (auto it = connections.begin(); it != connections.end();) {
            auto current = it++;
            if (!(*current)->input->live || !(*current)->source->live) {
                (*current)->live = false;
                retiredConnections.splice(retiredConnections.end(), connections, current);
            }
        }
        retireDeliveries(retiredDeliveries, [](const Delivery& d) { return !deliverable(d); });
        if (std::this_thread::get_id() != worker.get_id()) {
            changed.wait(lock, [&] {
                for (const auto& entry : retiredObjects) if (entry.second->active) return false;
                for (const auto& connection : retiredConnections) if (connection->active) return false;
                return true;
            });
        }
        return 0;
    }

    OSStatus connect(Id input, Id source, void *context)
    {
        auto connection = std::make_shared<Connection>();
        std::lock_guard<std::mutex> lock(mutex);
        connection->input = lookup(input);
        connection->source = lookup(source);
        if (!connection->input || connection->input->kind != Kind::input) return kMIDIInvalidPort;
        if (!connection->source || !endpoint(connection->source->kind)) return kMIDIUnknownEndpoint;
        if (connection->source->kind != Kind::source) return kMIDIWrongEndpointType;
        for (const auto& existing : connections)
            if (existing->input->id == input && existing->source->id == source) return parameterError;
        if (connections.size() >= maxConnections) return memoryError;
        connection->context = context;
        connections.push_back(connection);
        return 0;
    }

    OSStatus disconnect(Id input, Id source)
    {
        std::list<std::shared_ptr<Connection>> retired;
        std::list<Delivery> retiredPackets;
        std::unique_lock<std::mutex> lock(mutex);
        auto in = lookup(input), from = lookup(source);
        if (!in || in->kind != Kind::input) return kMIDIInvalidPort;
        if (!from || !endpoint(from->kind)) return kMIDIUnknownEndpoint;
        if (from->kind != Kind::source) return kMIDIWrongEndpointType;
        auto found = std::find_if(connections.begin(), connections.end(), [&](const auto& entry) {
            return entry->input->id == input && entry->source->id == source;
        });
        if (found == connections.end()) return kMIDINoConnection;
        (*found)->live = false;
        retired.splice(retired.end(), connections, found);
        retireDeliveries(retiredPackets, [](const Delivery& d) { return !deliverable(d); });
        if (std::this_thread::get_id() != worker.get_id())
            changed.wait(lock, [&] { return retired.front()->active == 0; });
        return 0;
    }

    OSStatus send(Id output, Id endpointId, const MIDIPacketList *packets, bool incoming)
    {
        std::shared_ptr<PacketBytes> bytes;
        OSStatus status = copyPackets(packets, !incoming, bytes);
        if (status) return status;
        std::list<Delivery> staged;
        std::lock_guard<std::mutex> lock(mutex);
        auto end = lookup(endpointId);
        if (!incoming) {
            auto out = lookup(output);
            if (!out || out->kind != Kind::output) return kMIDIInvalidPort;
        }
        if (!end || !endpoint(end->kind)) return kMIDIUnknownEndpoint;
        if (end->kind != (incoming ? Kind::source : Kind::destination)) return kMIDIWrongEndpointType;
        if (load<UInt32>(bytes->data()) == 0) return 0;
        if (incoming) {
            for (const auto& connection : connections)
                if (connection->source == end)
                    staged.push_back({connection->input, connection, bytes});
        } else {
            staged.push_back({end, nullptr, bytes});
        }
        if (staged.size() > maxDeliveries - deliveries.size() ||
            staged.size() > (maxQueuedBytes - queuedBytes) / bytes->size()) return memoryError;
        queuedBytes += staged.size() * bytes->size();
        deliveries.splice(deliveries.end(), staged);
        changed.notify_all();
        return 0;
    }

    ItemCount count(Kind kind)
    {
        std::lock_guard<std::mutex> lock(mutex);
        ItemCount count = 0;
        for (const auto& entry : objects) if (entry.second->kind == kind) ++count;
        return count;
    }
    Id at(Kind kind, ItemCount index)
    {
        std::lock_guard<std::mutex> lock(mutex);
        for (const auto& entry : objects)
            if (entry.second->kind == kind && index-- == 0) return entry.first;
        return 0;
    }
    std::shared_ptr<Object> object(Id value)
    {
        std::lock_guard<std::mutex> lock(mutex);
        return lookup(value);
    }
    std::shared_ptr<Name> name(Id value)
    {
        std::lock_guard<std::mutex> lock(mutex);
        auto object = lookup(value);
        return object ? object->name : nullptr;
    }
    OSStatus rename(Id value, std::shared_ptr<Name> replacement)
    {
        // The old CF owner retires after this lock, allowing CF finalizer reentry.
        std::lock_guard<std::mutex> lock(mutex);
        auto object = lookup(value);
        if (!object) return kMIDIObjectNotFound;
        if (!endpoint(object->kind)) return unsupported;
        object->name.swap(replacement);
        return 0;
    }
    OSStatus refcons(Id value, void **first, void **second, bool set)
    {
        std::lock_guard<std::mutex> lock(mutex);
        auto object = lookup(value);
        if (!object || !endpoint(object->kind)) return kMIDIUnknownEndpoint;
        if (set) { object->ref1 = *first; object->ref2 = *second; }
        else { if (first) *first = object->ref1; if (second) *second = object->ref2; }
        return 0;
    }
    OSStatus flush(Id destination)
    {
        std::list<Delivery> retired;
        std::lock_guard<std::mutex> lock(mutex);
        if (destination) {
            auto object = lookup(destination);
            if (!object || !endpoint(object->kind)) return kMIDIUnknownEndpoint;
            if (object->kind != Kind::destination) return kMIDIWrongEndpointType;
        }
        retireDeliveries(retired, [&](const Delivery& d) {
            return !d.connection && (!destination || d.receiver->id == destination);
        });
        return 0;
    }
};

Router& router() { static Router instance; return instance; }
template<class Function> OSStatus statusCall(Function function)
{
    if (!supportedArchitecture) return unsupported;
    try { return function(); }
    catch (const std::bad_alloc&) { return memoryError; }
    catch (const std::system_error&) { return kMIDIServerStartErr; }
}
template<class Ref> OSStatus create(Kind kind, Id client, CFStringRef name,
                                  MIDIReadProc callback, void *context, Ref *out)
{
    if (!out) return parameterError;
    *out = ref<Ref>(0);
    return statusCall([&] {
        Id value = 0;
        OSStatus status = router().create(kind, client, name, callback, context, value);
        if (!status) *out = ref<Ref>(value);
        return status;
    });
}
bool nameProperty(CFStringRef key)
{
    return CFEqual(key, kMIDIPropertyName) || CFEqual(key, kMIDIPropertyDisplayName);
}
bool integerProperty(CFStringRef key)
{
    return CFEqual(key, kMIDIPropertyUniqueID) || CFEqual(key, kMIDIPropertyOffline);
}
} // namespace

extern "C" {
MIDIPacket *MIDIPacketListInit(MIDIPacketList *list)
{
    if (!supportedArchitecture || !list) return nullptr;
    auto *bytes = reinterpret_cast<unsigned char *>(list);
    store<UInt32>(bytes, 0);
    return reinterpret_cast<MIDIPacket *>(bytes + listHeader);
}

MIDIPacket *MIDIPacketListAdd(MIDIPacketList *list, ByteCount listSize,
    MIDIPacket *current, MIDITimeStamp time, ByteCount dataSize, const Byte *data)
{
    if (!supportedArchitecture || !list || !current || (dataSize && !data)) return nullptr;
    size_t capacity = std::min<size_t>(listSize, maxListBytes);
    if (capacity < listHeader || dataSize > UINT16_MAX) return nullptr;
    auto *bytes = reinterpret_cast<unsigned char *>(list);
    UInt32 count = load<UInt32>(bytes);
    if (count > (capacity - listHeader) / packetHeader) return nullptr;
    size_t offset = listHeader, last = listHeader;
    MIDITimeStamp previous = 0;
    for (UInt32 i = 0; i < count; ++i) {
        if (offset > capacity || capacity - offset < packetHeader) return nullptr;
        UInt16 length = load<UInt16>(bytes + offset + offsetof(MIDIPacket, length));
        MIDITimeStamp stamp = load<MIDITimeStamp>(bytes + offset);
        if (length > capacity - offset - packetHeader || (i && stamp < previous)) return nullptr;
        previous = stamp;
        last = offset;
        offset += packetHeader + length;
    }
    if (reinterpret_cast<uintptr_t>(current) != reinterpret_cast<uintptr_t>(bytes + last) ||
        (count && time < previous)) return nullptr;
    if (!dataSize) return current;
    if (capacity - offset < packetHeader || dataSize > capacity - offset - packetHeader) return nullptr;
    /* Copy first so data may alias an existing packet. Failure has not mutated
     * any byte, and memmove handles overlapping caller-provided data. */
    std::memmove(bytes + offset + packetHeader, data, dataSize);
    store<MIDITimeStamp>(bytes + offset, time);
    store<UInt16>(bytes + offset + offsetof(MIDIPacket, length), static_cast<UInt16>(dataSize));
    store<UInt32>(bytes, count + 1);
    return reinterpret_cast<MIDIPacket *>(bytes + offset);
}

OSStatus MIDIClientCreate(CFStringRef name, MIDINotifyProc notify, void *, MIDIClientRef *out)
{
    if (!out) return parameterError;
    *out = ref<MIDIClientRef>(0);
    if (notify) return unsupported; // Requires creator-runloop delivery, not the receive worker.
    return create(Kind::client, 0, name, nullptr, nullptr, out);
}
OSStatus MIDIClientDispose(MIDIClientRef client)
{ return statusCall([&] { return router().dispose(id(client), Kind::client); }); }
OSStatus MIDIInputPortCreate(MIDIClientRef client, CFStringRef name, MIDIReadProc read,
                            void *context, MIDIPortRef *out)
{ return create(Kind::input, id(client), name, read, context, out); }
OSStatus MIDIOutputPortCreate(MIDIClientRef client, CFStringRef name, MIDIPortRef *out)
{ return create(Kind::output, id(client), name, nullptr, nullptr, out); }
OSStatus MIDISourceCreate(MIDIClientRef client, CFStringRef name, MIDIEndpointRef *out)
{ return create(Kind::source, id(client), name, nullptr, nullptr, out); }
OSStatus MIDIDestinationCreate(MIDIClientRef client, CFStringRef name, MIDIReadProc read,
                              void *context, MIDIEndpointRef *out)
{ return create(Kind::destination, id(client), name, read, context, out); }
OSStatus MIDIPortDispose(MIDIPortRef value)
{ return statusCall([&] { return router().dispose(id(value), Kind::input); }); }
OSStatus MIDIEndpointDispose(MIDIEndpointRef value)
{ return statusCall([&] { return router().dispose(id(value), Kind::source); }); }
OSStatus MIDIPortConnectSource(MIDIPortRef port, MIDIEndpointRef source, void *context)
{ return statusCall([&] { return router().connect(id(port), id(source), context); }); }
OSStatus MIDIPortDisconnectSource(MIDIPortRef port, MIDIEndpointRef source)
{ return statusCall([&] { return router().disconnect(id(port), id(source)); }); }
OSStatus MIDISend(MIDIPortRef port, MIDIEndpointRef destination, const MIDIPacketList *packets)
{ return statusCall([&] { return router().send(id(port), id(destination), packets, false); }); }
OSStatus MIDIReceived(MIDIEndpointRef source, const MIDIPacketList *packets)
{ return statusCall([&] { return router().send(0, id(source), packets, true); }); }
OSStatus MIDIFlushOutput(MIDIEndpointRef destination)
{ return statusCall([&] { return router().flush(id(destination)); }); }

ItemCount MIDIGetNumberOfSources(void)
{ try { return supportedArchitecture ? router().count(Kind::source) : 0; } catch (...) { return 0; } }
ItemCount MIDIGetNumberOfDestinations(void)
{ try { return supportedArchitecture ? router().count(Kind::destination) : 0; } catch (...) { return 0; } }
MIDIEndpointRef MIDIGetSource(ItemCount index)
{ try { return ref<MIDIEndpointRef>(supportedArchitecture ? router().at(Kind::source, index) : 0); } catch (...) { return ref<MIDIEndpointRef>(0); } }
MIDIEndpointRef MIDIGetDestination(ItemCount index)
{ try { return ref<MIDIEndpointRef>(supportedArchitecture ? router().at(Kind::destination, index) : 0); } catch (...) { return ref<MIDIEndpointRef>(0); } }
ItemCount MIDIGetNumberOfDevices(void) { return 0; }
ItemCount MIDIGetNumberOfExternalDevices(void) { return 0; }
MIDIDeviceRef MIDIGetDevice(ItemCount) { return ref<MIDIDeviceRef>(0); }
MIDIDeviceRef MIDIGetExternalDevice(ItemCount) { return ref<MIDIDeviceRef>(0); }

OSStatus MIDIEndpointGetEntity(MIDIEndpointRef endpointId, MIDIEntityRef *entity)
{
    if (!entity) return parameterError;
    *entity = ref<MIDIEntityRef>(0);
    return statusCall([&]() -> OSStatus {
        auto object = router().object(id(endpointId));
        return object && endpoint(object->kind) ? 0 : kMIDIUnknownEndpoint;
    });
}
OSStatus MIDIEndpointSetRefCons(MIDIEndpointRef value, void *first, void *second)
{ return statusCall([&] { return router().refcons(id(value), &first, &second, true); }); }
OSStatus MIDIEndpointGetRefCons(MIDIEndpointRef value, void **first, void **second)
{ return statusCall([&] { return router().refcons(id(value), first, second, false); }); }
OSStatus MIDIObjectGetStringProperty(MIDIObjectRef value, CFStringRef key, CFStringRef *out)
{
    if (!out) return parameterError;
    *out = nullptr;
    if (!key) return parameterError;
    return statusCall([&]() -> OSStatus {
        auto name = router().name(id(value));
        if (!name) return kMIDIObjectNotFound;
        if (integerProperty(key)) return kMIDIWrongPropertyType;
        if (!nameProperty(key)) return kMIDIUnknownProperty;
        // Keep an immutable snapshot while CF copying occurs outside the lock.
        *out = CFStringCreateCopy(kCFAllocatorDefault, name->value);
        return *out ? 0 : memoryError;
    });
}
OSStatus MIDIObjectGetIntegerProperty(MIDIObjectRef value, CFStringRef key, SInt32 *out)
{
    if (!key || !out) return parameterError;
    return statusCall([&]() -> OSStatus {
        auto object = router().object(id(value));
        if (!object) return kMIDIObjectNotFound;
        if (nameProperty(key)) return kMIDIWrongPropertyType;
        if (!integerProperty(key)) return kMIDIUnknownProperty;
        *out = CFEqual(key, kMIDIPropertyUniqueID) ? static_cast<SInt32>(object->id) : 0;
        return 0;
    });
}
OSStatus MIDIObjectSetStringProperty(MIDIObjectRef value, CFStringRef key, CFStringRef string)
{
    if (!key || !string) return parameterError;
    return statusCall([&]() -> OSStatus {
        auto object = router().object(id(value));
        if (!object) return kMIDIObjectNotFound;
        if (integerProperty(key)) return kMIDIWrongPropertyType;
        if (!nameProperty(key)) return kMIDIUnknownProperty;
        // Name is documented for devices/entities/endpoints. This process-local
        // subset has only endpoints; displayName remains derived from that name.
        if (!endpoint(object->kind) || !CFEqual(key, kMIDIPropertyName)) return unsupported;
        auto replacement = std::make_shared<Name>(string);
        if (!replacement->value) return memoryError;
        return router().rename(id(value), std::move(replacement));
    });
}
OSStatus MIDIObjectSetIntegerProperty(MIDIObjectRef, CFStringRef, SInt32) { return unsupported; }
OSStatus MIDIRestart(void) { return unsupported; }
OSStatus MIDISendSysex(MIDISysexSendRequest *) { return unsupported; }

#ifdef __BLOCKS__
OSStatus MIDIClientCreateWithBlock(CFStringRef name, MIDIClientRef *out, MIDINotifyBlock notify)
{
    if (!out) return parameterError;
    *out = ref<MIDIClientRef>(0);
    return notify ? unsupported : MIDIClientCreate(name, nullptr, nullptr, out);
}
OSStatus MIDIInputPortCreateWithBlock(MIDIClientRef, CFStringRef, MIDIPortRef *out, MIDIReadBlock)
{ if (!out) return parameterError; *out = ref<MIDIPortRef>(0); return unsupported; }
OSStatus MIDIDestinationCreateWithBlock(MIDIClientRef, CFStringRef, MIDIEndpointRef *out, MIDIReadBlock)
{ if (!out) return parameterError; *out = ref<MIDIEndpointRef>(0); return unsupported; }
#endif
} // extern "C"
