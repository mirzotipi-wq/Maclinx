# Wave 07 desktop — bounded CoreMIDI MIDI 1 implementation

## 1. Investigation

Read AGENTS.md, the Wave 06 handoff and existing CoreMIDI headers, stub bodies and
framework CMake registration. Starting wave base:
`7a12585c3e17f9f5b2aa081d1528acc7515d18b4`. This assignment owns CoreMIDI and
`tests/maclinx/coremidi`; other workers own AudioToolbox/AUs, host CMake, guest
manifest and commits. Research covered public packet ABI, callbacks, timestamps,
names/ownership and MIDI message bytes. No guest, ALSA service or hardware ran.

## 2. Findings

The original umbrella unconditionally imported Objective-C classes. Client,
packet and routing functions had generic `void*(void)` declarations and null
returning stubs, with no usable packet structures/router. These are source-based
ABI and missing-implementation findings, not measured guest failures.

Current Apple documentation exposes packet fields but omits numeric packing.
Apple's public macOS 10.9 SDK interface declares pack(4) and distinguishes
byte-contiguous Intel packets from four-byte-aligned legacy ARM packets. A
three-byte first payload places the next packet at byte 17 of a list; ordinary
typed packet dereferences can violate C/C++ alignment assumptions.

## 3. Implemented

Added original public typed declarations and `MIDI1.cpp`; replaced 35 affected
generic declarations/stub bodies. The umbrella is usable from C/C++, Objective-C
imports are conditional, and public functions/constants have C linkage.

Packet Init/Add/Next use byte copies, exact capacity checks and the documented
65,536-byte list maximum. Failed additions preserve bytes. The process-local
router implements clients, input/output ports, virtual sources/destinations,
enumeration, connect/disconnect, copied packet delivery and disposal. Input
timestamps and callback refCons are preserved.

A receive worker invokes callbacks without the registry mutex. Shared ownership
retains receivers/connections/packets; map-node extraction and list splicing
retire records without allocation. Final CF-name releases occur outside locks.
External disposal/disconnect drains active callbacks; worker self-removal does
not wait on itself. Handles are never reused. Queue/object limits fail explicitly
without partial fanout. Readonly name/display-name, unique-ID/offline queries,
endpoint contexts and virtual entity queries are supported. Unsupported
scheduling/notification/property-mutation operations return errors. Framework
CMake registers the new source and existing libc++/CoreFoundation dependencies.

## 4. Files modified

Production: CoreMIDI `include/CoreMIDI/MIDI1.h`, `CoreMIDI.h`, `MIDIServices.h`,
`src/MIDI1.cpp`, `src/CoreMIDI.m`, and `CMakeLists.txt`. Original tests:
`tests/maclinx/coremidi/midi_contracts.cpp`, `abi_layout.c`, `host_cf.cpp`, two
explicit host-shim headers and `README.md`.

Source evidence: `MIDI1.cpp:29` resource bounds, `:91` list copying, `:149`
worker delivery, `:221` disposal, `:280` disconnect, `:301` atomic fanout staging,
`:406` packet construction, `:447` public wrappers. Test sections begin at
`midi_contracts.cpp:178` packets, `:235` routing, `:317` queued removal, `:341`
active removal, `:367` source/client removal, `:391` active disconnect/reconnect,
`:424` self-removal, `:444` limits and `:475` atomic fanout.

## 5. Public references and provenance

