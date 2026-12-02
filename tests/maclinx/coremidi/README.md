# Bounded MIDI 1 contracts

This lane executes the current CoreMIDI packet/router implementation with original
MIDI messages. It also compiles the public interface against the real source SDK.
The implementation currently connects **virtual endpoints in one process**.
There is no ALSA, hardware, MIDI server, network or cross-process transport here.

## Implemented surface

| Area | Current behavior |
| --- | --- |
| Packet ABI | Legacy packed `MIDIPacket`/`MIDIPacketList`; Intel variable packets are byte-contiguous. `Init`, `Add` and `Next` use byte access for unaligned fields. |
| Clients and ports | Clients without notifications, input/output ports, virtual sources/destinations, ownership and disposal. |
| Enumeration | The process's virtual sources/destinations. Hardware/external-device counts are zero. |
| Input routing | Connect/disconnect an input port to a virtual source; `MIDIReceived` copies and distributes the packet list and preserves timestamps and connection refCons. |
| Output routing | `MIDISend` with timestamp zero copies and queues packets to a virtual destination. Its callback's source-connection refCon is null. |
| Lifetime | One receive worker; no user callback under the registry mutex. Disposal/disconnection cancels queued callbacks and waits for active callbacks from other threads. Self-removal does not wait on itself. |
| Object metadata | Name/display-name copies, writable virtual-endpoint names, process-local unique ID, offline=0, endpoint refCons; virtual endpoints return no owning entity. |
| Flush | Cancels queued output deliveries for one destination, or all destinations for handle zero. An already running callback completes. |

Each nonempty `MIDIPacketListAdd` call creates another packet. It does not promise
packet coalescing. Failed additions preserve the list bytes. A zero-byte addition
is a no-op after cursor validation. Duplicate source connections are rejected
with `paramErr`; they do not replace an existing connection's refCon. These are
explicit boundaries of this implementation, not observations of undocumented
macOS behavior.

The documented packet-list limit is 65,536 bytes. Local resource limits are 1,024
live objects, 4,096 connections, 1,024 queued deliveries and 4 MiB of charged
queued bytes. A fanout charges each receiver's delivery, even though packet
storage is shared. Limit/allocation failures return `memFullErr` (-108) and do not
partially enqueue fanout. These local limits are not asserted to be Apple's
limits. Handles are monotonically allocated and never reused; exhaustion fails.

## Explicit unsupported operations

Nonzero timestamps in `MIDISend` return `unimpErr` (-4), including past timestamps;
future scheduling is not implemented. `MIDIReceived` treats timestamps as supplied
event metadata, including zero, and does not replace them with the current time.
No timestamp-to-AudioUnit sample-offset conversion is implied. An AU host must
choose and validate that mapping separately.

`MIDIClientCreate` with a notification callback, nonnull client notification
blocks, input/destination block callbacks, integer property setters, `MIDIRestart` and
`MIDISendSysex` return explicit unsupported errors. A client block API with a null
notification block can create the same notification-free client. SysEx bytes and
fragments can still travel in packet lists; the separate asynchronous SysEx
request API is not implemented. Notifications need creator-runloop delivery for
the function callback API, so they are not dispatched on the receive worker.

`MIDIObjectSetStringProperty` supports `kMIDIPropertyName` on this process's virtual
sources and destinations. Empty names are accepted. Name copies remain valid
across renaming/disposal, and display-name reads reflect the endpoint name since
these endpoints have no owning device/entity. Display-name writes and client/port
name writes remain explicitly unsupported: the documented name-property scope
lists devices, entities and endpoints. This boundary is not a claim about other
objects' behavior on macOS. Null property/value arguments return `paramErr`,
missing objects return `kMIDIObjectNotFound`, integer properties used with the
string setter return `kMIDIWrongPropertyType`, and unknown property keys return
`kMIDIUnknownProperty`. Copy-allocation failure preserves the previous name.

MIDI 2/UMP, persistent object identities, arbitrary properties, device/entity
management, BLE, network sessions and MIDI Thru remain outside this subset. Other
inherited generic stubs are not validated or promoted to supported behavior by
these tests. The receive worker is not a qualified realtime/high-priority service,
and tests do not establish scheduling jitter or audio synchronization.

## Packet layout and architecture

On x86-64, independent C and C++ assertions require:

