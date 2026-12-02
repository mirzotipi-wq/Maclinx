cmake_minimum_required(VERSION 3.19)
project(maclinx_host_contracts LANGUAGES C CXX)

# A fast Linux-only lane compiling actual inherited implementation files.
# This project does not replace the top-level build or execute a Mach-O guest.
if (NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "Maclinx contract validation requires Linux")
endif()
get_filename_component(MACLINX_ROOT "../.." ABSOLUTE)
enable_testing()
find_package(Threads REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
option(MACLINX_SANITIZERS "Instrument audio and numerical host tests with ASan/UBSan" OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

function(maclinx_test name)
    add_executable(${name} ${ARGN})
    target_compile_options(${name} PRIVATE -UNDEBUG)
    target_link_libraries(${name} PRIVATE Threads::Threads)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 30 LABELS "linux-host")
endfunction()

function(maclinx_instrument name)
    if (MACLINX_SANITIZERS)
        target_compile_options(${name} PRIVATE -fsanitize=address,undefined
            -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
        target_link_options(${name} PRIVATE -fsanitize=address,undefined)
    endif()
endfunction()

set(MLDR "${MACLINX_ROOT}/src/startup/mldr")
foreach(header mach-o/loader.h mach/machine.h mach/vm_prot.h architecture/byte_order.h)
    if (NOT EXISTS "${MLDR}/include/${header}")
        message(FATAL_ERROR "Missing pinned loader interface ${header}. Run: git submodule update --init --depth 1 -- src/external/architecture src/external/cctools src/external/xnu")
    endif()
endforeach()
foreach(name fat_slice socket_bitmap exec_policy image_protection)
    maclinx_test(mldr_${name} "${MACLINX_ROOT}/tests/mldr/${name}.c" "${MLDR}/${name}.c")
    target_include_directories(mldr_${name} PRIVATE "${MLDR}")
endforeach()
set_tests_properties(mldr_image_protection PROPERTIES SKIP_RETURN_CODE 77)
maclinx_test(mldr_thread_stack "${MACLINX_ROOT}/tests/mldr/thread_stack.c" "${MLDR}/elfcalls/thread_stack.c")
target_include_directories(mldr_thread_stack PRIVATE "${MLDR}/elfcalls")
maclinx_test(mldr_native_fork "${MACLINX_ROOT}/tests/mldr/native_fork.c"
    "${MLDR}/elfcalls/native_fork.c" "${MLDR}/socket_bitmap.c")
target_include_directories(mldr_native_fork PRIVATE "${MLDR}")
maclinx_test(mldr_tsd_rewrite "${MACLINX_ROOT}/tests/mldr/tsd_rewrite.c")
target_include_directories(mldr_tsd_rewrite PRIVATE "${MLDR}")
maclinx_test(mldr_segment_mapping "${MACLINX_ROOT}/tests/mldr/segment_mapping.c" "${MLDR}/exec_policy.c")
target_include_directories(mldr_segment_mapping PRIVATE "${MLDR}" "${MLDR}/include")
include(TestBigEndian)
test_big_endian(MACLINX_BIG_ENDIAN)
if (MACLINX_BIG_ENDIAN)
    target_compile_definitions(mldr_segment_mapping PRIVATE __BIG_ENDIAN__=1)
else()
    target_compile_definitions(mldr_segment_mapping PRIVATE __LITTLE_ENDIAN__=1)
endif()
if (CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    maclinx_test(mldr_cpu_caps "${MACLINX_ROOT}/tests/mldr/cpu_caps_x86.c" "${MLDR}/cpu_caps_x86.c")
    target_include_directories(mldr_cpu_caps PRIVATE "${MLDR}" "${MLDR}/include")
endif()

# Generate the real project's configuration header for its isolated path test.
set(CMAKE_INSTALL_LIBDIR lib)
set(GIT_BRANCH host-contract-test)
set(GIT_COMMIT_HASH synthetic-build-configuration)
configure_file("${MACLINX_ROOT}/src/include/darling-config.h.in" "include/darling-config.h")
maclinx_test(mldr_interpreter_path "${MACLINX_ROOT}/tests/mldr/interpreter_path.c" "${MLDR}/interpreter_path.c")
target_include_directories(mldr_interpreter_path PRIVATE "${MLDR}" "${MLDR}/include" "${CMAKE_CURRENT_BINARY_DIR}/include")

set(AUDIO "${MACLINX_ROOT}/src/CoreAudio")
foreach(name AURingBuffer MixerSum)
    maclinx_test(audio_${name} "${AUDIO}/CoreAudioComponent/tests/${name}Test.cpp"
        "${AUDIO}/CoreAudioComponent/${name}.cpp")
    maclinx_instrument(audio_${name})
endforeach()
foreach(name PADeviceInfo PADeviceRegistry PAPCM)
    maclinx_test(audio_${name} "${AUDIO}/CoreAudio/pulse/tests/${name}Test.cpp"
        "${AUDIO}/CoreAudio/pulse/${name}.cpp")
    maclinx_instrument(audio_${name})
endforeach()
maclinx_test(audio_PAStreamStart "${AUDIO}/CoreAudio/pulse/tests/PAStreamStartTest.cpp")
maclinx_instrument(audio_PAStreamStart)
maclinx_test(audio_PWContracts "${AUDIO}/CoreAudio/pipewire/tests/PWContractsTest.cpp")
maclinx_instrument(audio_PWContracts)
maclinx_test(audio_listener_registry "${AUDIO}/CoreAudio/tests/AudioHardwareListenerRegistryTest.cpp"
    "${AUDIO}/CoreAudio/AudioHardwareListenerRegistry.cpp")
maclinx_instrument(audio_listener_registry)
maclinx_test(audio_listener_allocation "${AUDIO}/CoreAudio/tests/AudioHardwareListenerAllocationTest.cpp"
    "${AUDIO}/CoreAudio/AudioHardwareListenerRegistry.cpp")
maclinx_instrument(audio_listener_allocation)
include("${CMAKE_CURRENT_SOURCE_DIR}/coreaudio/hardware_service.cmake")

set(VDSP "${MACLINX_ROOT}/src/frameworks/Accelerate/vecLib/vDSP")
maclinx_test(vdsp_contracts "${VDSP}/tests/vDSPTest.c" "${VDSP}/src/arith.c"
    "${VDSP}/src/convert.c" "${VDSP}/src/fft.c" "${VDSP}/src/extrema.c" "${VDSP}/src/reduce.c")
target_include_directories(vdsp_contracts PRIVATE "${VDSP}/include")
target_link_libraries(vdsp_contracts PRIVATE m)
maclinx_instrument(vdsp_contracts)
maclinx_test(vdsp_double_arithmetic "${VDSP}/tests/vDSPDoubleArithmeticTest.c"
    "${VDSP}/src/arith.c" "${VDSP}/src/vDSP.c")
target_include_directories(vdsp_double_arithmetic PRIVATE "${VDSP}/include")
target_link_libraries(vdsp_double_arithmetic PRIVATE m)
maclinx_instrument(vdsp_double_arithmetic)
maclinx_test(vdsp_double_conversion "${VDSP}/tests/vDSPDoubleConversionTest.c"
    "${VDSP}/src/convert.c" "${VDSP}/src/vDSP.c")
target_include_directories(vdsp_double_conversion PRIVATE "${VDSP}/include")
maclinx_instrument(vdsp_double_conversion)
maclinx_test(vdsp_double_scalar "${VDSP}/tests/vDSPDoubleScalarTest.c"
    "${VDSP}/src/arith.c" "${VDSP}/src/vDSP.c")
target_include_directories(vdsp_double_scalar PRIVATE "${VDSP}/include")
target_link_libraries(vdsp_double_scalar PRIVATE m)
maclinx_instrument(vdsp_double_scalar)
maclinx_test(vdsp_spectral "${VDSP}/tests/vDSPSpectralTest.c" "${VDSP}/src/fft.c"
    "${VDSP}/src/fft_double.c" "${VDSP}/src/windows.c")
target_include_directories(vdsp_spectral PRIVATE "${VDSP}/include")
target_link_libraries(vdsp_spectral PRIVATE m)
maclinx_instrument(vdsp_spectral)
maclinx_test(vdsp_header_linkage "${VDSP}/tests/header_linkage.cpp" "${VDSP}/src/fft.c"
    "${VDSP}/src/fft_double.c" "${VDSP}/src/windows.c")
target_include_directories(vdsp_header_linkage PRIVATE "${VDSP}/include")
target_link_libraries(vdsp_header_linkage PRIVATE m)
maclinx_instrument(vdsp_header_linkage)

# Exercise the actual portable timing arithmetic. The shim provides CF type
# declarations only; unused dictionary entry points are discarded by the linker.
set(COREMEDIA "${MACLINX_ROOT}/src/frameworks/CoreMedia")
maclinx_test(coremedia_time coremedia/time_contracts.c
    "${COREMEDIA}/src/CMTime.c" "${COREMEDIA}/src/CMTimeRange.c"
    "${COREMEDIA}/src/CMTimeMapping.c")
target_include_directories(coremedia_time PRIVATE coremedia/host_shim "${COREMEDIA}/include")
target_compile_options(coremedia_time PRIVATE -ffunction-sections -fdata-sections)
target_link_options(coremedia_time PRIVATE -Wl,--gc-sections)
target_link_libraries(coremedia_time PRIVATE m)
maclinx_instrument(coremedia_time)

maclinx_test(graphics_swap_pacing "${MACLINX_ROOT}/src/frameworks/OpenGL/swap_pacing_test.c")
maclinx_instrument(graphics_swap_pacing)

maclinx_test(studio_waveform appkit/StudioWaveform.c appkit/test_waveform.c)
target_link_libraries(studio_waveform PRIVATE m)
maclinx_instrument(studio_waveform)

maclinx_test(pixelmedia_layout graphics/pixelmedia_contracts_host.c)
maclinx_instrument(pixelmedia_layout)

maclinx_test(studio_graphics appkit/StudioGraphics.c graphics/studio_graphics_contracts.c)
target_include_directories(studio_graphics PRIVATE appkit)
target_link_libraries(studio_graphics PRIVATE m)
maclinx_instrument(studio_graphics)

maclinx_test(original_au_dsp audiounit/OriginalDSP.cpp audiounit/dsp_tests.cpp)
target_link_libraries(original_au_dsp PRIVATE m)
maclinx_instrument(original_au_dsp)

# Execute AUv2 registration and typed dispatch against production owners.
# Platform adapters are confined to the contract target.
include("${CMAKE_CURRENT_SOURCE_DIR}/audiounit/host_contracts.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/audioconverter/selection_contracts.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/music_time/contracts.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/pcm_fixedpoint/contracts.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/pcm_resampling/contracts.cmake")

maclinx_test(studio_mix integration/StudioMix.c integration/studio_mix_tests.cpp
    audiounit/OriginalDSP.cpp)
target_link_libraries(studio_mix PRIVATE m)
maclinx_instrument(studio_mix)

maclinx_test(studio_audio_buffers integration/studio_audio_buffers.cpp)
maclinx_instrument(studio_audio_buffers)

maclinx_test(coremidi_local "${MACLINX_ROOT}/src/frameworks/CoreMIDI/src/MIDI1.cpp"
    coremidi/midi_contracts.cpp coremidi/host_cf.cpp)
target_include_directories(coremidi_local PRIVATE coremidi/host_shim
    "${MACLINX_ROOT}/src/frameworks/CoreMIDI/include")
target_compile_definitions(coremidi_local PRIVATE MACLINX_HOST_TEST)
maclinx_instrument(coremidi_local)

add_test(NAME compatibility_python
    COMMAND "${Python3_EXECUTABLE}" -m unittest discover -s "${CMAKE_CURRENT_SOURCE_DIR}" -p "test_*.py" -v)
set_tests_properties(compatibility_python PROPERTIES TIMEOUT 120 LABELS "linux-host;diagnostics")
include("${CMAKE_CURRENT_SOURCE_DIR}/signing/standalone.cmake")
