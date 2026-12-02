/* Original MIDI 1 contracts. The host lane uses only the labeled CF adapter;
 * this same source also compiles against the actual Darwin source SDK. */
#include <CoreMIDI/CoreMIDI.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace {
std::atomic<unsigned> checks{0};
void expect(bool value, const char *name)
{
    ++checks;
    if (!value) {
        std::fprintf(stderr, "FAIL coremidi.%s\n", name);
        std::fflush(stderr);
        std::_Exit(1);
    }
}
template<class T> T field(const void *address)
{
    T result;
    std::memcpy(&result, address, sizeof(result));
    return result;
}
template<class T> void put(void *address, T value) { std::memcpy(address, &value, sizeof(value)); }
using Bytes = std::vector<Byte>;
struct Event { MIDITimeStamp time; Bytes data; };
struct Batch { std::vector<Event> events; void *connection; std::thread::id thread; };

Bytes list(const std::vector<Event>& events)
{
    Bytes bytes(65536);
    auto *packets = reinterpret_cast<MIDIPacketList *>(bytes.data());
    MIDIPacket *current = MIDIPacketListInit(packets);
    expect(current != nullptr, "list.init");
    size_t used = 4;
    for (const auto& event : events) {
        current = MIDIPacketListAdd(packets, bytes.size(), current,
                                   event.time, event.data.size(), event.data.data());
        expect(current != nullptr, "list.add");
        used = reinterpret_cast<const Byte *>(current) - bytes.data() + 10 + event.data.size();
    }
    bytes.resize(used);
    return bytes;
}
const MIDIPacketList *packets(const Bytes& bytes)
{ return reinterpret_cast<const MIDIPacketList *>(bytes.data()); }

struct Receiver {
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<Batch> batches;
    bool block = false, released = false;
    size_t finished = 0;
    std::function<void()> action;

    void awaitEntered(size_t count = 1)
    {
        std::unique_lock<std::mutex> lock(mutex);
        expect(changed.wait_for(lock, std::chrono::seconds(5), [&] { return batches.size() >= count; }),
               "callback.entered_within_deadline");
    }
    void awaitFinished(size_t count = 1)
    {
        std::unique_lock<std::mutex> lock(mutex);
        expect(changed.wait_for(lock, std::chrono::seconds(5), [&] { return finished >= count; }),
               "callback.finished_within_deadline");
    }
    void release()
    {
        std::lock_guard<std::mutex> lock(mutex);
        released = true;
        changed.notify_all();
    }
    size_t count()
    {
        std::lock_guard<std::mutex> lock(mutex);
        return batches.size();
    }
    Batch batch(size_t index)
    {
        std::lock_guard<std::mutex> lock(mutex);
        return batches.at(index);
    }
};

void receive(const MIDIPacketList *list, void *context, void *connection)
{
    Receiver& receiver = *static_cast<Receiver *>(context);
    Batch batch;
    batch.connection = connection;
    batch.thread = std::this_thread::get_id();
    const auto *base = reinterpret_cast<const Byte *>(list);
    auto *packet = reinterpret_cast<const MIDIPacket *>(base + 4);
    for (UInt32 i = 0; i < field<UInt32>(base); ++i) {
        const auto *bytes = reinterpret_cast<const Byte *>(packet);
        UInt16 length = field<UInt16>(bytes + 8);
        batch.events.push_back({field<MIDITimeStamp>(bytes), Bytes(bytes + 10, bytes + 10 + length)});
        packet = MIDIPacketNext(packet);
    }
    {
        std::unique_lock<std::mutex> lock(receiver.mutex);
        receiver.batches.push_back(std::move(batch));
        receiver.changed.notify_all();
        if (receiver.block)
            expect(receiver.changed.wait_for(lock, std::chrono::seconds(5), [&] { return receiver.released; }),
                   "callback.pause_released_within_deadline");
    }
    if (receiver.action) receiver.action();
    {
        std::lock_guard<std::mutex> lock(receiver.mutex);
        ++receiver.finished;
        receiver.changed.notify_all();
    }
}

