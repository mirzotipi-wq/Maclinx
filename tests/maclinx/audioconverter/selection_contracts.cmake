# Production entry-point rejection and default-factory routing only. FFmpeg and
# default construction are recording/declaration adapters, not codec evidence.
if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    set(CONVERTER_TEST_DIR "${CMAKE_CURRENT_LIST_DIR}")
    if (NOT EXISTS "${MACLINX_ROOT}/src/external/libdispatch/src/BlocksRuntime/data.c")
        message(FATAL_ERROR "Missing pinned Blocks runtime data. Run: git submodule update --init --depth 1 -- src/external/libdispatch")
    endif()
    maclinx_test(audio_converter_selection "${CONVERTER_TEST_DIR}/selection_contracts.cpp"
        "${MACLINX_ROOT}/src/CoreAudio/AudioToolbox/AudioConverter.cpp"
        "${MACLINX_ROOT}/src/external/libdispatch/src/BlocksRuntime/data.c")
    target_include_directories(audio_converter_selection PRIVATE
        "${CONVERTER_TEST_DIR}/host_shim"
        "${MACLINX_ROOT}/tests/maclinx/audiounit/host_shim"
        "${MACLINX_ROOT}/src/CoreAudio/include"
        "${MACLINX_ROOT}/src/CoreAudio/include/AudioToolbox"
        "${MACLINX_ROOT}/src/CoreAudio/AudioToolbox"
        "${MACLINX_ROOT}/src/frameworks/CoreServices/include")
    target_compile_options(audio_converter_selection PRIVATE -fblocks
        -Wno-nullability-completeness -ffunction-sections -fdata-sections)
    target_link_options(audio_converter_selection PRIVATE -Wl,--gc-sections)
    target_compile_definitions(audio_converter_selection PRIVATE __LITTLE_ENDIAN__=1)
    maclinx_instrument(audio_converter_selection)
endif()
