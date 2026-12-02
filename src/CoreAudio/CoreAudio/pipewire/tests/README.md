# Experimental PipeWire HAL contracts

`PWContractsTest.cpp` exercises private production predicates and accounting
without a PipeWire server or Darwin runtime. Build with:

```sh
g++ -std=c++17 -Wall -Wextra -Werror -pedantic -pthread \
  src/CoreAudio/CoreAudio/pipewire/tests/PWContractsTest.cpp -o /tmp/pw-contracts
/tmp/pw-contracts
```

The format field fixture is an ordinary C++ structure with synthetic flag values.
It tests the actual templated validator, not Core Audio ABI compatibility.
PWConfig supplies the real public constants when compiling the backend.

Tests cover 44.1/48/88.2/96 kHz; all channel counts 1–64; native/opposite endian;
optional packed flags; unsupported flags; NaN/infinite/fractional/overflowing
rates; exact float32 frame/packet geometry; and rejected integer/planar/padded
layouts. Geometry checks exercise every block size from 32 to 1024 frames,
the 4096 upper endpoint, byte alignment and integer overflow. The backend's
advertised and accepted interval is **64–4096 frames**, inclusive. A 32-frame
property request is rejected; 32-frame progress accounting is still tested.

Device progress is the maximum of absolute per-stream submitted/delivered frame
endpoints. A new stream starts at the current frontier. Tests cover concurrent
IOProcs, a late stream, monotonic publication, frame units, saturating arithmetic,
requested timestamp fields, stopped-clock rejection and concurrent ownership
extraction. The stop test joins a callback that reenters
the registry after extraction, and checks failed preparation retains ownership.
These tests do not run the full PipeWire pump, a HAL listener or physical audio.

The production output helper zeroes the bounded output span before calling the
IOProc. Its status is ignored as documented; a nonzero status alone does not
erase valid output. Self-stop returns zero submission bytes and malformed fixed
PCM metadata requests a stop. Replacement pointers are never dereferenced.
Tests execute this exact render/finalize sequence, including guard bytes,
self-stop, a deliberately invalid replacement pointer and oversized metadata.
Returning a dequeued PipeWire buffer with zero bytes releases that buffer; it
does not submit further audio after the callback has requested a stop.

Live rate/format/buffer renegotiation is not implemented: changes are rejected
while a registered stream is active. Requested geometry is not proof of the
server's negotiated quantum or physical latency. The software clock does not
account for queue/resampler delay, xruns, device clock drift or rate-change epochs.
Its host timestamp is sampled at query time rather than correlated at the audio
hardware. Existing stream callback timestamps are delay-based estimates too.
Native PipeWire remains experimental and disabled by default.

## Public references and provenance

The code and tests are original. Public API contracts informed the units and
layout rules; no external implementation or test fixtures were copied.

- [Apple AudioTimeStamp.mSampleTime](https://developer.apple.com/documentation/coreaudiotypes/audiotimestamp/msampletime): frame time units.
- [Apple AudioDeviceGetCurrentTime](https://developer.apple.com/documentation/coreaudio/audiodevicegetcurrenttime(_:_:)): requested/valid representations and stopped-device failure.
- [Apple AudioStreamBasicDescription](https://developer.apple.com/documentation/coreaudiotypes/audiostreambasicdescription): sample/frame/packet and byte-stride meanings.
- [Apple AudioDeviceIOProc](https://developer.apple.com/documentation/coreaudio/audiodeviceioproc): initially zeroed output, unchanged fixed-PCM metadata and unused return status.
- [Apple AudioHardwareDevice](https://developer.apple.com/documentation/coreaudio/audiohardwaredevice): inclusive buffer frame-size limits.
- [PipeWire time snapshot](https://docs.pipewire.org/structpw__time.html): graph timing, stream queueing and resampling are distinct quantities.
- [PipeWire thread loop](https://docs.pipewire.org/page_thread_loop.html): callback lock ownership and stopping outside the loop lock.
- [PipeWire raw audio parameters](https://docs.pipewire.org/audio_2raw_8h.html): native float formats and channel-position bounds.

No guest runtime, hardware latency, server negotiation, Apple framework behavior
or proprietary application compatibility is claimed by this test target.
