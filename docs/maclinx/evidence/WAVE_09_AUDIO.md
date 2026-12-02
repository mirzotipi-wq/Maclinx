# Wave 09 — WP088 requested PCM extraction

## 1. Investigated

Read repository instructions, Wave08 specialist evidence and Studio graphics documentation; reviewed actual AV reader/asset/demux owners, AVAudioFormat settings, native/codec AudioConverter paths and CoreMedia buffer construction. Read-only StudioGraphics helper/view review found no new actionable defect. No timing/vDSP implementation was edited.

## 2. Discovered

Non-nil audio output settings fell through to stored packets because only video selected decoding. AudioConverter's codec path swallowed input-callback errors. Independent review additionally found that temporary exhaustion after100 or1025 frames stranded ready PCM below the internal1024-frame encoder chunk.

## 3. Implemented

Non-nil audio settings select a persistent public AudioConverter. Validated settings go through AVAudioFormat; source rate/channels supply omitted values, while representation defaults remain delegated. The source ASBD and cookie feed the converter. Packet memory stays alive until the next callback. Output is bounded to4096 frames/1MiB and its status, pointer, channels, frame and byte counts are checked before PCM sample construction. Frame timing, range trimming, EOF drain and cancellation are explicit. Derived timestamps are checked. Partial initialization cleans up safely.

The lower converter preserves callback OSStatus and actual output count. Temporary exhaustion permits its existing PCM encoder to emit a short available tail, without setting EOF or flushing decoder/resampler. Retry remains possible. No independent decoder or false compressed fallback was introduced.

## 4. Files

Production: AVFoundation/src/AVAssetReaderTrackOutput.m and its public header; CoreAudio/AudioToolbox/AudioConverterImpl.cpp/.h. Original tests/docs: tests/maclinx/avfoundation/reader_pcm_contracts.m, reader_flac_fixture.h, generate_reader_fixture.py and PCM_READER.md. Root authorized the directly relevant lower files and owns integration/commits. No submodule changes.

## 5. Public references/provenance

- https://developer.apple.com/documentation/avfoundation/avassetreadertrackoutput
- https://developer.apple.com/documentation/avfoundation/avassetreadertrackoutput/outputsettings
- https://developer.apple.com/documentation/avfoundation/avassetreaderoutput/copynextsamplebuffer().md
- https://developer.apple.com/documentation/avfoundation/avassetreader/timerange.md
- https://developer.apple.com/documentation/avfaudio/avaudioformat/init(settings:).md
- https://developer.apple.com/documentation/audiotoolbox/audioconvertercomplexinputdataproc
- https://developer.apple.com/documentation/audiotoolbox/audio-converter-services
- https://developer.apple.com/library/archive/documentation/AudioVideo/Conceptual/AVFoundationPG/Articles/05_Export.html

All implementation/tests are original, from public contracts and existing repository layering. Fixtures contain arithmetic sample sequences only. No restricted Apple source, CoreCrypto, Logic Pro material, disassembly, external recording or copied third-party implementation was used.

## 6. Architecture

Preserve AVFoundation→public AudioConverter→existing native PCM/FFmpeg. AVFoundation already reexports AVFAudio, whose public format initializer owns defaults. Nil settings preserve stored packets. AudioConverter returns the exact callback status; the existing reader NSError mechanism carries numeric lower OSStatus in its description, retaining its generic code. Class ivar ABI is unchanged; new state lives behind the existing state pointer.

## 7. Commands/evidence

After sourcing campaign/env.sh, ran `python3 tests/maclinx/avfoundation/generate_reader_fixture.py` and `python3 campaign/wave09-audio/compile.py` (the latter absolute path is $CAMPAIGN/wave09-audio/compile.py). Exact argument arrays, logs, return codes and source/object hashes are in campaign/wave09-audio/compile-report.json. Clang19.1.7 targets the actual source SDK and x86_64-apple-macos11.0. Reader/probe use -Wall -Wextra -Werror; lower converter uses root's established framework command and retains inherited warnings. llvm-readobj confirms actual Mach-O objects. Scoped whitespace checks pass. Final source hashes: campaign/wave09-audio-sources.sha256.