- Apple [MIDIPacket](https://developer.apple.com/documentation/coremidi/midipacket)
  and [MIDIPacketListAdd](https://developer.apple.com/documentation/coremidi/midipacketlistadd(_:_:_:_:_:_:)):
  fields, cursor/capacity, byte stream and list-size contract.
- Apple-authored macOS 10.9 SDK public MIDIServices.h
  [interface mirror](https://github.com/phracker/MacOSX-SDKs/blob/master/MacOSX10.9.sdk/System/Library/Frameworks/CoreMIDI.framework/Versions/A/Headers/MIDIServices.h):
  public packing, types/declarations and architecture comments only.
- Apple [MIDIReadProc](https://developer.apple.com/documentation/coremidi/midireadproc),
  [MIDIPortConnectSource](https://developer.apple.com/documentation/coremidi/midiportconnectsource(_:_:_:))
  and [MIDIClientCreate](https://developer.apple.com/documentation/coremidi/midiclientcreate(_:_:_:_:)):
  receive thread, refCons and creator-runloop notifications.
- Apple [MIDIReceived](https://developer.apple.com/documentation/coremidi/midireceived(_:_:))
  and [MIDISend](https://developer.apple.com/documentation/coremidi/midisend(_:_:_:)):
  virtual-source input and scheduled output, the latter explicitly unsupported
  here for nonzero timestamps.
- Apple [MIDIEndpointGetEntity](https://developer.apple.com/documentation/coremidi/midiendpointgetentity(_:_:))
  and [QA1374](https://developer.apple.com/library/archive/qa/qa1374/_index.html):
  virtual entities, display names and CF-result ownership.
- MIDI Association [message table](https://midi.org/expanded-midi-1-0-messages-list):
  encodings used to create original note/control/program/pitch/SysEx fixtures.

Algorithms and vectors are original. Existing repository MacTypes supplies
ByteCount/ItemCount. No external implementation/sample was copied; no proprietary
application, restricted source or binary disassembly was used.

## 6. Decisions

Implement local virtual routing before claiming a server/hardware backend.
Use existing CF ownership and libc++/system threading. Keep AU render sample
offset selection separate from CoreMIDI host-clock timestamps.

Use a receive worker without claiming qualified realtime priority. Nonzero
MIDISend timestamps and function notification callbacks return `unimpErr` rather
than delivery at an incorrect time/thread. A null client notification block can
create a client; nonnull callbacks/blocks remain unsupported. Packet-list SysEx
transport is separate from the unimplemented MIDISendSysex request API.

Preserve pointer-shaped 32-bit handles. Routing/helpers are enabled on i386 and
x86-64; non-Intel routing returns unsupported. Only the public legacy ARM32 Next
rule is represented; unqualified Next architectures are unavailable. No top-level
target architecture was changed.

## 7. Commands

```sh
source /workspace/scratch/e9123e96c05b/campaign/env.sh
cmake -S tests/maclinx -B /tmp/maclinx-midi-host
cmake --build /tmp/maclinx-midi-host --target coremidi_local --parallel 4
ctest --test-dir /tmp/maclinx-midi-host -R '^coremidi_local$' --output-on-failure

clang++ -std=c++17 -Wall -Wextra -Werror -pthread -DMACLINX_HOST_TEST \
  -Itests/maclinx/coremidi/host_shim -Isrc/frameworks/CoreMIDI/include \
  tests/maclinx/coremidi/midi_contracts.cpp tests/maclinx/coremidi/host_cf.cpp \
  src/frameworks/CoreMIDI/src/MIDI1.cpp -o /tmp/maclinx-midi-contracts
timeout --signal=KILL 30 /tmp/maclinx-midi-contracts

python3 tools/compatibility/guest.py --probe coremidi-contracts \
  --build-dir /tmp/maclinx-midi-guest \
  --guest-root /path/to/current-guest --link
```

Exact strict Darwin commands, hashes and inspected object headers are recorded
in `campaign/wave07-desktop/compile-report.json`. Native sanitizer builds add
`-fsanitize=address,undefined -fno-omit-frame-pointer -g`; final execution used
`ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1`.

## 8. Passing evidence

Direct native production-router execution passes **3,520 checks** normally and
under ASan/UBSan. These include repeated capacity assertions, not thousands of
independent tests/devices. Logs: `campaign/wave07-desktop/native.log`, `asan.log`.
Root's normal/sanitizer `coremidi_local` CTest integration also passes.

Strict `-Wall -Wextra -Werror` source-SDK compilation passes six x86-64 units:
production, driver, independent C/C++ ABI/signature probes, CoreMIDI.m and
MIDIServices.m. Production and the C header probe also compile for i386/macOS
10.13. All eight objects have inspected real Mach-O headers. The i386 checks
establish buildability only; numeric ABI/runtime qualification is x86-64.

Root compiled all ten current CoreMIDI sources and linked the framework with no
unresolved-symbol allowance, then linked the public driver against it. Final
source hashes match the root reports:
`campaign/wave07-coremidi-framework/report.json` and
`campaign/wave07-coremidi-current/report.json`. This is current CoreMIDI linkage
using identified older-release lower dependencies, not a current complete guest.
Framework SHA256:
`01e3b80411c9eea1ff1e508ab99fa61f684006eaf28efda12a053df1fe17fdc2`.

## 9. Failures

Initial strict Objective-C compilation lacked the SDK's nested CoreServices
framework search path and reported missing `AE/AE.h`. The existing
`-iframework .../CoreServices.framework/Frameworks` path resolved it, without
replacing headers/dependencies. `compile-initial-report.json` retains the failure.

The first sanitizer run completed all assertions, then LeakSanitizer failed
because this environment uses process tracing. Its nonzero result is retained
as `asan-lsan-blocked.log`. ASan/UBSan subsequently passes with leak detection
disabled. No successful leak-check claim is made.

## 10. Not executed

No guest assertion, macOS black-box comparison, MIDI server, ALSA transport,
cross-process route, hardware endpoint, hotplug, BLE/network, timestamp scheduler,
realtime policy or physical latency/jitter measurement ran. The guest setup
blocker remains. Native CF adapter results do not substitute for guest CF or
the linked framework executing.

## 11. Review and corrections

Root independently reviewed packet arithmetic, owner retirement/draining and
registration. Requested cases were added for source/client removal, active
disconnect/reconnect, self-disposal and atomic fanout failure. Tests identify
actual removal before releasing a paused callback rather than assuming progress
from a sleep. The host CF-release reentry hook has atomic publication to avoid
introducing an adapter race. No temporary product logging, dependency edit or
noncontract public function was added. Outside-subset inherited stubs remain
explicitly unqualified.

## 12. Limits

Send/Received lack an allocation-size argument and require complete readable
caller lists. Arithmetic bounds cannot establish arbitrary pointer validity.
Bytes are transported as supplied; a valid MIDI stream remains a caller
precondition. Add creates separate packets without promising coalescence.
Zero-byte Add and duplicate-connect rejection are documented local boundaries,
not claimed macOS quirks. Resource caps are local implementation limits.

Callbacks must return normally. Throwing C++ callbacks are contained to retire
active ownership, not counted as successful delivery. Disposal waits depend on
callback progress. IDs/names are local, and there is no persistent ID assignment.
The README lists unsupported APIs. No full CoreMIDI/realtime qualification is
claimed.

## 13. Dependencies and cleanup

Production uses existing CoreFoundation, libc++ and system threading. No external
library/submodule pin/service/hardware access was introduced. Tests dispose
objects/connections; the router joins its worker on normal process exit. Host
adapters remain test-only. Build products/evidence are under campaign.

A future ALSA lane needs an implemented backend, working current guest, recorded
kernel/libasound versions, accessible `/dev/snd/seq`, isolated original loopback
endpoints and tested lifetime/hotplug/clock mapping. These are prerequisites, not
evidence of an implemented or executed backend.

## 14. Next work

Record separate host, ABI, framework-link and unexecuted-guest capability evidence.
Run the linked driver when a matching guest can launch. Creator-runloop
notifications and a clock-mapped scheduler need separate tested implementations.
ALSA/server behavior needs transport tests; local virtual routing does not imply
hardware support. Proceed with the assigned Wave 08 graphics work.

## 15. Instructions for continuation

Read the test README before interpreting the marker. Preserve negative,
ownership/capacity assertions. Keep adapters out of guest/framework targets.
Preserve timestamps and require explicit conversion to AU render sample offsets.
Do not convert timeout, compile or link into guest/hardware execution evidence.

Final key source SHA256:

| File | SHA256 |
| --- | --- |
| `src/frameworks/CoreMIDI/include/CoreMIDI/MIDI1.h` | `bdeee98a4f81305ef75e7326f4035cb98bd7630f46e0c46e2aace650007f8034` |
| `src/frameworks/CoreMIDI/src/MIDI1.cpp` | `3adad74010c4379de667986966ea92bc1448b5ef43efc58ec310c94339cf0805` |
| `tests/maclinx/coremidi/midi_contracts.cpp` | `60895dbe0112e18fec3c4c49ca41323c2201cd7d4f3c151558a530a4544f161a` |
| `tests/maclinx/coremidi/abi_layout.c` | `4f237fc4c8da9017a5823b7b2b24c50dbf50591e0d0faa0c3189b4dc6e8f4b5b` |

No commit/push was made by this worker.
