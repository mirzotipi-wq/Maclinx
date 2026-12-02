# Explicit converter selection boundary

Apple's public `AudioConverterNewSpecific` reference says the class descriptions
choose the codec to instantiate. The `AudioClassDescription` fields identify the
type, subtype, and manufacturer. An unconditional call to `AudioConverterNew`
loses that constraint and can return a converter for a different implementation.

The current `AudioConverter::create` selects compressed codecs using
`avcodec_find_decoder` and `avcodec_find_encoder` with format-derived IDs. It has
no class-to-backend mapping and does not instantiate AudioCodec components.
Consequently, this bounded change returns
`kAudioConverterErr_OperationNotSupported` for an explicit nonempty request. It
does not claim that this is Apple's exact error for a missing codec. Supporting
selection requires a codec identity/instantiation path first; a manufacturer
alias for the default FFmpeg implementation would not establish that path.

Required null arguments return `paramErr`, and the output is cleared on failure,
matching this project's existing `AudioConverter::create` convention. The
preexisting zero-count delegation is unchanged; the public reference found does
not specify zero-count semantics, and the test does not assert Apple behavior
for that case.

## Evidence boundaries

`selection_contracts.cpp` compiles and executes the actual
`AudioConverter.cpp` C entry points. A recording implementation of the internal
default factory checks that an explicit request does not reach it. Declaration
adapters allow the production internal header to be parsed without FFmpeg.
Unused conversion methods are removed with function-section garbage collection.
The existing libdispatch BlocksRuntime data definitions satisfy a retained global
block reference in sanitized builds. No block is invoked. No codec is
instantiated and no FFmpeg layout or functionality is tested.

The initial implementation fails eight of eighteen assertions: each of the two
explicit list lengths wrongly succeeds, returns a default handle and calls the
default factory, and a nonzero count with a null list wrongly succeeds and
returns a handle. The fixed entry point passes all eighteen assertions. Ordinary
`AudioConverterNew` forwarding and its backend error propagation remain covered.
Existing sample conversion tests remain in `tests/src/audioconverter_pcm.c`;
this isolated host test does not replace their guest execution.

The host CMake integration is:

```cmake
include("${CMAKE_CURRENT_SOURCE_DIR}/audioconverter/selection_contracts.cmake")
```

This target requires Clang because the production translation unit uses Blocks.

## Provenance

Sources consulted only as public API contracts:

- https://developer.apple.com/documentation/audiotoolbox/audioconverternewspecific(_:_:_:_:_:)
- https://developer.apple.com/documentation/coreaudiotypes/audioclassdescription/mmanufacturer
- https://developer.apple.com/documentation/audiotoolbox/audio-converter-services

Implementation and synthetic identifiers are original. The host target links
the repository's existing libdispatch BlocksRuntime `data.c` (Apache 2.0 with
Runtime Library Exception); no external code is copied into the change. No
restricted source, disassembly, or macOS black-box trace was used.
