# Public sources and implementation provenance

All new code and synthetic inputs in this campaign were independently written.
Public interfaces, standards, mathematical definitions and the existing
repository informed the work. No Logic Pro executable, installer, bundle,
imports, artwork, proprietary algorithms or restricted Apple source was used.
No external implementation was transcribed. Inherited components retain their
existing licenses; no new production implementation dependency was introduced.

## Source register

| Source | Permitted use in this campaign | Evidence location |
| --- | --- | --- |
| [Darling public repository](https://github.com/darlinghq/darling) and this Maclinx baseline | Existing implementation/layering, pinned build inputs, public interface declarations | Architecture; Wave 01 notes; exact gitlinks |
| [Darling build documentation](https://docs.darlinghq.org/build-instructions.html) | Linux prerequisite/build procedure | BUILD_STATUS; Wave 01/03 |
| [Darling guest-testing guide](https://github.com/darlinghq/darling-skills) | Source SDK versus installed libraries, signing, bounded guest runs and cleanup | Wave 03/04; probe READMEs |
| [Darling public release v0.1.20260608](https://github.com/darlinghq/darling/releases/tag/v0.1.20260608) | Explicitly identified older-release link fixture, privately extracted and digest checked | BUILD_STATUS; Wave 04 |
| [Apple Mach-O overview](https://developer.apple.com/library/archive/documentation/DeveloperTools/Conceptual/MachORuntime/Reference/reference.html) and public Mach-O declarations | File metadata, architecture, dylib and classic symbol-table contracts | Diagnostics README; Wave 02 DSP notes |
| [LLVM tool documentation](https://llvm.org/docs/CommandGuide/) | Independently inspect original compiler/linker output | Runtime fixtures README; Wave 03 DSP notes |
| [Objective-C runtime](https://developer.apple.com/documentation/objectivec/objective-c-runtime) | Class/category/protocol registration and dispatch contracts | Runtime README |
| [Foundation](https://developer.apple.com/documentation/foundation) | Values, collections, ownership, Unicode, plist, resource, scheduling and document APIs | Foundation READMEs; Wave 04 notes |
| [Core Foundation](https://developer.apple.com/documentation/corefoundation) | Collections, callbacks, encodings, data, property lists and date/calendar contracts | CF_CONTRACTS.md |
| [AppKit](https://developer.apple.com/documentation/appkit) | Original window/control/drawing/document workload | AppKit workload README |
| [Core Audio](https://developer.apple.com/documentation/coreaudio) | Public HAL property, format, listener and timestamp contracts | Audio wave notes and tests |
| [Audio Toolbox](https://developer.apple.com/documentation/audiotoolbox) | Component/AU v2 dispatch, PCM and rendering contracts | Audio Unit workload/test documentation |
| [Core MIDI](https://developer.apple.com/documentation/coremidi) | Documented packet/client/port/endpoint interfaces and timestamps | MIDI wave notes and tests |
| [Core Video](https://developer.apple.com/documentation/corevideo) | Display-link lifecycle and pixel-buffer contracts | Graphics wave notes |
| [Core Media](https://developer.apple.com/documentation/coremedia) | Video-description matching, extension values, geometry and distinct attachment-copy contracts | Wave 08; PIXELMEDIA.md |
| [Linux DRM render nodes](https://docs.kernel.org/gpu/drm-uapi.html#render-nodes) and [Khronos Vulkaninfo](https://github.com/KhronosGroup/Vulkan-Tools/blob/main/vulkaninfo/vulkaninfo.md) | Read-only graphics prerequisite observations; no inferred execution | Graphics diagnostics; Wave 08 |
| [Ubuntu LLVM18 package files](https://packages.ubuntu.com/noble-updates/amd64/lld-18/filelist) | Versioned Darwin-linker discovery after a reproduced CI prerequisite failure | Wave 08 CI evidence |
| [Accelerate](https://developer.apple.com/documentation/accelerate) | Public vDSP types, numerical API semantics and window/transform definitions | DSP wave notes and independent oracles |
| [PulseAudio API](https://www.freedesktop.org/software/pulseaudio/doxygen/) | Existing backend's stream/error/format contracts | Audio backend evidence |
| [PipeWire API](https://docs.pipewire.org/) | Native bridge format, stream and timing contracts | PipeWire evidence |
| [Microsoft WAVEFORMATEX](https://learn.microsoft.com/en-us/windows/win32/api/mmeapi/ns-mmeapi-waveformatex) and [WAVEFORMATEXTENSIBLE](https://learn.microsoft.com/en-us/windows/win32/api/mmreg/ns-mmreg-waveformatextensible) | Bounded RIFF/WAV validation and PCM interpretation | Diagnostics/audio.py; Wave 02 audio notes |

The individual evidence notes carry more specific API links, expected behavior,
commands and caveats. A source appearing in this registry does not mean every
API in its framework has been implemented or tested.

## Original test vectors and application material

Mach-O inputs are small authored C programs. Corrupt files are generated from
explicit synthetic structures. Unicode/property-list/bundle/document inputs are
created by the probes. Signal and waveform fixtures derive from the sine
definition and independent hand-calculated extrema. Numerical transform tests
use independent finite sums and known special cases, not another implementation's
internal algorithm. No measured macOS behavioral trace was newly obtained.

The Maclinx Studio Reference Workload uses original names, project format,
controls, signals and effects. Its purpose is general API validation; it does
not reproduce a commercial application's design or internal behavior.

## Licensing and dependency boundaries

New original files use the repository's GPL-3.0-or-later convention where a file
license is stated. Existing framework files retain their original notices.
LLVM, CMake, Python and Linux development packages are build/test tools; their
implementations are not copied into the compatibility layer. The public Darling
binary fixture is not committed or bundled into the reference application.
Submodule URL repair changes origins, not revisions or inherited licenses.

No restricted crypto component was inspected or modified to implement this
campaign. A future change to such a component must follow the repository's
component-specific review rules independently of this work.
# Wave09 numerical and media additions

Original implementations and fixtures follow the public Apple vDSP FFT/window,
CMTime/range/mapping, AVAssetReader/AVAudioFormat and AudioConverter contracts.
Exact links, mathematical definitions and original fixture generation are in
`tests/maclinx/accelerate/README.md`, `tests/maclinx/coremedia/README.md`,
`tests/maclinx/avfoundation/PCM_READER.md` and the Wave09 specialist reports.
No external algorithm implementation was copied; existing source licenses and
dependency pins remain unchanged. The small embedded lossless fixture was
generated from original arithmetic samples using FFmpeg and checked by an
independent host round trip. That check is fixture evidence, not framework
decoding or proprietary application evidence.

## Wave 10 integration additions

The original Studio engine uses the public AudioUnit, AudioQueue, AudioFile/
ExtAudioFile and CoreMIDI APIs. Exact contract links and application limits are
in `tests/maclinx/integration/STUDIO_AUDIO.md`; project serialization and
actual-buffer preview contracts are in the AppKit documentation and Wave 10
specialist reports. Its shared mixing oracle uses independently evaluated sine
and constant-power pan equations. The 65,536-byte native PCM artifact is
generated from original arithmetic/DSP inputs, not a recording or Apple asset.
No external implementation or new production library was introduced.

The final app packages its original executable, generated Info.plist, provenance
and repository license. The identified older Darling link libraries are not
bundled into that application. Compiling/linking/signing it is not guest or
physical audio execution evidence.