| Declaration | Offset / size / alignment |
| --- | --- |
| `MIDIObjectRef` | 4 bytes, despite an 8-byte host pointer |
| `MIDITimeStamp` | 8 bytes |
| `ByteCount`, `ItemCount` | 8 bytes |
| `MIDIPacket.timeStamp`, `.length`, `.data` | 0, 8, 10 bytes |
| `MIDIPacket` | size 268, alignment 4 |
| `MIDIPacketList.packet` | offset 4 |
| `MIDIPacketList` | size 272, alignment 4 |
| Next Intel packet | current address + 10 + payload length |

The second packet after a three-byte event is at byte 17 of the list, so ordinary
typed dereferences can violate alignment assumptions. Production parsing,
construction and the original test callback use byte copies for packet fields.
They never index `packet[]` as a fixed-size array.

The public Apple-authored macOS 10.9 SDK interface declaration establishes
`pack(4)` and distinguishes byte-contiguous Intel/PowerPC packets from 4-byte
alignment on legacy ARM. Its public ABI declarations were consulted through the
[SDK header mirror](https://github.com/phracker/MacOSX-SDKs/blob/master/MacOSX10.9.sdk/System/Library/Frameworks/CoreMIDI.framework/Versions/A/Headers/MIDIServices.h),
not as implementation code. Current official documentation corroborates the
fields but does not render the numeric packing directive.

The production router/helpers are enabled for i386 and x86-64. The legacy ARM32
`Next` alignment rule is represented from the public declaration, but the router
returns unsupported on non-Intel targets. Unqualified architectures mark `Next`
unavailable instead of guessing a layout. Wave 07's execution and numeric ABI
assertions qualify x86-64 only. An additional i386 production/header compile
checks that the existing pointer-shaped 32-bit public handles remain buildable;
it is not a 32-bit runtime qualification. No top-level architectures were changed.

## What the tests observe

`midi_contracts.cpp` exercises exact capacity/guard bytes, stale cursors, large
payloads, timestamp width/order, unaligned traversal, original note on/off,
control/program/pitch messages and fragmented SysEx. Routing tests observe actual
callback threads, copied bytes, timestamps and both callback refCons. Lifetime
cases include queued source/client disposal, paused destination disposal, paused
disconnect/reconnect, self port/client disposal, reentrant sends, old-handle
rejection and CF-name finalization that reenters the registry.

Name-property cases cover source/destination renaming, derived display names,
retained snapshots, unchanged identity/routing, callback reentry, concurrent
reads/renames/disposal, empty names and rejected arguments. The host adapter also
injects a CF-string copy failure to check atomic failure and retained old values.

The queue tests keep a callback paused, fill the real queue, verify explicit
backpressure and check that a failed two-subscriber fanout leaves no partial
delivery. Gates have five-second deadlines. These are bounded correctness tests,
not stress-duration, throughput or latency measurements.

`host_shim/` and `host_cf.cpp` supply only native type declarations and CF string
copy/equality/release behavior. The actual `src/frameworks/CoreMIDI/src/MIDI1.cpp`
is compiled unchanged into the host test. This adapter does not prove Darwin
CoreFoundation semantics, Objective-C behavior, or the macOS ABI. It is never
part of a framework or guest build.

`abi_layout.c` is independently compiled as C and C++ against the real source SDK.
It checks offsets, alignment, widths and public function-pointer signatures.
The guest manifest builds `midi_contracts.cpp` and `abi_layout.c`, linking the
actual CoreMIDI/CoreFoundation frameworks, with no host adapter.

## Reproduce the host lane

From the repository root with a C/C++ toolchain and CMake available:

```sh
cmake -S tests/maclinx -B /tmp/maclinx-midi-host
cmake --build /tmp/maclinx-midi-host --target coremidi_local --parallel 4
ctest --test-dir /tmp/maclinx-midi-host -R '^coremidi_local$' --output-on-failure

cmake -S tests/maclinx -B /tmp/maclinx-midi-san -DMACLINX_SANITIZERS=ON
cmake --build /tmp/maclinx-midi-san --target coremidi_local --parallel 4
ctest --test-dir /tmp/maclinx-midi-san -R '^coremidi_local$' --output-on-failure
```

If LeakSanitizer reports that process tracing prevents leak detection, retain
that failure and rerun ASan/UBSan with `ASAN_OPTIONS=detect_leaks=0:halt_on_error=1`.
Do not label that run a leak check. The campaign environment needed this setting.

The direct strict Darwin production compile uses:

```sh
clang++ -target x86_64-apple-macos11.0 \
  -isysroot "$PWD/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk" \
  -isystem "$PWD/src/external/libcxx/include" -stdlib=libc++ \
  -fblocks -std=c++17 -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 \
  -Wall -Wextra -Werror -c src/frameworks/CoreMIDI/src/MIDI1.cpp \
  -o /tmp/maclinx-midi-production.o

python3 tools/compatibility/guest.py --probe coremidi-contracts \
  --build-dir /tmp/maclinx-midi-guest \
  --guest-root /path/to/current-guest --link
```

Use a matching current CoreMIDI framework, not an older release's generic stubs.
Actual execution additionally requires a working guest installation and the
documented guest-testing procedure. The success marker is
`PASS coremidi.contracts checks=` with a zero process exit. A timeout is an
unfinished/possible-hang result, never a proven deadlock or success.

## Evidence and hardware boundary

Wave 07 observed 3,520 checks passing in the native production-router test both
normally and with ASan/UBSan. Leak detection was blocked by the environment.
Strict real-SDK x86-64 compilation passed for production, driver, public C/C++ ABI
probes and the affected Objective-C translation units. Production and a C header
probe also compiled for i386. The coordinator compiled all ten current CoreMIDI
translation units and linked a real framework, then linked the public driver
against it using identified older-release lower dependencies.

No guest callback assertion, live MIDI server, hardware enumeration, ALSA
sequencer, hotplug, cross-process delivery, scheduling accuracy or physical MIDI
I/O ran. For a future ALSA backend lane, record the kernel/sequencer and libasound
versions, make `/dev/snd/seq` accessible in an isolated test environment, create
explicit original loopback endpoints, and identify the installed current guest.
The backend must implement endpoint lifetime, disconnect/hotplug behavior and
host-clock conversion before those operations can be qualified. A software
loopback would still not establish USB/DIN hardware timing.

Callbacks must return normally. A throwing C++ callback is contained so registry
active counts can retire; that is not a successful delivery guarantee for a
callback that violates its C interface. Disposal waits can depend on application
callback progress, so a callback must not wait for another thread that is itself
waiting for that callback's disposal.

## Public references and provenance

All algorithmic code and event vectors are original. Sources were public API
contracts, the existing source SDK and the MIDI Association's published message
tables. No proprietary application, binary disassembly, restricted source,
external implementation or copied sample/test fixture was used.

- [Apple MIDIPacket](https://developer.apple.com/documentation/coremidi/midipacket): timestamp, length and variable payload declaration.
- [Apple MIDIPacketListAdd](https://developer.apple.com/documentation/coremidi/midipacketlistadd(_:_:_:_:_:_:)): cursor/capacity contract, no running status and 65,536-byte list limit.
- [Apple MIDIReadProc](https://developer.apple.com/documentation/coremidi/midireadproc): receive-thread callback and contexts.
- [Apple MIDIPortConnectSource](https://developer.apple.com/documentation/coremidi/midiportconnectsource(_:_:_:)): connection context and null context for virtual destinations.
- [Apple MIDIReceived](https://developer.apple.com/documentation/coremidi/midireceived(_:_:)): virtual-source input and timestamp-zero distinction.
- [Apple MIDISend](https://developer.apple.com/documentation/coremidi/midisend(_:_:_:)): output port/destination and future-delivery contract, explicitly unsupported here for nonzero timestamps.
- [Apple MIDIClientCreate](https://developer.apple.com/documentation/coremidi/midiclientcreate(_:_:_:_:)): optional callback and creator-runloop notification delivery.
- [Apple MIDIEndpointGetEntity](https://developer.apple.com/documentation/coremidi/midiendpointgetentity(_:_:)): virtual endpoints have no entity.
- [Apple QA1374](https://developer.apple.com/library/archive/qa/qa1374/_index.html): display names and caller ownership of returned CF strings; its sample implementation was not copied.
- [Apple kMIDIPropertyName](https://developer.apple.com/documentation/coremidi/kmidipropertyname): the documented device/entity/endpoint name scope.
- [Apple MIDIObjectSetStringProperty](https://developer.apple.com/documentation/coremidi/midiobjectsetstringproperty(_:_:_:)): string-property updates.
- [Apple kMIDIPropertyDisplayName](https://developer.apple.com/documentation/coremidi/kmidipropertydisplayname): the display name is derived from device/endpoint names.
- [MIDI Association status-byte table](https://midi.org/expanded-midi-1-0-messages-list): standard message encodings used to construct the original test events.
