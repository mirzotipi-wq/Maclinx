# Executes the actual production PCMConverter and its private resampling layer.
set(PCM_RESAMPLING_TEST_DIR "${CMAKE_CURRENT_LIST_DIR}")
maclinx_test(audio_pcm_resampling
    "${PCM_RESAMPLING_TEST_DIR}/contracts.cpp"
    "${MACLINX_ROOT}/src/CoreAudio/AudioToolbox/PCMConverter.cpp")
target_include_directories(audio_pcm_resampling PRIVATE
    "${PCM_RESAMPLING_TEST_DIR}/host_shim"
    "${MACLINX_ROOT}/tests/maclinx/audiounit/host_shim"
    "${MACLINX_ROOT}/src/CoreAudio/include"
    "${MACLINX_ROOT}/src/CoreAudio/include/AudioToolbox"
    "${MACLINX_ROOT}/src/CoreAudio/AudioToolbox")
target_compile_definitions(audio_pcm_resampling PRIVATE _Nonnull= _Nullable=)
target_compile_options(audio_pcm_resampling PRIVATE -Wno-multichar)
maclinx_instrument(audio_pcm_resampling)

maclinx_test(audio_pcm_rate_bounds
    "${PCM_RESAMPLING_TEST_DIR}/rate_bounds.cpp"
    "${MACLINX_ROOT}/src/CoreAudio/AudioToolbox/PCMConverter.cpp")
target_include_directories(audio_pcm_rate_bounds PRIVATE
    "${PCM_RESAMPLING_TEST_DIR}/host_shim"
    "${MACLINX_ROOT}/tests/maclinx/audiounit/host_shim"
    "${MACLINX_ROOT}/src/CoreAudio/include"
    "${MACLINX_ROOT}/src/CoreAudio/include/AudioToolbox"
    "${MACLINX_ROOT}/src/CoreAudio/AudioToolbox")
target_compile_definitions(audio_pcm_rate_bounds PRIVATE _Nonnull= _Nullable=)
target_compile_options(audio_pcm_rate_bounds PRIVATE -Wno-multichar)
maclinx_instrument(audio_pcm_rate_bounds)
if (MACLINX_SANITIZERS)
    target_compile_options(audio_pcm_rate_bounds PRIVATE -fsanitize=float-cast-overflow)
    target_link_options(audio_pcm_rate_bounds PRIVATE -fsanitize=float-cast-overflow)
endif()