template<class Predicate> void eventually(Predicate predicate, const char *name)
{
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!predicate()) {
        if (std::chrono::steady_clock::now() >= deadline) expect(false, name);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    expect(true, name);
}
void same(const Batch& actual, const std::vector<Event>& expected, void *connection)
{
    expect(actual.connection == connection, "routing.connection_context");
    expect(actual.events.size() == expected.size(), "routing.packet_count");
    expect(actual.thread != std::this_thread::get_id(), "routing.receive_thread");
    for (size_t i = 0; i < expected.size(); ++i) {
        expect(actual.events[i].time == expected[i].time, "routing.timestamp_exact");
        expect(actual.events[i].data == expected[i].data, "routing.bytes_exact");
    }
}
MIDIClientRef client()
{
    MIDIClientRef value = 0;
    expect(MIDIClientCreate(CFSTR("Maclinx synthetic MIDI"), nullptr, nullptr, &value) == 0 && value,
           "client.create");
    return value;
}
MIDIPortRef output(MIDIClientRef client)
{
    MIDIPortRef value = 0;
    expect(MIDIOutputPortCreate(client, CFSTR("Output"), &value) == 0 && value, "port.output");
    return value;
}
MIDIEndpointRef destination(MIDIClientRef client, Receiver& receiver)
{
    MIDIEndpointRef value = 0;
    expect(MIDIDestinationCreate(client, CFSTR("Destination"), receive, &receiver, &value) == 0 && value,
           "endpoint.destination");
    return value;
}
MIDIEndpointRef source(MIDIClientRef client)
{
    MIDIEndpointRef value = 0;
    expect(MIDISourceCreate(client, CFSTR("Source"), &value) == 0 && value, "endpoint.source");
    return value;
}
MIDIPortRef input(MIDIClientRef client, Receiver& receiver)
{
    MIDIPortRef value = 0;
    expect(MIDIInputPortCreate(client, CFSTR("Input"), receive, &receiver, &value) == 0 && value,
           "port.input");
    return value;
}

void packetContracts()
{
    expect(sizeof(MIDIPacket) == 268 && alignof(MIDIPacket) == 4, "layout.packet");
    expect(offsetof(MIDIPacketList, packet) == 4 && sizeof(MIDIPacketList) == 272, "layout.list");
    expect(sizeof(MIDIObjectRef) == 4 && sizeof(ByteCount) == 8, "layout.lp64");
    expect(MIDIPacketListInit(nullptr) == nullptr, "packet.null_init");
    for (size_t length : {size_t(1), size_t(2), size_t(3), size_t(255), size_t(256), size_t(257), size_t(65522)}) {
        size_t capacity = 14 + length;
        Bytes buffer(capacity + 16, 0xA5), payload(length, 0x30);
        payload[0] = 0xF0;
        if (length > 1) payload.back() = 0xF7;
        auto *list = reinterpret_cast<MIDIPacketList *>(buffer.data());
        auto *current = MIDIPacketListInit(list);
        Bytes before = buffer;
        expect(MIDIPacketListAdd(list, capacity - 1, current, 0, length, payload.data()) == nullptr,
               "packet.one_byte_short");
        expect(buffer == before, "packet.failed_add_unchanged");
        current = MIDIPacketListAdd(list, capacity, current, UINT64_C(0xFEDCBA9876543210), length, payload.data());
        expect(current != nullptr, "packet.exact_capacity");
        expect(field<UInt32>(buffer.data()) == 1, "packet.count");
        expect(field<MIDITimeStamp>(buffer.data() + 4) == UINT64_C(0xFEDCBA9876543210), "packet.timestamp_width");
        expect(field<UInt16>(buffer.data() + 12) == length, "packet.length_width");
        expect(std::equal(payload.begin(), payload.end(), buffer.begin() + 14), "packet.payload");
        expect(std::all_of(buffer.begin() + capacity, buffer.end(), [](Byte b) { return b == 0xA5; }),
               "packet.guard_bytes");
    }
    Bytes buffer(64, 0xCC);
    auto *p = reinterpret_cast<MIDIPacketList *>(buffer.data());
    auto *first = MIDIPacketListInit(p);
    Byte note[] = {0x90, 60, 100};
    first = MIDIPacketListAdd(p, buffer.size(), first, 10, sizeof(note), note);
    auto *second = MIDIPacketListAdd(p, buffer.size(), first, 11, sizeof(note), note);
    expect(second == MIDIPacketNext(first), "packet.next_variable_stride");
    expect(reinterpret_cast<uintptr_t>(second) % 4 == 1, "packet.unaligned_second");
    expect(field<MIDITimeStamp>(second) == 11, "packet.unaligned_timestamp");
    Bytes before = buffer;
    expect(MIDIPacketListAdd(p, buffer.size(), first, 12, sizeof(note), note) == nullptr,
           "packet.stale_cursor");
    expect(MIDIPacketListAdd(p, buffer.size(), second, 9, sizeof(note), note) == nullptr,
           "packet.descending_timestamp");
    expect(MIDIPacketListAdd(p, buffer.size(), second, 12, 65536, note) == nullptr,
           "packet.length_overflow");
    expect(MIDIPacketListAdd(p, buffer.size(), second, 12, 1, nullptr) == nullptr,
           "packet.null_data");
    expect(buffer == before, "packet.all_invalid_unchanged");
    expect(MIDIPacketListAdd(p, buffer.size(), second, 12, 0, nullptr) == second && buffer == before,
           "packet.zero_add_noop");
    const Byte *alias = reinterpret_cast<const Byte *>(first) + 10;
    auto *third = MIDIPacketListAdd(p, buffer.size(), second, 12, sizeof(note), alias);
    expect(third && std::memcmp(reinterpret_cast<Byte *>(third) + 10, note, sizeof(note)) == 0,
           "packet.input_alias");
    put<UInt32>(buffer.data(), UINT32_MAX);
    before = buffer;
    expect(MIDIPacketListAdd(p, buffer.size(), third, 13, sizeof(note), note) == nullptr && buffer == before,
           "packet.corrupt_count_rejected");
}

