# Execute fixed-point conversions in the production converter, using only
# declaration adapters for the host's missing Darwin platform headers.
set(PCM_FIXEDPOINT_TEST_DIR "${CMAKE_CURRENT_LIST_DIR}")
maclinx_test(audio_pcm_fixedpoint
    "${PCM_FIXEDPOINT_TEST_DIR}/contracts.cpp"
    "${MACLINX_ROOT}/src/CoreAudio/AudioToolbox/PCMConverter.cpp")
target_include_directories(audio_pcm_fixedpoint PRIVATE
    "${PCM_FIXEDPOINT_TEST_DIR}/host_shim"
    "${MACLINX_ROOT}/tests/maclinx/audiounit/host_shim"
    "${MACLINX_ROOT}/src/CoreAudio/include"
    "${MACLINX_ROOT}/src/CoreAudio/include/AudioToolbox"
    "${MACLINX_ROOT}/src/CoreAudio/AudioToolbox")
target_compile_definitions(audio_pcm_fixedpoint PRIVATE
    _Nonnull= _Nullable= _Null_unspecified=)
target_compile_options(audio_pcm_fixedpoint PRIVATE -Wno-multichar)
maclinx_instrument(audio_pcm_fixedpoint)
