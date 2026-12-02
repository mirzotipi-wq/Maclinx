# Build the production signer and darlingserver verifier without the full
# runtime. Dependencies are the repository's pinned submodules and host libraries.
option(MACLINX_REAL_SIGNATURE_TESTS "Require real Mach-O signing and verification" OFF)
if (NOT MACLINX_REAL_SIGNATURE_TESTS)
    return()
endif()

set(SIGNATURE_SERVER "${MACLINX_ROOT}/src/external/darlingserver")
set(SIGNATURE_CCTOOLS "${MACLINX_ROOT}/src/external/cctools-port/cctools/include")
foreach(required
    "${SIGNATURE_CCTOOLS}/mach-o/loader.h"
    "${SIGNATURE_SERVER}/include/darlingserver/dc_codesign.h"
    "${SIGNATURE_SERVER}/src/codesign/dc_codesign.c"
    "${SIGNATURE_SERVER}/src/codesign/dc_entitlements.c"
    "${SIGNATURE_SERVER}/duct-tape/xnu/osfmk/kern/cs_blobs.h")
    if (NOT EXISTS "${required}")
        message(FATAL_ERROR "Missing real-signature dependency ${required}. Run: git submodule update --init --depth 1 -- src/external/cctools-port src/external/darlingserver")
    endif()
endforeach()
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_package(LibXml2 REQUIRED)
# The existing original fixture builder uses these names from PATH.
find_program(MACLINX_SIGNATURE_CLANG NAMES clang-19 clang REQUIRED)
find_program(MACLINX_SIGNATURE_LINKER NAMES ld64.lld ld64.lld-19 ld64.lld-18 REQUIRED)

add_executable(adhoc-sign "${MACLINX_ROOT}/src/buildtools/adhoc-sign.c")
target_include_directories(adhoc-sign PRIVATE
    "${MACLINX_ROOT}/src/buildtools/include" "${SIGNATURE_CCTOOLS}")
target_link_libraries(adhoc-sign PRIVATE OpenSSL::Crypto)
maclinx_instrument(adhoc-sign)

# Isolate the one public signature-format header from the imported XNU tree,
# matching the production parser's host build without exposing Darwin libc.
configure_file("${SIGNATURE_SERVER}/duct-tape/xnu/osfmk/kern/cs_blobs.h"
    "${CMAKE_CURRENT_BINARY_DIR}/signing/include/kern/cs_blobs.h" COPYONLY)
add_library(maclinx_codesign STATIC
    "${SIGNATURE_SERVER}/src/codesign/dc_codesign.c"
    "${SIGNATURE_SERVER}/src/codesign/dc_entitlements.c")
target_include_directories(maclinx_codesign PUBLIC
    "${SIGNATURE_SERVER}/include" "${CMAKE_CURRENT_BINARY_DIR}/signing/include")
target_link_libraries(maclinx_codesign PUBLIC OpenSSL::Crypto LibXml2::LibXml2 Threads::Threads)
maclinx_instrument(maclinx_codesign)
add_executable(adhoc-sign-check "${MACLINX_ROOT}/tests/adhoc-sign/check.c")
target_include_directories(adhoc-sign-check PRIVATE "${SIGNATURE_CCTOOLS}")
target_link_libraries(adhoc-sign-check PRIVATE maclinx_codesign)
maclinx_instrument(adhoc-sign-check)

set(SIGNATURE_TEST_ENV
    "MACLINX_ADHOC_SIGN=$<TARGET_FILE:adhoc-sign>"
    "MACLINX_ADHOC_SIGN_CHECK=$<TARGET_FILE:adhoc-sign-check>")
set_property(TEST compatibility_python APPEND PROPERTY ENVIRONMENT ${SIGNATURE_TEST_ENV})
add_test(NAME studio_real_signature
    COMMAND "${CMAKE_COMMAND}" -E env ${SIGNATURE_TEST_ENV}
        "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/runtime/test_studio_package.py"
        StudioPackaging.test_real_checker_rejects_unsigned_and_accepts_actual_signature -v)
set_tests_properties(studio_real_signature PROPERTIES
    TIMEOUT 120 LABELS "linux-host;signing"
    FAIL_REGULAR_EXPRESSION "skipped")
