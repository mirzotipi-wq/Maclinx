# AVAssetReader requested PCM contracts

This original guest probe exercises `AVAssetReaderTrackOutput` through its public
API and tests the lower `AudioConverter` callback contract independently. The
production reader delegates settings interpretation to `AVAudioFormat` and all
sample conversion to `AudioConverter`. It does not contain a second decoder or
use a native host decoder in place of the public framework call.

## Production scope

A non-nil audio settings dictionary selects the PCM path. The reader validates
numeric values and supported keys, fills omitted rate/channel values from the
source, and lets `AVAudioFormat initWithSettings:` interpret representation
defaults. It copies the source ASBD, sets a decompression cookie through
`AudioConverterSetProperty` when present, and keeps a converter for the output's
lifetime. Nil settings retain the existing stored-packet path.

The current subset supports continuous interleaved streams, 1–32 channels,
positive integral output sample rates through `INT32_MAX`, signed integer
8/16/24/32-bit PCM and 32/64-bit floating PCM. Actual source codec/rate/channel
conversion availability remains the responsibility of AudioToolbox. A failed
configuration or conversion returns no sample and fails the reader; compressed
packets cannot fall through as successful requested PCM. The reader's existing
error mechanism includes the lower OSStatus in its error description.

Noninterleaved source PCM/output, channel-layout settings, other unsupported
keys, and unsupported numeric representations fail explicitly. Sample-rate
conversion and channel mapping use the existing converter; the guest fixtures
below do not qualify their numerical behavior. Default representation behavior
is delegated to the existing public `AVAudioFormat` implementation; no new
claim about Apple's exact omitted-bit-depth default is made.

Each output allocation has at most 4096 frames and 1 MiB of storage. Converter
output counts, channel count, pointer and byte length must agree before a
sample buffer is created. The packet callback retains its borrowed storage
until its next invocation, supplies at most the requested number of PCM frames,
and supplies a whole compressed packet with its description. End-of-input is
reported as zero packets with success; conversion drains before reader
completion. Cancellation prevents further samples from being returned.

Sample counts and durations describe PCM frames, not demux packets. Finite
reader/source ranges trim on frame boundaries; a positive-infinite duration
keeps its lower bound. Timestamps are checked after addition. The output clock
advances from the first packet's timestamp by converted frame count: later
discontinuities, gaps/overlaps, codec-specific priming and gapless edit metadata
remain unsupported. This is file sample extraction, with no device, playback,
hardware-clock, latency or realtime claim. Callers serialize reads of one
output. The existing demux interface still combines I/O failure with EOF.

## Original fixtures and assertions

`reader_pcm_contracts.m` writes an 8193-frame, 48 kHz stereo PCM WAV from two
integer arithmetic sequences. It reads it as float32 little/big endian and
packed signed24 big endian, checking every sample, declared format, frame and
byte count, timestamps and durations. The deliberately uneven frame count pins
the final tail. A finite range begins at frame 17 and returns exactly 999 frames.
A retained first sample must keep identical bytes after further reads and
reader/output destruction.

The embedded FLAC contains 513 frames of the same original sequences. The
probe requests float32 and verifies exact decoded values, then separately
requests nil settings and verifies that stored FLAC remains FLAC. There is no
external recording or proprietary application data. `generate_reader_fixture.py`
reproduces the header with the host FFmpeg CLI and verifies a lossless roundtrip.
That generator check verifies the fixture only; it does not execute Maclinx.

The converter regression uses a CBR mu-law input and a distinctive input-callback
error. It checks immediate failure, failure after 100, 1025 and 2048 frames of
pending output, and a successful retry followed by EOF. The nonmultiples of the
internal 1024-frame encoder block pin the available short PCM tail. A temporary
error does not mark input ended or flush the decoder/resampler. It independently asserts the returned
OSStatus, actual output packet and byte counts, silence values and untouched
canaries. Returning success after an input error fails this regression.

Additional guest checks cover unknown/reading/completed/cancelled reader states,
format-only PCM settings, wrong format IDs, zero/nonfinite/non-numeric rates,
negative/fractional channels, unsupported depths, invalid float/depth pairs,
and non-numeric setting objects. Noninterleaved and channel-layout rejection
checks are explicitly about Maclinx's present subset; those are not assertions
that Apple rejects otherwise valid configurations.

## Running and interpreting results

Link `reader_pcm_contracts.m` with current AVFoundation/AVFAudio, AudioToolbox,
CoreMedia and Foundation. It requires the real host media bridge and FLAC/mu-law
codec support. The fixture header is compiled into the executable; no media
arguments or external fixture staging are required. Root owns the build manifest.

The probe has unbuffered output, a 30-second watchdog and bounded read loops.
Success requires exit 0 and `PASS reader-pcm-contracts checks=`. It does not emit
a pass for missing dependencies. Compilation/linkage and any host-only fixture
check are separate evidence; without guest execution no framework assertion has
passed. Recommended external runner timeout is 40 seconds.

## Public references and provenance

- [Track-output contract](https://developer.apple.com/documentation/avfoundation/avassetreadertrackoutput): non-nil audio settings request linear PCM.
- [Output settings](https://developer.apple.com/documentation/avfoundation/avassetreadertrackoutput/outputsettings): stored format versus decoded samples.
- [Reader samples](https://developer.apple.com/documentation/avfoundation/avassetreaderoutput/copynextsamplebuffer()): nil on completion/error and status inspection.
- [Reader time range](https://developer.apple.com/documentation/avfoundation/avassetreader/timerange).
- [AVAudioFormat settings](https://developer.apple.com/documentation/avfaudio/avaudioformat/init(settings:)).
- [Converter input callback](https://developer.apple.com/documentation/audiotoolbox/audioconvertercomplexinputdataproc): borrowed-buffer lifetime, zero-packet EOF and callback-error propagation.
- [Audio Converter Services](https://developer.apple.com/documentation/audiotoolbox/audio-converter-services).
- [Apple's public asset-reading guide](https://developer.apple.com/library/archive/documentation/AudioVideo/Conceptual/AVFoundationPG/Articles/05_Export.html): format-only PCM reader settings.

Implementation and test code are original, based on public contracts and the
existing repository's layering. No restricted Apple implementation, CoreCrypto,
Logic Pro material, disassembly, external recording or copied third-party
implementation was used.
