# Execute the production AUv2 manager and dispatch on Linux. The host boundary
# supplies declaration-only CF headers, empty bundle discovery, a recording
# Carbon dispatcher and a recording listener-detachment hook. It does not prove
# Darwin ABI, bundle loading, CF Unicode or AU listener delivery. Those require
# separate evidence from executed guest or component-bundle tests.
if (NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(STATUS "Skipping audio_au_components: requires Clang for -fblocks public declarations; run the dedicated Clang lane")
    return()
endif()
set(AU_HOST_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(AU_TOOLBOX "${MACLINX_ROOT}/src/CoreAudio/AudioToolbox")
set_source_files_properties("${AU_TOOLBOX}/AudioComponent.mm"
    "${AU_TOOLBOX}/AudioComponentManager.mm" PROPERTIES LANGUAGE CXX)
maclinx_test(audio_au_components "${AU_HOST_DIR}/host_contracts.cpp"
    "${AU_HOST_DIR}/host_platform.cpp" "${AU_TOOLBOX}/AudioComponent.mm"
    "${AU_TOOLBOX}/AudioComponentManager.mm" "${AU_TOOLBOX}/AUComponent.cpp"
    "${AU_TOOLBOX}/MusicDevice.cpp")
target_include_directories(audio_au_components PRIVATE "${AU_HOST_DIR}/host_shim"
    "${MACLINX_ROOT}/src/CoreAudio/include"
    "${MACLINX_ROOT}/src/frameworks/CoreServices/include")
# The top-level minimum predates CMP0119; force C++ for the .mm files as well.
target_compile_options(audio_au_components PRIVATE -x c++ -fblocks -Wno-nullability-completeness
    -include "${AU_HOST_DIR}/host_shim/host_preinclude.h")
target_compile_definitions(audio_au_components PRIVATE __LITTLE_ENDIAN__=1)
maclinx_instrument(audio_au_components)