## 8. Passed

Final reader/probe strict compilation and actual lower converter compilation pass. Host FFmpeg7.1.5 verified exact lossless fixture roundtrip; this validates media only. The826-byte FLAC SHA256 is77cad6f30b019579182621d040bb738727f8405358180c37875f98d7da731b37; original PCM SHA256 is77a827a1eb39fe0df7ee41a8f664326a1bcc747376504be4872a76daef38c642.

Root separately rebuilt/linked all32 AudioToolbox units and linked20 selected complete current AV owners plus current CMTime3/probe without the old AVFoundation dylib. Root report: campaign/wave09-reader-current/report.json. Executable SHA256:6bbad8cf78fe7afe0b3867ad4d3bf707d278f1eedc6be6b481396cefebb4ee8f. These are link results, not execution.

## 9. Failed

An attempted full-converter -Werror compile exposes13 inherited diagnostics: #warning directives, signed comparisons, deprecated av_init_packet, indentation and unused private fields. Recorded in compile-converter-strict.log; no warning suppression or broad cleanup was used. The established framework compile passes. Review rejected the initial aligned2048-only error case; tests/code now cover100/1025/2048. No assertion was weakened.

## 10. Not executed

No guest assertion ran. The public probe checks exact8193-frame WAV→float32 LE/BE and packed24 BE, metadata/frame-byte consistency, a999-frame range starting at17, retained samples after output destruction, original FLAC conversion/passthrough, defaults, invalid settings and reader states. Converter checks include immediate error, partial output, canaries, retry and EOF. Guest runtime remains absent; no audible output, recording, device/display timing, full asset compatibility or macOS comparison is claimed.

## 11. Independent review

Root identified PCM-only flag interpretation, derived PTS validity and later discontinuity limitations. Flags and derived checks are corrected; the continuous-stream subset is documented. DSP found the short-tail error and confirmed the revised local-error/partial-PCM path returns available bytes without EOF/drain changes and permits retry. DSP found no additional actionable packet-borrow or CMBlockBuffer lifetime issue. These findings are source review, not executed guest coverage.

## 12. Limits

Supported subset: continuous interleaved streams,1–32 channels, positive integral output rates through INT32_MAX, signed8/16/24/32 or float32/64 PCM. Noninterleaved source PCM/output, channel-layout and other unsupported settings fail explicitly. Actual conversion/codec availability belongs to AudioToolbox. Defaults are delegated, not independently qualified.

Later PTS discontinuities/gaps/overlaps and codec priming/gapless edit metadata are not reconstructed. Output advances from first PTS plus converted frames. Resampling/channel-mapping numerics, OOM and extreme timestamp runtime paths remain unqualified. Existing demux EOF/I/O-error conflation, stored-PCM packet metadata and general reader concurrency remain outside scope. Calls on one output must be serialized.

## 13. Integration dependencies

Public manifest av-reader-pcm is registered by root. Source is reader_pcm_contracts.m; fixture embedded, no arguments/staging. Success requires exit0 plus `PASS reader-pcm-contracts checks=`; watchdog30s, external timeout40s recommended. Real AVFAudio, current AudioToolbox, Foundation/CoreMedia/CoreVideo/CoreGraphics/VideoToolbox/System/objc and media bridges are required. Root's lower dependency fixture remains explicitly identified. Missing capabilities cannot emit a pass.

## 14. Next wave

Execute the original probe in a matching guest; qualify discontinuities/priming and demux errors at their responsible layers separately. Integrate Studio through a narrow control API using public AudioToolbox/AudioUnit/CoreMIDI, keeping offline and device evidence distinct.

## 15. How to proceed

Match source/artifact hashes, retain nonzero exits/missing final markers, and use original public fixtures without placeholder exports. Agree the Studio C header before integration edits; control-thread render-ahead is acceptable when labeled, and realtime callbacks copy preallocated storage only. No commits/pushes by this worker.