void routingContracts()
{
    MIDIClientRef owner = client(), reader = client();
    Receiver destinationReceiver, firstReceiver, secondReceiver, barrier;
    auto out = output(owner);
    auto dest = destination(owner, destinationReceiver);
    auto src = source(owner);
    auto first = input(reader, firstReceiver), second = input(reader, secondReceiver);
    int firstContext = 41, secondContext = 42;
    expect(MIDIGetNumberOfSources() == 1 && MIDIGetSource(0) == src && !MIDIGetSource(1), "enumerate.sources");
    expect(MIDIGetNumberOfDestinations() == 1 && MIDIGetDestination(0) == dest && !MIDIGetDestination(1),
           "enumerate.destinations");
    expect(MIDIGetNumberOfDevices() == 0 && MIDIGetNumberOfExternalDevices() == 0 &&
           !MIDIGetDevice(0) && !MIDIGetExternalDevice(0), "enumerate.no_hardware_backend");
    expect(MIDIPortConnectSource(first, src, &firstContext) == 0, "connect.first");
    expect(MIDIPortConnectSource(second, src, &secondContext) == 0, "connect.second");
    expect(MIDIPortConnectSource(first, src, &secondContext) == -50, "connect.duplicate_rejected");
    expect(MIDIPortConnectSource(out, src, nullptr) == kMIDIInvalidPort, "connect.output_rejected");
    expect(MIDIPortConnectSource(first, dest, nullptr) == kMIDIWrongEndpointType, "connect.direction");

    // Original note/control/program/pitch and fragmented SysEx event vectors.
    std::vector<Event> events = {
        {0, {0x90, 60, 101}}, {0, {0xB2, 7, 93}}, {0, {0xC2, 12}},
        {0, {0xE2, 0, 64}}, {0, {0x80, 60, 0}},
        {0, {0xF0, 0x7D, 1, 2}}, {0, {3, 4, 0xF7}}
    };
    auto bytes = list(events);
    expect(MIDISend(out, dest, packets(bytes)) == 0, "send.immediate");
    std::fill(bytes.begin(), bytes.end(), 0xDA); // Router must own its copy before return.
    destinationReceiver.awaitFinished();
    same(destinationReceiver.batch(0), events, nullptr);
    for (size_t i = 0; i < events.size(); ++i) events[i].time = UINT64_C(0x1000000000000000) + i;
    bytes = list(events);
    expect(MIDIReceived(src, packets(bytes)) == 0, "received.fanout");
    firstReceiver.awaitFinished(); secondReceiver.awaitFinished();
    same(firstReceiver.batch(0), events, &firstContext);
    same(secondReceiver.batch(0), events, &secondContext);
    expect(MIDISend(out, dest, packets(bytes)) == -4, "send.scheduling_explicit_unsupported");
    expect(MIDIReceived(dest, packets(bytes)) == kMIDIWrongEndpointType, "received.direction");
    auto immediate = list({{0, {0x90, 62, 99}}});
    expect(MIDISend(first, dest, packets(immediate)) == kMIDIInvalidPort, "send.input_port_rejected");
    expect(MIDISend(out, src, packets(immediate)) == kMIDIWrongEndpointType, "send.source_rejected");
    expect(MIDIReceived(src, nullptr) == -50, "received.null_list");
    Bytes invalid(4); put<UInt32>(invalid.data(), UINT32_MAX);
    expect(MIDIReceived(src, packets(invalid)) == -50, "received.corrupt_count");
    auto descending = list({{3, {0x90, 1, 2}}, {4, {0x80, 1, 0}}});
    put<MIDITimeStamp>(descending.data() + 17, 2);
    expect(MIDIReceived(src, packets(descending)) == -50, "received.descending_time");

    MIDIEntityRef entity = 123;
    expect(MIDIEndpointGetEntity(src, &entity) == 0 && entity == 0, "endpoint.virtual_no_entity");
    void *ref1 = nullptr, *ref2 = nullptr;
    expect(MIDIEndpointSetRefCons(src, &firstContext, &secondContext) == 0, "endpoint.set_contexts");
    expect(MIDIEndpointGetRefCons(src, &ref1, &ref2) == 0 && ref1 == &firstContext && ref2 == &secondContext,
           "endpoint.get_contexts");
    CFStringRef name = nullptr;
    expect(MIDIObjectGetStringProperty(src, kMIDIPropertyName, &name) == 0 && name && CFEqual(name, CFSTR("Source")),
           "property.retained_name");
    SInt32 unique = 0;
    expect(MIDIObjectGetIntegerProperty(src, kMIDIPropertyUniqueID, &unique) == 0 && unique > 0, "property.unique_id");
    expect(MIDIObjectGetIntegerProperty(src, kMIDIPropertyName, &unique) == kMIDIWrongPropertyType,
           "property.wrong_type");
    CFStringRef unknown = nullptr;
    expect(MIDIObjectGetStringProperty(src, CFSTR("org.maclinx.unknown"), &unknown) == kMIDIUnknownProperty && !unknown,
           "property.unknown");
    expect(MIDIObjectSetIntegerProperty(src, kMIDIPropertyUniqueID, 100) == -4, "property.setter_unsupported");
    expect(MIDIRestart() == -4 && MIDISendSysex(nullptr) == -4, "unsupported.explicit_errors");

    expect(MIDIPortDisconnectSource(first, src) == 0, "disconnect.success");
    expect(MIDIPortDisconnectSource(first, src) == kMIDINoConnection, "disconnect.absent");
    expect(MIDIReceived(src, packets(bytes)) == 0, "received.remaining_connection");
    secondReceiver.awaitFinished(2);
    expect(firstReceiver.count() == 1, "disconnect.stops_delivery");
    expect(MIDIClientDispose(owner) == 0, "client.disposes_owned_objects");
    expect(MIDIGetNumberOfSources() == 0 && MIDIGetNumberOfDestinations() == 0, "dispose.enumeration_updated");
    expect(CFEqual(name, CFSTR("Source")), "property.name_survives_owner_dispose");
    CFRelease(name);
    expect(MIDIReceived(src, packets(bytes)) == kMIDIUnknownEndpoint, "dispose.stale_source");
    expect(MIDIClientDispose(owner) == kMIDIInvalidClient, "dispose.client_twice");
    expect(MIDIClientDispose(reader) == 0, "dispose.reader");
}

