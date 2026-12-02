# Compile the production AudioToolbox wrapper with recording public AudioObject
# doubles. This checks delegation and API signatures, not a real HAL/device.
set(HARDWARE_SERVICE_TEST_DIR "${CMAKE_CURRENT_LIST_DIR}")
maclinx_test(audio_hardware_service
    "${HARDWARE_SERVICE_TEST_DIR}/hardware_service_contracts.cpp"
    "${MACLINX_ROOT}/src/CoreAudio/AudioToolbox/AudioHardwareService.cpp")
target_include_directories(audio_hardware_service PRIVATE
    "${HARDWARE_SERVICE_TEST_DIR}/host_shim"
    "${MACLINX_ROOT}/src/CoreAudio/include")
if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(audio_hardware_service PRIVATE -Wno-nullability-completeness)
else()
    # Nullability annotations do not change the host-call ABI; GCC does not
    # understand the Clang public-header spelling used by CoreAudioTypes.h.
    target_compile_definitions(audio_hardware_service PRIVATE _Nonnull= _Nullable=)
endif()
maclinx_instrument(audio_hardware_service)
