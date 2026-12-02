# Production public tempo/type wrappers and production event model; construction
# and platform dependencies are explicit adapters (see README.md).
set(MUSIC_TIME_TEST_DIR "${CMAKE_CURRENT_LIST_DIR}")
maclinx_test(audio_music_time
    "${MUSIC_TIME_TEST_DIR}/contracts.cpp"
    "${MUSIC_TIME_TEST_DIR}/host_fixture.cpp"
    "${MACLINX_ROOT}/src/CoreAudio/AudioToolbox/MusicSequenceTime.cpp")
target_include_directories(audio_music_time PRIVATE
    "${MUSIC_TIME_TEST_DIR}/host_shim"
    "${MACLINX_ROOT}/src/CoreAudio/include"
    "${MACLINX_ROOT}/src/CoreAudio/AudioToolbox")
maclinx_instrument(audio_music_time)