void queuedRemovalContracts()
{
    auto owner = client(); auto out = output(owner);
    Receiver blocked, canceled, marker;
    blocked.block = true;
    auto gate = destination(owner, blocked), removed = destination(owner, canceled), barrier = destination(owner, marker);
    auto bytes = list({{0, {0x90, 60, 1}}});
    expect(MIDISend(out, gate, packets(bytes)) == 0, "queued.gate");
    blocked.awaitEntered();
    expect(MIDISend(out, removed, packets(bytes)) == 0, "queued.before_dispose");
    expect(MIDIEndpointDispose(removed) == 0, "queued.dispose_before_callback");
    auto replacement = destination(owner, canceled);
    expect(replacement != removed, "queued.no_handle_reuse");
    expect(MIDISend(out, removed, packets(bytes)) == kMIDIUnknownEndpoint, "queued.stale_handle_rejected");
    auto src = source(owner); auto in = input(owner, canceled);
    expect(MIDIPortConnectSource(in, src, &canceled) == 0, "queued.connect");
    expect(MIDIReceived(src, packets(bytes)) == 0, "queued.before_disconnect");
    expect(MIDIPortDisconnectSource(in, src) == 0, "queued.disconnect_before_callback");
    expect(MIDISend(out, barrier, packets(bytes)) == 0, "queued.barrier");
    blocked.release(); marker.awaitFinished();
    expect(canceled.count() == 0, "queued.no_retired_callback");
    expect(MIDIClientDispose(owner) == 0, "queued.cleanup");
}

void activeRemovalContracts()
{
    auto owner = client(); auto out = output(owner);
    auto *receiver = new Receiver;
    receiver->block = true;
    auto dest = destination(owner, *receiver);
    auto bytes = list({{0, {0x90, 61, 1}}});
    expect(MIDISend(out, dest, packets(bytes)) == 0, "active.first_send");
    receiver->awaitEntered();
    expect(MIDISend(out, dest, packets(bytes)) == 0, "active.queued_send");
    std::atomic<bool> finished{false};
    OSStatus status = -1;
    std::thread disposer([&] { status = MIDIEndpointDispose(dest); finished = true; });
    eventually([] { return MIDIGetNumberOfDestinations() == 0; }, "active.removed_before_wait");
    expect(!finished.load(), "active.dispose_waits_for_callback");
    receiver->release(); disposer.join();
    expect(status == 0 && finished.load(), "active.dispose_completed");
    expect(receiver->count() == 1, "active.queued_callback_canceled");
    delete receiver; // ASan catches any later access to the retired callback context.
    Receiver barrier;
    auto end = destination(owner, barrier);
    expect(MIDISend(out, end, packets(bytes)) == 0, "active.after_context_free");
    barrier.awaitFinished();
    expect(MIDIClientDispose(owner) == 0, "active.cleanup");
}

void sourceRemovalContracts()
{
    for (bool disposeClient : {false, true}) {
        auto control = client(), origin = client(), reader = client();
        auto out = output(control), src = source(origin);
        Receiver blocked, canceled, marker; blocked.block = true;
        auto gate = destination(control, blocked), barrier = destination(control, marker);
        auto in = input(reader, canceled);
        auto bytes = list({{0, {0xB0, 1, 64}}});
        expect(MIDIPortConnectSource(in, src, &canceled) == 0, "source_remove.connect");
        expect(MIDISend(out, gate, packets(bytes)) == 0, "source_remove.pause");
        blocked.awaitEntered();
        expect(MIDIReceived(src, packets(bytes)) == 0, "source_remove.queued_receive");
        expect((disposeClient ? MIDIClientDispose(origin) : MIDIEndpointDispose(src)) == 0,
               "source_remove.dispose");
        expect(MIDIReceived(src, packets(bytes)) == kMIDIUnknownEndpoint, "source_remove.stale_source");
        expect(MIDISend(out, barrier, packets(bytes)) == 0, "source_remove.barrier");
        blocked.release(); marker.awaitFinished();
        expect(canceled.count() == 0, "source_remove.queued_delivery_canceled");
        if (!disposeClient) expect(MIDIClientDispose(origin) == 0, "source_remove.origin_cleanup");
        expect(MIDIClientDispose(reader) == 0 && MIDIClientDispose(control) == 0, "source_remove.cleanup");
    }
}

void activeDisconnectContracts()
{
    auto owner = client(), reader = client();
    auto src = source(owner);
    Receiver receiver; receiver.block = true;
    auto in = input(reader, receiver);
    int oldContext = 1, newContext = 2;
    auto oldBytes = list({{123, {0x90, 65, 88}}});
    auto newBytes = list({{456, {0x80, 65, 0}}});
    expect(MIDIPortConnectSource(in, src, &oldContext) == 0, "active_disconnect.connect");
    expect(MIDIReceived(src, packets(oldBytes)) == 0, "active_disconnect.first_receive");
    receiver.awaitEntered();
    expect(MIDIReceived(src, packets(oldBytes)) == 0, "active_disconnect.queued_receive");
    std::atomic<bool> finished{false};
    OSStatus status = -1;
    std::thread disconnector([&] { status = MIDIPortDisconnectSource(in, src); finished = true; });
    // Reconnecting succeeds only after the old connection has been retired.
    // Its running callback still pins the old connection and old refCon.
    eventually([&] {
        OSStatus reconnect = MIDIPortConnectSource(in, src, &newContext);
        if (reconnect != 0 && reconnect != -50) expect(false, "active_disconnect.reconnect_status");
        return reconnect == 0;
    }, "active_disconnect.connection_retired");
    expect(!finished.load(), "active_disconnect.waits_for_callback");
    expect(MIDIReceived(src, packets(newBytes)) == 0, "active_disconnect.new_connection_receive");
    receiver.release(); disconnector.join(); receiver.awaitFinished(2);
    expect(status == 0 && finished.load(), "active_disconnect.completed");
    same(receiver.batch(0), {{123, {0x90, 65, 88}}}, &oldContext);
    same(receiver.batch(1), {{456, {0x80, 65, 0}}}, &newContext);
    expect(receiver.count() == 2, "active_disconnect.retired_pending_canceled");
    expect(MIDIClientDispose(owner) == 0 && MIDIClientDispose(reader) == 0, "active_disconnect.cleanup");
}

void selfRemovalContracts()
{
    auto writer = client(), reader = client();
    auto out = output(writer), src = source(writer);
    Receiver self, relayed;
    auto relay = destination(writer, relayed), in = input(reader, self);
    auto bytes = list({{0, {0x90, 64, 90}}});
    self.action = [&] {
        expect(MIDIPortDisconnectSource(in, src) == 0, "self.disconnect");
        expect(MIDIPortDispose(in) == 0, "self.port_dispose");
        expect(MIDIClientDispose(reader) == 0, "self.client_dispose");
        expect(MIDISend(out, relay, packets(bytes)) == 0, "self.reentrant_send");
    };
    expect(MIDIPortConnectSource(in, src, &self) == 0, "self.connect");
    expect(MIDIReceived(src, packets(bytes)) == 0, "self.received");
    self.awaitFinished(); relayed.awaitFinished();
    expect(MIDIPortDispose(in) == kMIDIInvalidPort, "self.port_absent");
    expect(MIDIClientDispose(writer) == 0, "self.cleanup");
}

void capacityContracts()
{
    for (bool large : {false, true}) {
        auto owner = client(); auto out = output(owner);
        Receiver blocked, marker; blocked.block = true;
        auto end = destination(owner, blocked), barrier = destination(owner, marker);
        Bytes event(large ? 65522 : 3, 0x20);
        event.front() = large ? 0xF0 : 0x90; event.back() = large ? 0xF7 : 1;
        auto bytes = list({{0, event}});
        expect(MIDISend(out, end, packets(bytes)) == 0, "capacity.pause_send");
        blocked.awaitEntered();
        size_t capacity = large ? 64 : 1024;
        for (size_t i = 0; i < capacity; ++i)
            expect(MIDISend(out, end, packets(bytes)) == 0, "capacity.accept_within_bound");
        expect(MIDISend(out, end, packets(bytes)) == -108, "capacity.backpressure_explicit");
        expect(MIDIFlushOutput(end) == 0, "capacity.flush_queued");
        auto small = list({{0, {0x80, 1, 0}}});
        expect(MIDISend(out, barrier, packets(small)) == 0, "capacity.reclaimed_queue");
        blocked.release(); marker.awaitFinished();
        expect(blocked.count() == 1, "capacity.flush_cancels_pending");
        expect(MIDIClientDispose(owner) == 0, "capacity.cleanup");
    }
    auto owner = client();
    MIDIEndpointRef last = 0;
    for (unsigned i = 1; i < 1024; ++i)
        expect(MIDISourceCreate(owner, CFSTR("Bounded source"), &last) == 0, "capacity.object_slot");
    expect(MIDISourceCreate(owner, CFSTR("Overflow"), &last) == -108 && !last,
           "capacity.object_limit_no_partial_handle");
    expect(MIDIClientDispose(owner) == 0 && MIDIGetNumberOfSources() == 0, "capacity.object_cleanup");
}

void fanoutCapacityContracts()
{
    auto owner = client(); auto out = output(owner); auto src = source(owner);
    Receiver blocked, first, second, marker; blocked.block = true;
    auto gate = destination(owner, blocked), barrier = destination(owner, marker);
    auto in1 = input(owner, first), in2 = input(owner, second);
    expect(MIDIPortConnectSource(in1, src, &first) == 0 && MIDIPortConnectSource(in2, src, &second) == 0,
           "fanout_capacity.connections");
    auto bytes = list({{0, {0xC0, 5}}});
    expect(MIDISend(out, gate, packets(bytes)) == 0, "fanout_capacity.pause");
    blocked.awaitEntered();
    for (unsigned i = 0; i < 1023; ++i)
        expect(MIDISend(out, gate, packets(bytes)) == 0, "fanout_capacity.fill");
    expect(MIDIReceived(src, packets(bytes)) == -108, "fanout_capacity.atomic_rejection");
    expect(MIDISend(out, barrier, packets(bytes)) == 0, "fanout_capacity.last_slot_preserved");
    expect(MIDIFlushOutput(gate) == 0, "fanout_capacity.flush_gate");
    blocked.release(); marker.awaitFinished();
    expect(first.count() == 0 && second.count() == 0, "fanout_capacity.no_partial_delivery");
    expect(MIDIClientDispose(owner) == 0, "fanout_capacity.cleanup");
}

void ignoredNotify(const MIDINotification *, void *) {}
#ifdef MACLINX_HOST_TEST
void releaseHook(const char *) { (void)MIDIGetNumberOfSources(); }
#endif
void mutableNameContracts()
{
    auto owner = client();
    auto src = source(owner);
    Receiver receiver;
    auto dest = destination(owner, receiver);
    auto out = output(owner);
    CFStringRef oldName = nullptr;
    expect(MIDIObjectGetStringProperty(src, kMIDIPropertyName, &oldName) == 0,
           "rename.old_snapshot");
    SInt32 identity = 0, afterIdentity = 0;
    expect(MIDIObjectGetIntegerProperty(src, kMIDIPropertyUniqueID, &identity) == 0,
           "rename.identity_before");
    CFStringRef supplied = CFStringCreateCopy(kCFAllocatorDefault, CFSTR("Renamed source"));
    expect(supplied != nullptr, "rename.input_copy");
#ifdef MACLINX_HOST_TEST
    MXTestSetCFReleaseHook(releaseHook);
#endif
    expect(MIDIObjectSetStringProperty(src, kMIDIPropertyName, supplied) == 0,
           "rename.source");
    CFRelease(supplied);
    expect(MIDIObjectSetStringProperty(dest, kMIDIPropertyName, CFSTR("Renamed destination")) == 0,
           "rename.destination");
#ifdef MACLINX_HOST_TEST
    MXTestSetCFReleaseHook(nullptr);
#endif
    CFStringRef renamed = nullptr;
    expect(MIDIObjectGetStringProperty(src, kMIDIPropertyDisplayName, &renamed) == 0 &&
           CFEqual(renamed, CFSTR("Renamed source")), "rename.derived_display_name");
    CFRelease(renamed);
    expect(MIDIObjectGetIntegerProperty(src, kMIDIPropertyUniqueID, &afterIdentity) == 0 &&
           identity == afterIdentity, "rename.preserves_identity");
    expect(CFEqual(oldName, CFSTR("Source")), "rename.previous_copy_unchanged");
#ifdef MACLINX_HOST_TEST
    MXTestFailNextCFStringCopy();
    expect(MIDIObjectSetStringProperty(src, kMIDIPropertyName, CFSTR("Not installed")) == -108,
           "rename.copy_allocation_failure");
    expect(MIDIObjectGetStringProperty(src, kMIDIPropertyName, &renamed) == 0 &&
           CFEqual(renamed, CFSTR("Renamed source")), "rename.failure_preserves_name");
    CFRelease(renamed);
#endif
    expect(MIDIObjectSetStringProperty(src, nullptr, CFSTR("bad")) == -50,
           "rename.null_property");
    expect(MIDIObjectSetStringProperty(src, kMIDIPropertyName, nullptr) == -50,
           "rename.null_value");
    expect(MIDIObjectSetStringProperty(0, kMIDIPropertyName, CFSTR("bad")) == kMIDIObjectNotFound,
           "rename.invalid_object");
    expect(MIDIObjectSetStringProperty(src, kMIDIPropertyUniqueID, CFSTR("bad")) == kMIDIWrongPropertyType,
           "rename.wrong_property_type");
    expect(MIDIObjectSetStringProperty(src, CFSTR("org_maclinx_unknown"), CFSTR("bad")) == kMIDIUnknownProperty,
           "rename.unknown_property");
    expect(MIDIObjectSetStringProperty(src, kMIDIPropertyDisplayName, CFSTR("bad")) == -4,
           "rename.display_set_unsupported");
    expect(MIDIObjectSetStringProperty(owner, kMIDIPropertyName, CFSTR("bad")) == -4 &&
           MIDIObjectSetStringProperty(out, kMIDIPropertyName, CFSTR("bad")) == -4,
           "rename.client_port_outside_subset");

    // Original endpoint handles and routing survive name changes.
    receiver.action = [&] {
        expect(MIDIObjectSetStringProperty(dest, kMIDIPropertyName, CFSTR("Callback rename")) == 0,
               "rename.receive_callback_reentry");
    };
    auto bytes = list({{0, {0x90, 48, 64}}});
    expect(MIDISend(out, dest, packets(bytes)) == 0, "rename.routing_preserved");
    receiver.awaitFinished();
    expect(MIDIObjectGetStringProperty(dest, kMIDIPropertyName, &renamed) == 0 &&
           CFEqual(renamed, CFSTR("Callback rename")), "rename.callback_result");
    CFRelease(renamed);

    expect(MIDIObjectSetStringProperty(src, kMIDIPropertyName, CFSTR("A")) == 0,
           "rename.concurrent_initial");
    std::atomic<bool> start{false};
    std::thread writer([&] {
        while (!start.load()) std::this_thread::yield();
        for (unsigned i = 0; i < 256; ++i)
            expect(MIDIObjectSetStringProperty(src, kMIDIPropertyName, i % 2 ? CFSTR("A") : CFSTR("B")) == 0,
                   "rename.concurrent_writer");
    });
    start.store(true);
    for (unsigned i = 0; i < 256; ++i) {
        CFStringRef snapshot = nullptr;
        expect(MIDIObjectGetStringProperty(src, kMIDIPropertyName, &snapshot) == 0 &&
               (CFEqual(snapshot, CFSTR("A")) || CFEqual(snapshot, CFSTR("B"))),
               "rename.concurrent_snapshot");
        CFRelease(snapshot);
    }
    writer.join();
    expect(MIDIObjectSetStringProperty(src, kMIDIPropertyName, CFSTR("")) == 0,
           "rename.empty_name");
    expect(MIDIObjectGetStringProperty(src, kMIDIPropertyDisplayName, &renamed) == 0 &&
           CFEqual(renamed, CFSTR("")), "rename.empty_display_name");
    expect(MIDIClientDispose(owner) == 0, "rename.dispose_owner");
    expect(CFEqual(renamed, CFSTR("")) && CFEqual(oldName, CFSTR("Source")),
           "rename.copies_survive_disposal");
    CFRelease(renamed);
    CFRelease(oldName);
    expect(MIDIObjectSetStringProperty(src, kMIDIPropertyName, CFSTR("stale")) == kMIDIObjectNotFound,
           "rename.disposed_endpoint");

    owner = client();
    src = source(owner);
    start.store(false);
    std::thread disposerRace([&] {
        while (!start.load()) std::this_thread::yield();
        for (unsigned i = 0; i < 256; ++i) {
            OSStatus status = MIDIObjectSetStringProperty(src, kMIDIPropertyName, CFSTR("During disposal"));
            expect(status == 0 || status == kMIDIObjectNotFound, "rename.disposal_race_status");
            CFStringRef snapshot = nullptr;
            status = MIDIObjectGetStringProperty(src, kMIDIPropertyName, &snapshot);
            expect((status == 0 && snapshot) || (status == kMIDIObjectNotFound && !snapshot),
                   "rename.disposal_race_snapshot");
            if (snapshot) CFRelease(snapshot);
        }
    });
    start.store(true);
    expect(MIDIClientDispose(owner) == 0, "rename.concurrent_disposal");
    disposerRace.join();
}
void negativeContracts()
{
    MIDIClientRef value = 55;
    expect(MIDIClientCreate(CFSTR("Unsupported notify"), ignoredNotify, nullptr, &value) == -4 && !value,
           "notification.explicit_unsupported");
    expect(MIDIClientCreate(nullptr, nullptr, nullptr, &value) == -50 && !value, "client.null_name");
    expect(MIDIClientCreate(CFSTR("No output"), nullptr, nullptr, nullptr) == -50, "client.null_output");
    MIDIPortRef port = 55;
    expect(MIDIOutputPortCreate(0, CFSTR("Bad owner"), &port) == kMIDIInvalidClient && !port,
           "port.invalid_client");
    auto owner = client();
    expect(MIDIInputPortCreate(owner, CFSTR("Missing callback"), nullptr, nullptr, &port) == -50 && !port,
           "port.null_callback");
#ifdef __BLOCKS__
    expect(MIDIInputPortCreateWithBlock(owner, CFSTR("Unsupported block"), &port,
        ^(const MIDIPacketList *, void *) {}) == -4 && !port, "blocks.explicit_unsupported");
#endif
#ifdef MACLINX_HOST_TEST
    // A last-owner release must allow framework reentry without a held registry lock.
    MXTestSetCFReleaseHook(releaseHook);
#endif
    expect(MIDIClientDispose(owner) == 0, "destruction.outside_registry_lock");
#ifdef MACLINX_HOST_TEST
    MXTestSetCFReleaseHook(nullptr);
#endif
}
} // namespace

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    packetContracts();
    routingContracts();
    queuedRemovalContracts();
    activeRemovalContracts();
    sourceRemovalContracts();
    activeDisconnectContracts();
    selfRemovalContracts();
    capacityContracts();
    fanoutCapacityContracts();
    mutableNameContracts();
    negativeContracts();
    std::printf("PASS coremidi.contracts checks=%u\n", checks.load());
    return 0;
}
